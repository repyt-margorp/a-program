#include "datatype_compute.h"
#include "declaration.h"
#include "scalar.h"
#include "datatype_induction.h"
#include "datatype_signature.h"
#include "hott.h"
#include "datatype_relation.h"

#include "store.h"
#include "memory.h"

#include <stdlib.h>
#include <string.h>

/* Descriptive uniform-field detection shared by namespace and match syntax.
 * Native checking remains responsible for formation and every index equality. */
int ir_datatype_uniform_prefix(struct ir_datatype_compute *owner,
	const struct ir_term *family, size_t limit, size_t *result)
{
	struct ir_datatypes *data = owner->data;
	const struct ir_term *schemas, *signature, *value;
	struct namespace_parameter { const struct ir_object *binder; size_t index; } *parameters = NULL;
	struct ir_table positions = {0};
	size_t count = 0, parameter_capacity = 0, uniform = limit;
	int status = -1;
	if (!ir_datatype_family_view(data, family, NULL, NULL, &signature, &schemas) ||
		!(schemas = ir_datatype_schema_rows(data, schemas))) goto done;
	if (!ir_reserve((void **)&parameters, &parameter_capacity, uniform, sizeof(*parameters))) { status = -2; goto done; }
	while (uniform && schemas != data->schemas_empty) {
		const struct ir_term *row, *type, *tail, *domain, *indices, *returns[3];
		const struct ir_object *self, *binder;
		if (!ir_datatype_schemas_view(data, schemas, &row, &schemas) ||
			!ir_datatype_schema_view(data, row, NULL, &self, &type)) goto done;
		count = 0; ir_table_clear(&positions);
		while (ir_pi_view(owner->pi, type, &domain, &binder, &tail)) {
			struct ir_entry *old = ir_table_find(&positions, binder, NULL, 0);
			if (old && old->first) {
				const struct namespace_parameter *prior = old->value;
				if (prior->index < uniform) uniform = prior->index;
			}
			if (count < uniform) {
				parameters[count] = (struct namespace_parameter){binder, count};
				if (!ir_table_put(&positions, binder, NULL, 0, &parameters[count])) { status = -2; goto done; }
			}
			++count; type = tail;
		}
		if (uniform > count) uniform = count;
		if (!ir_cbpv_total_f(owner->cbpv, type, returns)) goto done;
		int found = ir_datatype_self_indices(data, owner->cbpv, self, signature, returns[2], &indices);
		if (found != 1) { status = found < 0 ? -2 : -1; goto done; }
		for (size_t i = 0; i < uniform; ++i) {
			if (indices == data->indices_empty) { uniform = i; break; }
			if (!ir_datatype_arguments_view(data, indices, &value, &indices)) goto done;
			if (!ir_reference_is(value, parameters[i].binder)) { uniform = i; break; }
		}
	}
	*result = uniform; status = 1;
done:
	free(positions.entries); free(parameters); return status;
}

/* A namespace prefix supplies only the shared uniform leading fields. */
const struct ir_term *ir_datatype_namespace_constructor(struct ir_datatype_compute *owner,
	const struct ir_term *family, const struct ir_term *label, const struct ir_term *prefix)
{
	struct ir_datatypes *data = owner->data;
	const struct ir_term *cursor = prefix, *value;
	size_t count = 0, uniform;
	while (cursor != data->arguments_empty) {
		if (!ir_datatype_arguments_view(data, cursor, &value, &cursor)) return NULL;
		++count;
	}
	const struct ir_term *result = ir_datatype_constructor(data, family, label);
	if (!result || !count) return result;
	if (ir_datatype_uniform_prefix(owner, family, count, &uniform) != 1) return NULL;
	cursor = prefix;
	for (size_t i = 0; result && i < uniform; ++i) {
		if (!ir_datatype_arguments_view(data, cursor, &value, &cursor)) return NULL;
		result = ir_application(data->language->graph, result, value);
	}
	return result;
}

int ir_datatype_constructed(struct ir_datatype_compute *owner, const struct ir_term *term,
	const struct ir_term **value)
{
	struct ir_datatypes *data = owner->data;
	const struct ir_term *head = term, *family, *label;
	size_t count = 0;
	while (!ir_datatype_constructor_view(data, head, &family, &label)) {
		if (head->kind != IR_APPLICATION) return 0;
		head = head->as.application.function; ++count;
	}
	size_t expected;
	if (!ir_datatype_branch_arity(owner, family, label, &expected) || expected != count) return 0;
	const struct ir_term *arguments = data->arguments_empty;
	while (term != head) {
		arguments = ir_datatype_arguments_push(data, term->as.application.argument, arguments);
		if (!arguments) return -1;
		term = term->as.application.function;
	}
	*value = ir_datatype_value(data, family, label, arguments);
	return *value ? 1 : -1;
}

static int row_lookup(const struct ir_term *list, const struct ir_term *empty,
	const struct ir_term *push, const struct ir_term *row, const struct ir_term *label,
	int abstraction, const struct ir_term **payload)
{
	const char *name = ir_label_view(label, IR_LABEL_CONSTRUCTOR);
	if (!name) return -1;
	const struct ir_term *selected_body = NULL;
	while (list != empty) {
		const struct ir_term *head, *entry[2], *parts[2];
		if (!ir_spine(list, 2, &head, entry) || head != push ||
			!ir_spine(entry[0], 2, &head, parts) || head != row ||
			(abstraction && parts[1]->kind != IR_LAMBDA)) return -1;
		list = entry[1];
		const char *previous = ir_label_view(parts[0], IR_LABEL_CONSTRUCTOR);
		if (!previous) return -1;
		if (!strcmp(name, previous)) {
			if (selected_body) return -1;
			selected_body = parts[1];
		}
	}
	if (!selected_body) return 0;
	if (payload) *payload = selected_body;
	return 1;
}

int ir_datatype_schema_lookup(const struct ir_datatypes *data, const struct ir_term *schemas,
	const struct ir_term *label, const struct ir_object **self, const struct ir_term **body)
{
	const struct ir_term *payload;
	int found = row_lookup(ir_datatype_schema_rows(data, schemas), data->schemas_empty, data->schemas_push, data->schema_row, label, 1, &payload);
	if (found != 1) return found;
	if (self) *self = payload->as.lambda.binder;
	if (body) *body = payload->as.lambda.body;
	return 1;
}

int ir_datatype_branch_lookup(const struct ir_datatypes *data, const struct ir_term *branches,
	const struct ir_term *label, const struct ir_term **body)
{
	return row_lookup(branches, data->branches_empty, data->branches_push, data->branch, label, 0, body);
}

static const struct ir_term *build(struct ir_datatype_compute *owner, const struct ir_term *family,
	const struct ir_term *label, const struct ir_term *type, const struct ir_term *arguments)
{
	const struct ir_term *out = owner->data->constructor_build;
	const struct ir_term *a[] = {family, label, type, arguments};
	for (size_t i = 0; out && i < 4; ++i) out = ir_application(owner->data->language->graph, out, a[i]);
	return out;
}

static int reduce(void *state, struct ir_graph *graph, const struct ir_term *term, struct ir_reduction *out)
{
	struct ir_datatype_compute *owner = state;
	struct ir_datatypes *data = owner->data;
	int induction = ir_datatype_induction_reduce(owner, graph, term, out);
	if (induction) return induction;
	const struct ir_term *head, *a[4], *schemas, *bound, *indices, *seal;
	const struct ir_term *template;
	if (owner->cbpv->hott && ir_datatype_scoped_relation_schemas_view(data, term, &template) &&
		ir_spine(template, 1, &head, a) && head == owner->cbpv->hott->act &&
		ir_datatype_family_view(data, a[0], NULL, NULL, NULL, NULL)) {
		out->term = ir_datatype_relation_schemas(data, a[0]);
		return out->term ? 1 : -1;
	}
	const struct ir_term *path_family, *path_label, *path_arguments;
	int path = ir_spine(term, 3, &head, a) && head == data->constructor_path;
	int stored = !path && ir_datatype_value_view(data, term, &path_family, &path_label, &path_arguments);
	if (owner->cbpv->hott && (path || stored)) {
		const struct ir_term *original = NULL;
		if (stored) {
			int origin = ir_datatype_relation_origin(owner, path_family, &original);
			if (origin != 1) return origin;
			a[0] = original; a[1] = path_label; a[2] = path_arguments;
		}
		const struct ir_term *cursor = a[2], *arguments = data->arguments_empty;
		int all_canonical = 1;
		while (cursor != data->arguments_empty) {
			const struct ir_term *triple[3];
			for (size_t i = 0; i < 3; ++i)
				if (!ir_datatype_arguments_view(data, cursor, &triple[i], &cursor)) return -1;
			int canonical = ir_hott_canonical(owner->cbpv->hott, triple[0], triple[1], triple[2]);
			if (canonical < 0) return -1;
			if (!canonical) all_canonical = 0;
			arguments = ir_datatype_arguments_push(data, triple[0], arguments);
			if (!arguments) return -1;
		}
		if (!all_canonical) {
			if (stored) return 0;
			const struct ir_term *relation = ir_datatype_relation(owner, a[0]);
			if (!relation) return 0;
			out->term = ir_datatype_value(data, relation, a[1], a[2]);
			return out->term ? 1 : -1;
		}
		arguments = ir_datatype_arguments_reverse(data, arguments, data->arguments_empty);
		const struct ir_term *value = arguments ? ir_datatype_value(data, a[0], a[1], arguments) : NULL;
		out->term = value ? ir_hott_act(owner->cbpv->hott, value) : NULL;
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 2, &head, a) && head == data->code) {
		if (!ir_datatype_family_view(data, a[0], &seal, &bound, &indices, NULL) ||
			!ir_declaration_view(seal) || !ir_universe_level(bound, NULL)) return -1;
		const struct ir_term *remaining;
		if (ir_datatype_signature_drop(data, indices, a[1], &remaining) != 1) return -1;
		if (remaining == data->indices_empty) out->term = ir_datatype_type(data, a[0], a[1]);
		else {
			const struct ir_term *domain;
			const struct ir_object *original;
			if (!ir_datatype_indices_view(data, remaining, &domain, NULL, &original, NULL)) return -1;
			const struct ir_object *fresh = ir_object_create(graph, IR_BINDER, original->owner, original->payload);
			const struct ir_term *value = fresh ? ir_reference(graph, fresh) : NULL;
			const struct ir_term *prefix = value ? ir_datatype_arguments_append(data, a[1], data->indices_empty, value) : NULL;
			const struct ir_term *body = prefix ? ir_datatype_code(data, a[0], prefix) : NULL;
			body = body ? ir_cbpv_apply(owner->cbpv, IR_CBPV_RETURN, 1, &body) : NULL;
			body = body ? ir_typed_lambda(owner->pi, domain, fresh, body) : NULL;
			out->term = body ? ir_cbpv_apply(owner->cbpv, IR_CBPV_THUNK, 1, &body) : NULL;
		}
		return out->term ? 1 : -1;
	}
	if (ir_datatype_constructor_view(data, term, &a[0], &a[1])) {
		if (!ir_datatype_family_view(data, a[0], &seal, &bound, &indices, &schemas)) { out->argument = 0; return 2; }
		if (!ir_declaration_view(seal) || !ir_universe_level(bound, NULL)) return -1;
		const struct ir_object *self;
		const struct ir_term *body;
		if (ir_datatype_schema_lookup(data, schemas, a[1], &self, &body) != 1) return -1;
		const struct ir_term *cursor = ir_lambda(graph, self, body);
		out->term = cursor ? build(owner, a[0], a[1], cursor, data->arguments_empty) : NULL;
		return out->term ? 1 : -1;
	}
	if (!ir_spine(term, 4, &head, a) || head != data->constructor_build) return 0;
	if (!ir_datatype_family_view(data, a[0], &seal, &bound, &indices, NULL) ||
		!ir_declaration_view(seal) || !ir_universe_level(bound, NULL) ||
		!ir_label_view(a[1], IR_LABEL_CONSTRUCTOR) || a[2]->kind != IR_LAMBDA) return -1;
	const struct ir_object *self = a[2]->as.lambda.binder;
	const struct ir_term *cursor = a[2]->as.lambda.body;
	const struct ir_term *domain, *body;
	const struct ir_object *original;
	if (ir_pi_view(owner->pi, cursor, &domain, &original, &body)) {
		const struct ir_term *code = ir_datatype_code(data, a[0], data->indices_empty);
		domain = code ? ir_substitute(graph, domain, 1, &(struct ir_binding){self, code}) : NULL;
		const struct ir_object *fresh = ir_object_create(graph, IR_BINDER, original->owner, original->payload);
		const struct ir_term *value = fresh ? ir_reference(graph, fresh) : NULL;
		body = value ? ir_substitute(graph, body, 1, &(struct ir_binding){original, value}) : NULL;
		const struct ir_term *arguments = value ? ir_datatype_arguments_push(data, value, a[3]) : NULL;
		const struct ir_term *rest = body ? ir_lambda(graph, self, body) : NULL;
		const struct ir_term *next = rest && arguments ? build(owner, a[0], a[1], rest, arguments) : NULL;
		out->term = next && domain ? ir_typed_lambda(owner->pi, domain, fresh, next) : NULL;
		return out->term ? 1 : -1;
	}
	const struct ir_term *parts[3];
	if (!ir_cbpv_view(owner->cbpv, IR_CBPV_F, cursor, parts)) return -1;
	if (parts[0] != owner->cbpv->total || parts[1] != owner->cbpv->empty_effects) return -1;
	const struct ir_term *result_indices;
	if (ir_datatype_self_indices(data, owner->cbpv, self, indices, parts[2], &result_indices) != 1) return -1;
	const struct ir_term *ordered = ir_datatype_arguments_reverse(data, a[3], data->arguments_empty);
	const struct ir_term *value = ir_datatype_value(data, a[0], a[1], ordered);
	out->term = value ? ir_cbpv_apply(owner->cbpv, IR_CBPV_RETURN, 1, &value) : NULL;
	return out->term ? 1 : -1;
}

int ir_datatype_compute_init(struct ir_datatype_compute *owner, struct ir_datatypes *data,
	struct ir_pi *pi, struct ir_cbpv *cbpv)
{
	if (data->language != pi->language || data->language != cbpv->language) return 0;
	*owner = (struct ir_datatype_compute){data, pi, cbpv};
	if (!ir_datatype_relation_init(owner) || cbpv->observe) return 0;
	cbpv->observe_state = owner; cbpv->observe = ir_datatype_observe;
	return 1;
}

struct ir_rule ir_datatype_compute_rule(struct ir_datatype_compute *owner)
{
	return (struct ir_rule){owner->data->constructor->as.reference->owner, owner, reduce};
}
