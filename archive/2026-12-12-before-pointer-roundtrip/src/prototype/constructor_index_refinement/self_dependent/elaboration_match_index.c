#include "elaboration_match.h"
#include "../index_default.h"
#include "index_context.h"
#include "declaration.h"
#include "stage_symbols.h"
#include "memory.h"
#include "store.h"

#include <stdlib.h>
#include <string.h>

static const struct ir_term *apply(struct ir_elaboration_match *adapter, const struct ir_term *operation,
	size_t count, const struct ir_term *const *arguments)
{
	return ir_elaboration_apply(adapter->induction->datatype->source, operation, count, arguments);
}

static int last_index(struct ir_datatypes *data, const struct ir_term *indices, const struct ir_term **index)
{
	int found = 0;
	while (indices != data->indices_empty) {
		if (!ir_datatype_arguments_view(data, indices, index, &indices)) return 0;
		found = 1;
	}
	return found;
}

/* The family signature and its bounds are ordinary native metadata. Reading
 * them only proposes syntax; the whole generated induction is checked again. */
int ir_elaboration_match_index_parameters(struct ir_datatypes *data, const struct ir_term *family,
	size_t *count, struct ir_pi_parameter **parameters, const struct ir_term **bound)
{
	const struct ir_term *signature;
	size_t capacity = 0;
	*count = 0; *parameters = NULL;
	if (!ir_datatype_family_view(data, family, NULL, NULL, &signature, NULL)) return 0;
	while (signature != data->indices_empty) {
		struct ir_pi_parameter parameter;
		if (!ir_datatype_indices_view(data, signature, &parameter.domain, bound, &parameter.binder, &signature) ||
			!ir_reserve((void **)parameters, &capacity, *count + 1, sizeof(**parameters))) {
			free(*parameters); *parameters = NULL; *count = 0; return 0;
		}
		(*parameters)[(*count)++] = parameter;
	}
	return *count != 0;
}

static int same_seal(struct ir_datatypes *data, const struct ir_term *left, const struct ir_term *right)
{
	const struct ir_term *l, *r;
	return ir_datatype_family_view(data, left, &l, NULL, NULL, NULL) &&
		ir_datatype_family_view(data, right, &r, NULL, NULL, NULL) &&
		ir_declaration_view(l) && ir_reference_is(r, l->as.reference);
}

static const struct ir_term *paired_parameter(struct ir_graph *graph, const struct ir_object *field,
	const struct ir_term *body)
{
	const struct ir_object *ih = ir_object_create(graph, IR_BINDER, NULL, NULL);
	body = ih ? ir_lambda(graph, ih, body) : NULL;
	return body ? ir_lambda(graph, field, body) : NULL;
}

static const struct ir_term *branch(struct ir_elaboration_match *adapter,
	const struct ir_term *label, const struct ir_term *body, const struct ir_term *tail)
{
	struct ir_datatypes *data = adapter->induction->datatype->rules->data;
	const struct ir_term *row = body ? ir_datatype_branch(data, label, body) : NULL;
	return row ? ir_datatype_branches_push(data, row, tail) : NULL;
}

/* The branch classifier was independently checked by the field-only producer.
 * Substitute its exact field keys into the common constructor description. */
static const struct ir_term *pattern_index(struct ir_elaboration_match *adapter,
	const struct ir_term *family, const struct ir_term *label, const struct ir_term *classifier)
{
	struct ir_elaboration_datatype *owner = adapter->induction->datatype;
	struct ir_datatype_branch_description description = {0};
	const struct ir_term *result = NULL;
	if (ir_datatype_describe_branch(adapter->induction->rules->compute,
		family, label, NULL, 1, &description) != 1) goto done;
	result = description.result_indices;
	for (size_t i = 0; result && i < description.count; ++i) {
		const struct ir_object *key;
		if (!ir_pi_view(owner->pi->pi, classifier, NULL, &key, &classifier)) { result = NULL; break; }
		const struct ir_term *value = ir_reference(owner->rules->data->language->graph, key);
		result = value ? ir_substitute(owner->rules->data->language->graph, result, 1,
			&(struct ir_binding){description.fields[i].binder, value}) : NULL;
	}
	if (result && !ir_cbpv_total_f(owner->cbpv->cbpv, classifier, NULL)) result = NULL;
done:
	ir_datatype_branch_description_destroy(&description);
	const struct ir_term *index;
	return result && last_index(owner->rules->data, result, &index) ? index : NULL;
}

int ir_elaboration_match_index_possible(struct ir_elaboration_match *adapter,
	const struct ir_term *family, const struct ir_term *label)
{
	struct ir_datatype_branch_description description = {0};
	struct ir_datatypes *data = adapter->induction->datatype->rules->data;
	int status = ir_datatype_describe_branch(adapter->induction->rules->compute,
		family, label, NULL, 1, &description);
	const struct ir_term *index;
	if (status == 1 && last_index(data, description.result_indices, &index)) {
		/* index_ready requires a data constructor after normalization. A
		 * freshly bound constructor field is opaque, so this strategy cannot
		 * apply. Undecided expressions still take the original checked path. */
		for (size_t i = 0; i < description.count; ++i)
			if (ir_reference_is(index, description.fields[i].binder)) { status = 0; break; }
	}
	ir_datatype_branch_description_destroy(&description);
	return status;
}

const struct ir_term *ir_elaboration_match_index(struct ir_elaboration_match *adapter,
	const struct ir_term *context, const struct ir_term *environment, const struct ir_term *family,
	const struct ir_term *branches, const struct ir_term *value,
	const struct ir_term *label, const struct ir_term *raw)
{
	const struct ir_term *candidate = ir_elaboration_match_branch(adapter, context, environment, family, label, raw);
	return candidate ? apply(adapter, adapter->index_branch, 7,
		(const struct ir_term *[]){context, environment, family, branches, value, label, candidate}) : NULL;
}

/* Close the identity over the preceding index telescope. A missing branch
 * then needs neither an ambient index key nor a distinguished Nat/Unit. */
const struct ir_term *ir_elaboration_match_index_default(struct ir_elaboration_match *adapter,
	const struct ir_term *domain, size_t count, const struct ir_pi_parameter *parameters,
	const struct ir_term **type)
{
	struct ir_elaboration_datatype *owner = adapter->induction->datatype;
	struct ir_graph *graph = owner->rules->data->language->graph;
	const struct ir_object *key = ir_object_create(graph, IR_BINDER, NULL, NULL);
	const struct ir_term *result = key ? ir_cbpv_apply(owner->cbpv->cbpv, IR_CBPV_F, 3,
		(const struct ir_term *[]){owner->cbpv->cbpv->total, owner->cbpv->cbpv->empty_effects, domain}) : NULL;
	result = result ? ir_pi_type(owner->pi->pi, domain, key, result) : NULL;
	result = result ? ir_pi_parameters(owner->pi->pi, 0, count, parameters, result) : NULL;
	*type = result ? ir_cbpv_apply(owner->cbpv->cbpv, IR_CBPV_U, 1, &result) : NULL;
	const struct ir_term *variable = key ? ir_reference(graph, key) : NULL;
	result = variable ? ir_cbpv_apply(owner->cbpv->cbpv, IR_CBPV_RETURN, 1, &variable) : NULL;
	result = result ? ir_typed_lambda(owner->pi->pi, domain, key, result) : NULL;
	result = result ? ir_pi_parameters(owner->pi->pi, 1, count, parameters, result) : NULL;
	return result && *type ? ir_cbpv_apply(owner->cbpv->cbpv, IR_CBPV_THUNK, 1, &result) : NULL;
}

/* Lift the choice over the dependent index tail and discriminant. Prefix
 * indices remain in the surrounding motive; later domains are instantiated
 * from the same native telescope for both the result type and branch code. */
static const struct ir_term *context_function(struct ir_elaboration_match *adapter,
	const struct ir_match_index_context *context, const struct ir_term *index,
	const struct ir_term *payload, int type_only)
{
	struct ir_elaboration_datatype *owner = adapter->induction->datatype;
	struct ir_datatypes *data = owner->rules->data;
	struct ir_graph *graph = data->language->graph;
	if (!context || context->selected >= context->count) return NULL;
	size_t count = context->count, used = 0;
	if (count > SIZE_MAX / sizeof(struct ir_pi_parameter) || count >= SIZE_MAX / sizeof(struct ir_binding)) return NULL;
	struct ir_pi_parameter *parameters = ir_malloc(count * sizeof(*parameters));
	struct ir_binding *signature = ir_malloc(count * sizeof(*signature));
	struct ir_binding *bindings = ir_malloc((count + 1) * sizeof(*bindings));
	const struct ir_term *result = NULL;
	if (!parameters || !signature || !bindings) goto done;
	for (size_t i = 0; i < count; ++i) {
		const struct ir_object *old = context->formals[i], *key = old;
		const struct ir_term *value = i == context->selected ? index : NULL;
		if (i > context->selected) {
			const struct ir_term *domain = ir_substitute(graph, context->indices[i].domain, i, signature);
			key = ir_object_create(graph, IR_BINDER, old->owner, old->payload);
			if (!domain || !key) goto done;
			parameters[used++] = (struct ir_pi_parameter){domain, key};
		}
		if (!value) value = ir_reference(graph, key);
		if (!value) goto done;
		signature[i] = (struct ir_binding){context->indices[i].binder, value};
		bindings[i] = (struct ir_binding){old, value};
	}
	const struct ir_term *indices = data->indices_empty;
	for (size_t i = count; indices && i; --i)
		indices = ir_datatype_arguments_push(data, bindings[i - 1].value, indices);
	const struct ir_term *domain = indices ? ir_datatype_type(data, context->family, indices) : NULL;
	const struct ir_object *old = context->formals[count];
	const struct ir_object *key = ir_object_create(graph, IR_BINDER, old->owner, old->payload);
	const struct ir_term *value = key ? ir_reference(graph, key) : NULL;
	if (!domain || !value) goto done;
	parameters[used++] = (struct ir_pi_parameter){domain, key};
	bindings[count] = (struct ir_binding){old, value};
	if (type_only) result = ir_cbpv_apply(owner->cbpv->cbpv, IR_CBPV_F, 3,
		(const struct ir_term *[]){owner->cbpv->cbpv->total, owner->cbpv->cbpv->empty_effects, payload});
	else {
		result = ir_substitute(graph, payload, count + 1, bindings);
		result = result ? ir_cbpv_apply(owner->cbpv->cbpv, IR_CBPV_RETURN, 1, &result) : NULL;
	}
	result = result ? ir_pi_parameters(owner->pi->pi, !type_only, used, parameters, result) : NULL;
	result = result ? ir_cbpv_apply(owner->cbpv->cbpv, type_only ? IR_CBPV_U : IR_CBPV_THUNK, 1, &result) : NULL;
done:
	free(parameters); free(signature); free(bindings); return result;
}

static const struct ir_term *index_function(struct ir_elaboration_match *adapter,
	const struct ir_term *family, const struct ir_term *domain, const struct ir_term *bound,
	const struct ir_term *selected, const struct ir_term *payload, size_t count,
	const struct ir_pi_parameter *parameters, const struct ir_term *dummy_type,
	size_t index_count, const struct ir_pi_parameter *indices, const struct ir_match_index_context *context)
{
	struct ir_elaboration_datatype *owner = adapter->induction->datatype;
	struct ir_datatypes *data = owner->rules->data;
	struct ir_graph *graph = data->language->graph;
	const struct ir_term *rows, *body, *label, *tail;
	if (!ir_datatype_family_view(data, family, NULL, NULL, NULL, &rows)) return NULL;
	rows = ir_datatype_schema_rows(data, rows);
	const struct ir_term *branches = data->branches_empty;
	int selected_found = 0;
	while (rows != data->schemas_empty) {
		const struct ir_term *head, *entry[2];
		if (!ir_spine(rows, 2, &head, entry) || head != data->schemas_push ||
			!ir_datatype_schema_view(data, entry[0], &label, NULL, NULL)) return NULL;
		tail = entry[1]; body = dummy_type;
		struct ir_datatype_branch_description description = {0};
		if (ir_datatype_describe_branch(adapter->induction->rules->compute,
			family, label, NULL, 1, &description) != 1) {
			ir_datatype_branch_description_destroy(&description); return NULL;
		}
		const char *name = ir_label_view(label, IR_LABEL_CONSTRUCTOR);
		const char *chosen = ir_label_view(selected, IR_LABEL_CONSTRUCTOR);
		int matches = name && chosen && !strcmp(name, chosen);
		if (matches) selected_found = 1;
		if (matches && description.count != count) { ir_datatype_branch_description_destroy(&description); return NULL; }
		if (matches) body = payload;
		if (context) {
			const struct ir_term *arguments = data->arguments_empty;
			for (size_t i = description.count; arguments && i; --i) {
				const struct ir_object *key = matches ? parameters[i - 1].binder : description.fields[i - 1].binder;
				const struct ir_term *value = ir_reference(graph, key);
				arguments = value ? ir_datatype_arguments_push(data, value, arguments) : NULL;
			}
			const struct ir_term *value = arguments ? ir_datatype_value(data, family, label, arguments) : NULL;
			body = value ? context_function(adapter, context, value, body, 0) : NULL;
		}
		for (size_t i = description.count; body && i; --i)
			body = paired_parameter(graph, matches ? parameters[i - 1].binder : description.fields[i - 1].binder, body);
		ir_datatype_branch_description_destroy(&description);
		branches = body ? branch(adapter, label, body, branches) : NULL;
		if (!branches) return NULL;
		rows = tail;
	}
	if (!selected_found) return NULL;
	const struct ir_object *input = ir_object_create(graph, IR_BINDER, NULL, NULL);
	const struct ir_object *self = ir_object_create(graph, IR_BINDER, NULL, NULL);
	const struct ir_term *value = input ? ir_reference(graph, input) : NULL;
	const struct ir_term *result_type = bound;
	if (context) {
		const struct ir_term *self_value = self ? ir_reference(graph, self) : NULL;
		result_type = self_value ? context_function(adapter, context, self_value, bound, 1) : NULL;
	}
	const struct ir_term *motive = self && result_type ? ir_lambda(graph, self, result_type) : NULL;
	motive = motive ? ir_datatype_motive_lift(data, family, motive) : NULL;
	const struct ir_term *match = value && motive ? ir_datatype_match(data, value, motive, branches) : NULL;
	match = match ? ir_typed_lambda(owner->pi->pi, domain, input, match) : NULL;
	return match ? ir_pi_parameters(owner->pi->pi, 1, index_count, indices, match) : NULL;
}

const struct ir_term *ir_elaboration_match_index_function(struct ir_elaboration_match *adapter,
	const struct ir_term *family, const struct ir_term *domain, const struct ir_term *bound,
	const struct ir_term *selected, const struct ir_term *payload, size_t count,
	const struct ir_pi_parameter *parameters, const struct ir_term *dummy_type,
	size_t index_count, const struct ir_pi_parameter *indices)
{
	return index_function(adapter, family, domain, bound, selected, payload, count,
		parameters, dummy_type, index_count, indices, NULL);
}

const struct ir_term *ir_elaboration_match_index_context_function(struct ir_elaboration_match *adapter,
	const struct ir_term *family, const struct ir_term *domain, const struct ir_term *bound,
	const struct ir_term *selected, const struct ir_term *payload, size_t count,
	const struct ir_pi_parameter *parameters, const struct ir_term *dummy_type,
	const struct ir_match_index_context *context)
{
	const struct ir_term *signature;
	struct ir_datatypes *data = adapter->induction->datatype->rules->data;
	if (!ir_datatype_family_view(data, family, NULL, NULL, &signature, NULL) || signature != data->indices_empty)
		return NULL;
	return index_function(adapter, family, domain, bound, selected, payload, count,
		parameters, dummy_type, 0, NULL, context);
}

/* Unreachable defaults are only proposed after each missing constructor's
 * normalized index is compared with the known actual index constructor. */
static const struct ir_term *missing_cases(struct ir_elaboration_match *adapter,
	const struct ir_term *family, const struct ir_term *provided, const struct ir_term *dummy)
{
	struct ir_elaboration_datatype *owner = adapter->induction->datatype;
	struct ir_datatypes *data = owner->rules->data;
	struct ir_graph *graph = data->language->graph;
	const struct ir_term *rows, *result = data->arguments_empty;
	if (!ir_datatype_family_view(data, family, NULL, NULL, NULL, &rows)) return NULL;
	rows = ir_datatype_schema_rows(data, rows);
	while (rows != data->schemas_empty) {
		const struct ir_term *head, *entry[2], *label;
		if (!ir_spine(rows, 2, &head, entry) || head != data->schemas_push ||
			!ir_datatype_schema_view(data, entry[0], &label, NULL, NULL)) return NULL;
		int present = ir_datatype_branch_lookup(data, provided, label, NULL);
		if (present < 0) return NULL;
		if (!present) {
			struct ir_datatype_branch_description description = {0};
			const struct ir_term *index, *body = NULL;
			if (ir_datatype_describe_branch(adapter->induction->rules->compute,
				family, label, NULL, 1, &description) == 1 &&
				last_index(data, description.result_indices, &index)) {
				const struct ir_term *normal = ir_conversion_request(owner->source->conversion, index);
				body = ir_cbpv_apply(owner->cbpv->cbpv, IR_CBPV_RETURN, 1, &dummy);
				for (size_t i = description.count; body && i; --i)
					body = paired_parameter(graph, description.fields[i - 1].binder, body);
				const struct ir_term *row = body ? ir_datatype_branch(data, label, body) : NULL;
				const struct ir_term *pair = normal ? ir_datatype_arguments_push(data, normal, data->arguments_empty) : NULL;
				pair = row && pair ? ir_datatype_arguments_push(data, row, pair) : NULL;
				body = pair ? ir_datatype_arguments_push(data, pair, result) : NULL;
			}
			ir_datatype_branch_description_destroy(&description);
			if (!body) return NULL;
			result = body;
		}
		rows = entry[1];
	}
	return result;
}

int ir_elaboration_match_index_reduce(struct ir_elaboration_match *adapter, struct ir_graph *graph,
	const struct ir_term *term, struct ir_reduction *out)
{
	struct ir_elaboration_datatype *owner = adapter->induction->datatype;
	struct ir_elaboration *source = owner->source;
	struct ir_datatypes *data = owner->rules->data;
	const struct ir_term *head, *a[10];
	struct ir_sequent checked, value;
	if (ir_spine(term, 7, &head, a) && head == adapter->index_branch) {
		if (!ir_inferred_view(source->inferred, a[6], NULL, &checked)) { out->argument = 6; return 2; }
		if (!ir_inferred_view(source->inferred, a[4], NULL, &value) || checked.kind != IR_COMPUTATION ||
			value.kind != IR_VALUE || !ir_same_context(&checked, &value)) return -1;
		const struct ir_term *indices, *actual;
		if (!ir_datatype_type_view(data, value.classifier, NULL, &indices) || !last_index(data, indices, &actual)) return -1;
		size_t count;
		struct ir_pi_parameter *parameters;
		const struct ir_term *bound;
		if (!ir_elaboration_match_index_parameters(data, a[2], &count, &parameters, &bound)) return -1;
		const struct ir_term *request = ir_conversion_request(source->conversion, parameters[count - 1].domain);
		free(parameters);
		const struct ir_term *pattern = pattern_index(adapter, a[2], a[5], checked.classifier);
		pattern = pattern ? ir_conversion_request(source->conversion, pattern) : NULL;
		actual = ir_conversion_request(source->conversion, actual);
		out->term = request && pattern && actual ? apply(adapter, adapter->index_ready, 10,
			(const struct ir_term *[]){a[0], a[1], a[2], a[3], a[4], a[5], a[6], request, pattern, actual}) : NULL;
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 10, &head, a) && head == adapter->index_ready) {
		const struct ir_term *domain, *pattern, *actual;
		if (!ir_conversion_normal(source->conversion, a[7], &domain)) { out->argument = 7; return 2; }
		if (!ir_conversion_normal(source->conversion, a[8], &pattern)) { out->argument = 8; return 2; }
		if (!ir_conversion_normal(source->conversion, a[9], &actual)) { out->argument = 9; return 2; }
		if (!ir_inferred_view(source->inferred, a[6], NULL, &checked) ||
			!ir_inferred_view(source->inferred, a[4], NULL, &value) ||
			checked.kind != IR_COMPUTATION || value.kind != IR_VALUE || !ir_same_context(&checked, &value)) return -1;
		const struct ir_term *index_family, *indices, *pattern_family, *actual_family, *label, *actual_label, *arguments;
		if (!ir_datatype_type_view(data, domain, &index_family, &indices) ||
			!ir_datatype_value_view(data, pattern, &pattern_family, &label, &arguments) ||
			!ir_datatype_value_view(data, actual, &actual_family, &actual_label, NULL) ||
			!same_seal(data, index_family, pattern_family) || !same_seal(data, index_family, actual_family)) return -1;
		const char *selected = ir_label_view(label, IR_LABEL_CONSTRUCTOR), *at = ir_label_view(actual_label, IR_LABEL_CONSTRUCTOR);
		if (!selected || !at || strcmp(selected, at)) return -1;
		size_t count, prefix = 0;
		if (!ir_datatype_branch_arity(adapter->induction->rules->compute, a[2], a[5], &count) || count > SIZE_MAX / sizeof(struct ir_pi_parameter)) return -1;
		struct ir_pi_parameter *parameters = count ? ir_malloc(count * sizeof(*parameters)) : NULL;
		if (count && !parameters) return -1;
		const struct ir_term *classifier = checked.classifier, *parts[3];
		int result = -1;
		for (size_t i = 0; i < count; ++i)
			if (!ir_pi_view(owner->pi->pi, classifier, &parameters[i].domain, &parameters[i].binder, &classifier)) goto ready_done;
		if (!ir_cbpv_total_f(owner->cbpv->cbpv, classifier, parts)) goto ready_done;
		while (arguments != data->arguments_empty) {
			const struct ir_term *field;
			if (prefix == count || !ir_datatype_arguments_view(data, arguments, &field, &arguments) ||
				!ir_reference_is(field, parameters[prefix++].binder)) goto ready_done;
		}
		for (size_t i = prefix; i < count; ++i)
			if (ir_free_occurs(parts[2], parameters[i].binder) != 0) goto ready_done;
		size_t index_count;
		struct ir_pi_parameter *index_fields;
		const struct ir_term *bound;
		if (!ir_elaboration_match_index_parameters(data, a[2], &index_count, &index_fields, &bound)) goto ready_done;
		const struct ir_term *dummy_type, *dummy = ir_elaboration_match_index_default(adapter, domain,
			index_count - 1, index_fields, &dummy_type);
		const struct ir_term *function = dummy ? ir_elaboration_match_index_function(adapter, index_family, domain,
			bound, label, parts[2], prefix, parameters, dummy_type, index_count - 1, index_fields) : NULL;
		free(index_fields);
		const struct ir_term *missing = function ? missing_cases(adapter, a[2], a[3], dummy) : NULL;
		out->term = missing ? apply(adapter, adapter->index_rows, 9, (const struct ir_term *[]){
			a[0], a[1], a[2], a[4], function, missing, a[3], index_family, label}) : NULL;
		result = out->term ? 1 : -1;
ready_done:
		free(parameters); return result;
	}
	if (ir_spine(term, 9, &head, a) && head == adapter->index_rows) {
		if (a[5] == data->arguments_empty) {
			const struct ir_term *request = ir_elaboration_context(source, a[0], a[1], a[4]);
			request = request ? apply(adapter, source->as_computation, 1, &request) : NULL;
			out->term = request ? apply(adapter, adapter->index_code, 6,
				(const struct ir_term *[]){a[0], a[1], a[2], a[3], a[6], request}) : NULL;
			return out->term ? 1 : -1;
		}
		const struct ir_term *pair, *remaining, *row, *normal, *end, *index;
		if (!ir_datatype_arguments_view(data, a[5], &pair, &remaining) ||
			!ir_datatype_arguments_view(data, pair, &row, &pair) ||
			!ir_datatype_arguments_view(data, pair, &normal, &end) || end != data->arguments_empty) return -1;
		if (!ir_conversion_normal(source->conversion, normal, &index)) {
			/* Put the active normalizer directly in a demanded spine operand. */
			out->term = apply(adapter, adapter->index_rows, 10,
				(const struct ir_term *[]){a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[8], normal});
			return out->term ? 1 : -1;
		}
		const struct ir_term *family, *label, *body;
		const char *wanted = ir_label_view(a[8], IR_LABEL_CONSTRUCTOR);
		if (!ir_datatype_value_view(data, index, &family, &label, NULL) || !same_seal(data, a[7], family)) return -1;
		const char *name = ir_label_view(label, IR_LABEL_CONSTRUCTOR);
		if (!name || !wanted || !strcmp(name, wanted) || !ir_datatype_branch_view(data, row, &label, &body)) return -1;
		const struct ir_term *completed = branch(adapter, label, body, a[6]);
		out->term = completed ? apply(adapter, adapter->index_rows, 9,
			(const struct ir_term *[]){a[0], a[1], a[2], a[3], a[4], remaining, completed, a[7], a[8]}) : NULL;
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 10, &head, a) && head == adapter->index_rows) {
		const struct ir_term *normal;
		if (!ir_conversion_normal(source->conversion, a[9], &normal)) { out->argument = 9; return 2; }
		const struct ir_term *pair, *remaining, *row;
		if (!ir_datatype_arguments_view(data, a[5], &pair, &remaining) ||
			!ir_datatype_arguments_view(data, pair, &row, &pair)) return -1;
		pair = ir_datatype_arguments_push(data, a[9], data->arguments_empty);
		pair = pair ? ir_datatype_arguments_push(data, row, pair) : NULL;
		pair = pair ? ir_datatype_arguments_push(data, pair, remaining) : NULL;
		out->term = pair ? apply(adapter, adapter->index_rows, 9,
			(const struct ir_term *[]){a[0], a[1], a[2], a[3], a[4], pair, a[6], a[7], a[8]}) : NULL;
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 6, &head, a) && head == adapter->index_code) {
		if (!ir_inferred_view(source->inferred, a[5], NULL, &checked)) { out->argument = 5; return 2; }
		if (!ir_inferred_view(source->inferred, a[3], NULL, &value) || checked.kind != IR_COMPUTATION ||
			!ir_same_context(&checked, &value)) return -1;
		const struct ir_object *self = ir_object_create(graph, IR_BINDER, NULL, NULL);
		size_t count;
		struct ir_pi_parameter *parameters;
		const struct ir_term *bound;
		if (!ir_elaboration_match_index_parameters(data, a[2], &count, &parameters, &bound)) return -1;
		const struct ir_term *function = ir_cbpv_apply(owner->cbpv->cbpv, IR_CBPV_THUNK, 1, &checked.subject);
		function = function ? ir_cbpv_apply(owner->cbpv->cbpv, IR_CBPV_FORCE, 1, &function) : NULL;
		const struct ir_term *payload = function;
		for (size_t i = 0; payload && i < count; ++i) {
			const struct ir_term *variable = ir_reference(graph, parameters[i].binder);
			payload = variable ? ir_application(graph, payload, variable) : NULL;
		}
		payload = payload ? ir_cbpv_apply(owner->cbpv->cbpv, IR_CBPV_EXTRACT, 1, &payload) : NULL;
		const struct ir_term *type = payload ? ir_cbpv_apply(owner->cbpv->cbpv, IR_CBPV_F, 3,
			(const struct ir_term *[]){owner->cbpv->cbpv->total, owner->cbpv->cbpv->empty_effects, payload}) : NULL;
		const struct ir_term *motive = type && self ? ir_lambda(graph, self, type) : NULL;
		for (size_t i = count; motive && i; --i) motive = ir_lambda(graph, parameters[i - 1].binder, motive);
		free(parameters);
		const struct ir_term *environment = ir_elaboration_binding(source, a[1], checked.subject, a[5]);
		out->term = motive && environment ? ir_elaboration_match_lower(adapter,
			a[0], environment, a[2], motive, a[4], value.subject) : NULL;
		return out->term ? 1 : -1;
	}
	return 0;
}
