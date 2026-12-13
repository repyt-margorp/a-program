#include "target.h"

#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

struct nt_allocation { struct nt_allocation *next; max_align_t data[]; };

void nt_init(struct nt_run *r, size_t fail_after)
{
	*r = (struct nt_run){.fail_after = fail_after};
}

void nt_fail(struct nt_run *r, int status) { if (!r->status) r->status = status; }

void *nt_allocate(struct nt_run *r, size_t bytes)
{
	if (r->status) return NULL;
	if (r->count == r->fail_after || bytes > SIZE_MAX - sizeof(struct nt_allocation)) {
		nt_fail(r, 2); return NULL;
	}
	struct nt_allocation *p = malloc(sizeof(*p) + bytes);
	if (!p) { nt_fail(r, 2); return NULL; }
	p->next = r->allocations; r->allocations = p; ++r->count; return p->data;
}

void nt_destroy(struct nt_run *r)
{
	while (r->allocations) {
		struct nt_allocation *p = r->allocations;
		r->allocations = p->next; free(p);
	}
}

struct nt_lazy *nt_delay(struct nt_run *r,
	struct nt_value *(*code)(struct nt_run *, struct nt_env *), struct nt_env *environment)
{
	struct nt_lazy *p = nt_allocate(r, sizeof(*p));
	if (p) *p = (struct nt_lazy){.code = code, .environment = environment};
	return p;
}

struct nt_lazy *nt_immediate(struct nt_run *r, struct nt_value *value)
{
	if (!value) { nt_fail(r, 4); return NULL; }
	struct nt_lazy *p = nt_delay(r, NULL, NULL);
	if (p) { p->value = value; p->state = 2; }
	return p;
}

struct nt_value *nt_evaluate(struct nt_run *r, struct nt_lazy *p)
{
	if (r->status) return NULL;
	if (!p || p->state == 1) { nt_fail(r, 4); return NULL; }
	if (p->state == 2) return p->value;
	if (!p->code) { nt_fail(r, 4); return NULL; }
	p->state = 1; p->value = p->code(r, p->environment);
	if (!p->value || r->status) { nt_fail(r, 4); return NULL; }
	p->state = 2; return p->value;
}

struct nt_env *nt_extend(struct nt_run *r, struct nt_env *parent, size_t binder, struct nt_lazy *value)
{
	struct nt_env *p = nt_allocate(r, sizeof(*p));
	if (p) *p = (struct nt_env){parent, binder, value};
	return p;
}

struct nt_value *nt_lookup(struct nt_run *r, struct nt_env *p, size_t binder)
{
	while (p && p->binder != binder) p = p->parent;
	if (!p) { nt_fail(r, 4); return NULL; }
	return nt_evaluate(r, p->value);
}

struct nt_value *nt_function(struct nt_run *r,
	struct nt_value *(*call)(struct nt_run *, void *, struct nt_lazy *), void *environment)
{
	struct nt_value *p = nt_allocate(r, sizeof(*p));
	if (p) *p = (struct nt_value){.kind = NT_FUNCTION, .as.function = {call, environment}};
	return p;
}

struct nt_value *nt_apply(struct nt_run *r, struct nt_value *function, struct nt_lazy *argument)
{
	if (r->status) return NULL;
	if (!function || function->kind != NT_FUNCTION || !argument) { nt_fail(r, 4); return NULL; }
	return function->as.function.call(r, function->as.function.environment, argument);
}

static struct nt_value *suspend(struct nt_run *r, enum nt_kind kind, struct nt_lazy *body)
{
	if (!body) { nt_fail(r, 4); return NULL; }
	struct nt_value *p = nt_allocate(r, sizeof(*p));
	if (p) *p = (struct nt_value){.kind = kind, .as.suspended = body};
	return p;
}

struct nt_value *nt_return(struct nt_run *r, struct nt_lazy *body) { return suspend(r, NT_RETURN, body); }
struct nt_value *nt_thunk(struct nt_run *r, struct nt_lazy *body) { return suspend(r, NT_THUNK, body); }

static struct nt_value *resume(struct nt_run *r, enum nt_kind kind, struct nt_value *value)
{
	if (r->status) return NULL;
	if (!value || value->kind != kind) { nt_fail(r, 4); return NULL; }
	return nt_evaluate(r, value->as.suspended);
}

struct nt_value *nt_force(struct nt_run *r, struct nt_value *value) { return resume(r, NT_THUNK, value); }
struct nt_value *nt_extract(struct nt_run *r, struct nt_value *value) { return resume(r, NT_RETURN, value); }

struct nt_value *nt_bind(struct nt_run *r, struct nt_lazy *left, struct nt_lazy *continuation)
{
	struct nt_value *value = nt_evaluate(r, left);
	if (!value || value->kind != NT_RETURN) { nt_fail(r, 4); return NULL; }
	return nt_apply(r, nt_evaluate(r, continuation), value->as.suspended);
}

struct nt_value *nt_data(struct nt_run *r, size_t family, size_t label,
	size_t count, struct nt_lazy *const *fields)
{
	if (count > SIZE_MAX / sizeof(struct nt_lazy *) || (count && !fields)) { nt_fail(r, 2); return NULL; }
	struct nt_value *p = nt_allocate(r, sizeof(*p));
	struct nt_lazy **copy = count ? nt_allocate(r, count * sizeof(*copy)) : NULL;
	if (!p || (count && !copy)) return NULL;
	if (count) memcpy(copy, fields, count * sizeof(*copy));
	*p = (struct nt_value){.kind = NT_DATA, .as.data = {family, label, count, copy}}; return p;
}

struct nt_constructor {
	size_t family, label, arity, count;
	struct nt_lazy **arguments;
};

static struct nt_value *constructor_call(struct nt_run *r, void *environment, struct nt_lazy *argument)
{
	const struct nt_constructor *old = environment;
	struct nt_constructor *p = nt_allocate(r, sizeof(*p));
	if (!p || old->count >= old->arity || old->arity > SIZE_MAX / sizeof(*p->arguments)) { nt_fail(r, 4); return NULL; }
	*p = *old; ++p->count;
	p->arguments = nt_allocate(r, p->count * sizeof(*p->arguments));
	if (!p->arguments) return NULL;
	if (old->count) memcpy(p->arguments, old->arguments, old->count * sizeof(*p->arguments));
	p->arguments[old->count] = argument;
	if (p->count < p->arity) return nt_function(r, constructor_call, p);
	return nt_return(r, nt_immediate(r, nt_data(r, p->family, p->label, p->count, p->arguments)));
}

struct nt_value *nt_constructor(struct nt_run *r, size_t family, size_t label, size_t arity)
{
	if (!arity) return nt_return(r, nt_immediate(r, nt_data(r, family, label, 0, NULL)));
	struct nt_constructor *p = nt_allocate(r, sizeof(*p));
	if (!p) return NULL;
	*p = (struct nt_constructor){.family = family, .label = label, .arity = arity};
	return nt_function(r, constructor_call, p);
}

struct nt_value *nt_token(struct nt_run *r, size_t token)
{
	struct nt_value *p = nt_allocate(r, sizeof(*p));
	if (p) *p = (struct nt_value){.kind = NT_TOKEN, .as.token = token};
	return p;
}

struct nt_lazy *nt_read_list(struct nt_run *r, const struct nt_profile *p, int argc, char **argv)
{
	struct nt_lazy *list = nt_immediate(r, nt_data(r, p->list_family, p->nil, 0, NULL));
	for (int i = argc; i && !r->status; --i) {
		const unsigned char *text = (const unsigned char *)argv[i - 1]; uint32_t value = 0;
		if (!*text) { nt_fail(r, 1); return NULL; }
		while (*text) {
			if (*text < '0' || *text > '9' || value > (UINT32_MAX - (*text - '0')) / 10) { nt_fail(r, 1); return NULL; }
			value = value * 10 + *text++ - '0';
		}
		struct nt_lazy *number = nt_immediate(r, nt_data(r, p->nat_family, p->zero, 0, NULL));
		for (uint32_t j = 0; j < value && !r->status; ++j)
			number = nt_immediate(r, nt_data(r, p->nat_family, p->succ, 1, &number));
		struct nt_lazy *fields[] = {number, list};
		list = nt_immediate(r, nt_data(r, p->list_family, p->cons, 2, fields));
	}
	return list;
}

struct nt_number { struct nt_number *next; uint32_t value; };

int nt_write_list(struct nt_run *r, const struct nt_profile *p, struct nt_value *list, FILE *file)
{
	struct nt_number *first = NULL, **last = &first;
	while (!r->status) {
		if (!list || list->kind != NT_DATA || list->as.data.family != p->list_family) { nt_fail(r, 4); break; }
		if (list->as.data.label == p->nil && !list->as.data.count) break;
		if (list->as.data.label != p->cons || list->as.data.count != 2) { nt_fail(r, 4); break; }
		struct nt_value *number = nt_evaluate(r, list->as.data.fields[0]); uint32_t count = 0;
		while (!r->status) {
			if (!number || number->kind != NT_DATA || number->as.data.family != p->nat_family) { nt_fail(r, 4); break; }
			if (number->as.data.label == p->zero && !number->as.data.count) break;
			if (number->as.data.label != p->succ || number->as.data.count != 1 || count == UINT32_MAX) { nt_fail(r, 4); break; }
			++count; number = nt_evaluate(r, number->as.data.fields[0]);
		}
		if (r->status) break;
		struct nt_number *node = nt_allocate(r, sizeof(*node));
		if (!node) break;
		*node = (struct nt_number){.value = count}; *last = node; last = &node->next;
		list = nt_evaluate(r, list->as.data.fields[1]);
	}
	if (r->status) return 0;
	for (struct nt_number *node = first; node; node = node->next)
		if (fprintf(file, "%s%" PRIu32, node == first ? "" : " ", node->value) < 0) { nt_fail(r, 2); return 0; }
	if (fputc('\n', file) == EOF || fflush(file)) { nt_fail(r, 2); return 0; }
	return 1;
}
