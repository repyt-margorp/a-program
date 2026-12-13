#include "elaboration_application.h"
#include "elaboration_cbpv.h"
#include "pattern.h"
#include "stage_symbols.h"
#include "store.h"

#include <stdlib.h>

static const struct ir_term *call(struct ir_elaboration_application *r, const struct ir_term *op,
	size_t n, const struct ir_term *const *a)
{ return ir_elaboration_apply(r->pi->source, op, n, a); }
static const struct ir_term *push(struct ir_elaboration_application *r, const struct ir_term *value, const struct ir_term *tail)
{ return ir_datatype_arguments_push(r->sequences, value, tail); }

static const struct ir_term *callable_type(struct ir_elaboration_application *r, const struct ir_term *type)
{
	return ir_elaboration_cbpv_callable_type(r->pi->cbpv, type);
}

static int bindings(struct ir_elaboration_application *r, const struct ir_term *holes, const struct ir_term *solutions,
	size_t *count, const struct ir_object ***keys, struct ir_binding **values)
{
	*count = 0; *keys = NULL; *values = NULL;
	size_t key_capacity = 0, value_capacity = 0;
	while (holes != r->sequences->arguments_empty) {
		const struct ir_term *key;
		if (!ir_datatype_arguments_view(r->sequences, holes, &key, &holes) || key->kind != IR_REFERENCE || key->as.reference->kind != IR_BINDER) return 0;
		if (!ir_reserve((void **)keys, &key_capacity, *count + 1, sizeof(**keys)) ||
			!ir_reserve((void **)values, &value_capacity, *count + 1, sizeof(**values))) return -1;
		(*keys)[*count] = key->as.reference; (*values)[(*count)++] = (struct ir_binding){key->as.reference, NULL};
	}
	while (solutions != r->sequences->arguments_empty) {
		const struct ir_term *entry;
		if (!ir_datatype_arguments_view(r->sequences, solutions, &entry, &solutions) || entry->kind != IR_LAMBDA) return 0;
		size_t i = 0;
		while (i < *count && (*keys)[i] != entry->as.lambda.binder) ++i;
		if (i == *count || (*values)[i].value) return 0;
		(*values)[i].value = entry->as.lambda.body;
	}
	return 1;
}

int ir_elaboration_application_reduce(struct ir_elaboration_application *r, struct ir_graph *graph,
	const struct ir_term *term, struct ir_reduction *out)
{
	if (!r) return 0;
	struct ir_elaboration *s = r->pi->source;
	const struct ir_term *empty = r->sequences->arguments_empty;
	const struct ir_term *head, *a[9], *value, *tail;
	struct ir_sequent seq;
	if (ir_spine(term, 4, &head, a) && head == r->start) {
		const struct ir_term *args = push(r, a[3], empty);
		out->term = args ? call(r, r->find, 4, (const struct ir_term *[]){a[0], a[1], a[2], args}) : NULL;
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 4, &head, a) && head == r->typed) {
		const struct ir_term *args = push(r, a[2], empty);
		out->term = args ? call(r, r->head, 4, (const struct ir_term *[]){a[0], a[1], args, a[3]}) : NULL;
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 4, &head, a) && head == r->find) {
		/* The primary already tried generic application inference. Search
		 * directly synthesized heads without reopening the same failed spine. */
		const struct ir_term *typed = call(r, s->direct, 3, (const struct ir_term *[]){a[0], a[1], a[2]});
		const struct ir_term *candidate = typed ? call(r, r->head, 4, (const struct ir_term *[]){a[0], a[1], a[3], typed}) : NULL;
		if (!candidate) return -1;
		if (a[2]->kind != IR_APPLICATION) { out->term = candidate; return 1; }
		const struct ir_term *args = push(r, a[2]->as.application.argument, a[3]);
		const struct ir_term *next = args ? call(r, r->find, 4,
			(const struct ir_term *[]){a[0], a[1], a[2]->as.application.function, args}) : NULL;
		out->term = next ? call(r, s->attempt, 2, (const struct ir_term *[]){candidate, next}) : NULL;
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 4, &head, a) && head == r->head) {
		if (!ir_inferred_view(s->inferred, a[3], NULL, &seq)) { out->argument = 3; return 2; }
		const struct ir_term *next;
		int phase = ir_elaboration_cbpv_function(s, r->pi->cbpv, a[3], &next);
		if (phase < 0) return -1;
		if (phase) out->term = call(r, r->head, 4, (const struct ir_term *[]){a[0], a[1], a[2], next});
		else {
			if (seq.kind != IR_COMPUTATION || !ir_pi_view(r->pi->pi->pi, seq.classifier, NULL, NULL, NULL)) return -1;
			out->term = call(r, r->arguments, 5, (const struct ir_term *[]){a[0], a[1], a[3], a[2], empty});
		}
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 5, &head, a) && head == r->arguments) {
		if (a[3] == empty) {
			if (!ir_inferred_view(s->inferred, a[2], NULL, &seq)) return -1;
			const struct ir_term *args = ir_datatype_arguments_reverse(r->sequences, a[4], empty);
			out->term = args ? call(r, r->prefix, 6,
				(const struct ir_term *[]){a[0], a[1], a[2], args, seq.classifier, empty}) : NULL;
		} else {
			if (!ir_datatype_arguments_view(r->sequences, a[3], &value, &tail)) return -1;
			const struct ir_term *arg = ir_elaboration_context(s, a[0], a[1], value);
			arg = arg ? call(r, s->as_value, 1, &arg) : NULL;
			out->term = arg ? call(r, r->argument, 6, (const struct ir_term *[]){a[0], a[1], a[2], tail, a[4], arg}) : NULL;
		}
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 6, &head, a) && head == r->argument) {
		if (!ir_inferred_view(s->inferred, a[5], NULL, &seq)) { out->argument = 5; return 2; }
		struct ir_sequent function;
		if (!ir_value_judgement(&seq) || !ir_inferred_view(s->inferred, a[2], NULL, &function) || !ir_same_context(&seq, &function)) return -1;
		const struct ir_term *args = push(r, a[5], a[4]);
		out->term = args ? call(r, r->arguments, 5, (const struct ir_term *[]){a[0], a[1], a[2], a[3], args}) : NULL;
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 6, &head, a) && head == r->prefix) {
		const struct ir_term *type = callable_type(r, a[4]), *body;
		const struct ir_object *binder;
		if (!type || !ir_pi_view(r->pi->pi->pi, type, NULL, &binder, &body)) return -1;
		const struct ir_term *key = ir_reference(graph, binder);
		const struct ir_term *holes = key ? push(r, key, a[5]) : NULL;
		const struct ir_term *candidate = holes ? call(r, r->build, 8,
			(const struct ir_term *[]){a[0], a[1], a[2], a[3], a[3], body, holes, empty}) : NULL;
		const struct ir_term *next = holes ? call(r, r->prefix, 6,
			(const struct ir_term *[]){a[0], a[1], a[2], a[3], body, holes}) : NULL;
		out->term = candidate && next ? call(r, s->attempt, 2, (const struct ir_term *[]){candidate, next}) : NULL;
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 8, &head, a) && head == r->build) {
		if (a[4] == empty) {
			out->term = call(r, r->match, 7, (const struct ir_term *[]){a[0], a[1], a[2], a[3], a[6], a[7], empty});
			return out->term ? 1 : -1;
		}
		if (!ir_datatype_arguments_view(r->sequences, a[4], &value, &tail) || !ir_inferred_view(s->inferred, value, NULL, &seq)) return -1;
		const struct ir_term *type = callable_type(r, a[5]), *domain, *body;
		const struct ir_object *binder;
		if (!type || !ir_pi_view(r->pi->pi->pi, type, &domain, &binder, &body)) return -1;
		body = ir_substitute(graph, body, 1, &(struct ir_binding){binder, seq.subject});
		const struct ir_term *pairs = push(r, seq.classifier, a[7]);
		pairs = pairs ? push(r, domain, pairs) : NULL;
		out->term = body && pairs ? call(r, r->build, 8,
			(const struct ir_term *[]){a[0], a[1], a[2], a[3], tail, body, a[6], pairs}) : NULL;
		return out->term ? 1 : -1;
	}
	if ((ir_spine(term, 7, &head, a) && head == r->match) || (ir_spine(term, 9, &head, a) && head == r->matched)) {
		int matched = head == r->matched;
		const struct ir_term *normal = NULL;
		if (matched && !ir_conversion_normal(s->conversion, a[7], &normal)) { out->argument = 7; return 2; }
		size_t count;
		const struct ir_object **keys;
		struct ir_binding *values;
		int status = bindings(r, a[4], a[6], &count, &keys, &values);
		out->term = NULL;
		if (status != 1) { free(keys); free(values); return -1; }
		if (matched) {
			status = ir_pattern_match(graph, normal, a[8], count, keys, values);
			const struct ir_term *solutions = empty;
			for (size_t i = count; status == 1 && solutions && i; --i) if (values[i - 1].value) {
				const struct ir_term *entry = ir_lambda(graph, keys[i - 1], values[i - 1].value);
				solutions = entry ? push(r, entry, solutions) : NULL;
			}
			if (status == 1 && solutions) out->term = call(r, r->match, 7,
				(const struct ir_term *[]){a[0], a[1], a[2], a[3], a[4], a[5], solutions});
		} else if (a[5] != empty) {
			const struct ir_term *pattern, *actual, *rest;
			if (ir_datatype_arguments_view(r->sequences, a[5], &pattern, &rest) &&
				ir_datatype_arguments_view(r->sequences, rest, &actual, &rest)) {
				for (size_t i = 0; pattern && i < count; ++i) if (values[i].value)
					pattern = ir_substitute(graph, pattern, 1, &values[i]);
				const struct ir_term *request = pattern ? ir_conversion_request(s->conversion, pattern) : NULL;
				out->term = request ? call(r, r->matched, 9,
					(const struct ir_term *[]){a[0], a[1], a[2], a[3], a[4], rest, a[6], request, actual}) : NULL;
			}
		} else {
			const struct ir_term *args = a[3];
			for (size_t i = 0; args && i < count; ++i) {
				if (!values[i].value) { args = NULL; break; }
				const struct ir_term *arg = ir_elaboration_context(s, a[0], a[1], values[i].value);
				arg = arg ? call(r, s->as_value, 1, &arg) : NULL;
				args = arg ? push(r, arg, args) : NULL;
			}
			out->term = args ? call(r, r->apply, 2, (const struct ir_term *[]){a[2], args}) : NULL;
		}
		free(keys); free(values); return out->term ? 1 : -1;
	}
	if (ir_spine(term, 2, &head, a) && head == r->apply) {
		if (!ir_inferred_view(s->inferred, a[0], NULL, NULL)) { out->argument = 0; return 2; }
		if (a[1] == empty) { out->term = a[0]; return 1; }
		const struct ir_term *next;
		int phase = ir_elaboration_cbpv_function(s, r->pi->cbpv, a[0], &next);
		if (phase < 0) return -1;
		if (!phase) {
			if (!ir_datatype_arguments_view(r->sequences, a[1], &value, &tail)) return -1;
			next = ir_elaboration_native(s, r->pi->pi->application, 2, (const struct ir_term *[]){a[0], value});
		} else tail = a[1];
		out->term = next ? call(r, r->apply, 2, (const struct ir_term *[]){next, tail}) : NULL;
		return out->term ? 1 : -1;
	}
	return 0;
}

int ir_elaboration_application_init(struct ir_elaboration_application *r, struct ir_elaboration_pi *pi, struct ir_datatypes *sequences)
{
	if (pi->recovery || pi->source->recover_application || pi->source->recover_typed || pi->source->apply_arguments) return 0;
	*r = (struct ir_elaboration_application){.pi = pi, .sequences = sequences};
	const enum ir_stage_symbol symbols[] = {IR_STAGE_RECOVER_START, IR_STAGE_RECOVER_TYPED, IR_STAGE_RECOVER_FIND, IR_STAGE_RECOVER_HEAD,
		IR_STAGE_RECOVER_ARGUMENTS, IR_STAGE_RECOVER_ARGUMENT, IR_STAGE_RECOVER_PREFIX, IR_STAGE_RECOVER_BUILD,
		IR_STAGE_RECOVER_MATCH, IR_STAGE_RECOVER_MATCHED, IR_STAGE_RECOVER_APPLY};
	const struct ir_term **slots[] = {&r->start, &r->typed, &r->find, &r->head, &r->arguments, &r->argument,
		&r->prefix, &r->build, &r->match, &r->matched, &r->apply};
	for (size_t i = 0; i < sizeof(symbols)/sizeof(*symbols); ++i) {
		*slots[i] = ir_stage_symbol(pi->source->inferred->verifier->language, symbols[i]); if (!*slots[i]) return 0;
	}
	pi->recovery = r; pi->source->recover_application = r->start; pi->source->recover_typed = r->typed;
	pi->source->apply_arguments = r->apply; return 1;
}
