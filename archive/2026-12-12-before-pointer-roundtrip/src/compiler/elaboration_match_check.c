#include "elaboration_match.h"
#include "memory.h"

#include <stdlib.h>
#include <string.h>

static const struct ir_term *apply(struct ir_elaboration_match *adapter,
	const struct ir_term *operation, size_t count, const struct ir_term *const *arguments)
{
	return ir_elaboration_apply(adapter->induction->datatype->source, operation, count, arguments);
}

/* A proposed motive abstracts only distinct variable arguments. Instantiation
 * restores the expected type by ordinary substitution; native induction still
 * checks the full motive and every branch. Other index shapes keep fallback. */
static int expected_motive(struct ir_elaboration_match *adapter, const struct ir_term *family,
	const struct ir_term *actuals, const struct ir_term *subject,
	const struct ir_term *expected, const struct ir_term **result)
{
	struct ir_datatypes *data = adapter->induction->datatype->rules->data;
	struct ir_graph *graph = data->language->graph;
	const struct ir_term *signature, *cursor = actuals, *value;
	*result = NULL;
	if (!ir_datatype_family_view(data, family, NULL, NULL, &signature, NULL)) return 0;
	size_t count = 0;
	while (signature != data->indices_empty) {
		if (!ir_datatype_indices_view(data, signature, NULL, NULL, NULL, &signature) ||
			!ir_datatype_arguments_view(data, cursor, &value, &cursor) ||
			value->kind != IR_REFERENCE || value->as.reference->kind != IR_BINDER) return 0;
		if (count == SIZE_MAX - 1) return -2;
		++count;
	}
	if (cursor != data->indices_empty) return 0;
	if (count + 1 > SIZE_MAX / sizeof(struct ir_binding) ||
		count + 1 > SIZE_MAX / sizeof(const struct ir_object *)) return -2;
	struct ir_binding *bindings = ir_calloc(count + 1, sizeof(*bindings));
	const struct ir_object **keys = ir_calloc(count + 1, sizeof(*keys));
	int status = -2, changed = 0;
	size_t used = count;
	if (!bindings || !keys) goto done;
	cursor = actuals;
	for (size_t i = 0; i <= count; ++i) {
		keys[i] = ir_object_create(graph, IR_BINDER, NULL, NULL);
		const struct ir_term *key = keys[i] ? ir_reference(graph, keys[i]) : NULL;
		if (!key) goto done;
		if (i < count) {
			if (!ir_datatype_arguments_view(data, cursor, &value, &cursor)) { status = 0; goto done; }
		} else {
			if (subject->kind != IR_REFERENCE || subject->as.reference->kind != IR_BINDER) continue;
			value = subject; ++used;
		}
		for (size_t j = 0; j < i; ++j)
			if (bindings[j].binder == value->as.reference) { status = 0; goto done; }
		bindings[i] = (struct ir_binding){value->as.reference, key};
		int occurs = ir_free_occurs(expected, value->as.reference);
		if (occurs < 0) goto done;
		changed |= occurs;
	}
	if (!changed) { status = 0; goto done; }
	const struct ir_term *body = ir_substitute(graph, expected, used, bindings);
	body = body ? ir_lambda(graph, keys[count], body) : NULL;
	for (size_t i = count; body && i; --i) body = ir_lambda(graph, keys[i - 1], body);
	*result = body;
	status = body ? 1 : -2;
done:
	free(bindings); free(keys); return status;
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

/* This is a structural guard on a proposal, not an impossibility axiom. The
 * generated ordinary induction still checks coverage and every actual body. */
static int disjoint_results(struct ir_elaboration_match *adapter, const struct ir_term *family,
	const struct ir_term *index_family, const struct ir_term *actual_label)
{
	struct ir_datatypes *data = adapter->induction->datatype->rules->data;
	const struct ir_term *rows;
	if (!ir_datatype_family_view(data, family, NULL, NULL, NULL, &rows)) return 0;
	rows = ir_datatype_schema_rows(data, rows);
	while (rows != data->schemas_empty) {
		const struct ir_term *row, *label, *index, *result_family, *result_label;
		if (!ir_datatype_schemas_view(data, rows, &row, &rows) ||
			!ir_datatype_schema_view(data, row, &label, NULL, NULL)) return 0;
		struct ir_datatype_branch_description description = {0};
		int status = ir_datatype_describe_branch(adapter->induction->rules->compute, family, label, NULL, 1, &description);
		if (status == 1) status = last_index(data, description.result_indices, &index) &&
			ir_datatype_value_view(data, index, &result_family, &result_label, NULL);
		if (status == 1) status = ir_alpha_equal(index_family, result_family);
		if (status == 1) {
			const char *wanted = ir_label_view(actual_label, IR_LABEL_CONSTRUCTOR);
			const char *found = ir_label_view(result_label, IR_LABEL_CONSTRUCTOR);
			status = wanted && found && strcmp(wanted, found) != 0;
		}
		ir_datatype_branch_description_destroy(&description);
		if (status != 1) return status;
	}
	return 1;
}

static const struct ir_term *quote_branches(struct ir_elaboration_match *adapter,
	const struct ir_term *family, const struct ir_term *rows)
{
	struct ir_elaboration_datatype *owner = adapter->induction->datatype;
	struct ir_datatypes *data = owner->rules->data;
	struct ir_graph *graph = data->language->graph;
	const struct ir_term *result = data->branches_empty;
	while (rows != data->branches_empty) {
		const struct ir_term *head, *entry[2], *label, *body;
		size_t fields;
		if (!ir_spine(rows, 2, &head, entry) || head != data->branches_push ||
			!ir_datatype_branch_view(data, entry[0], &label, &body) ||
			!ir_datatype_branch_arity(adapter->induction->rules->compute, family, label, &fields) ||
			fields > SIZE_MAX / (2 * sizeof(const struct ir_object *))) return NULL;
		const struct ir_object **keys = fields ? ir_malloc(2 * fields * sizeof(*keys)) : NULL;
		if (fields && !keys) return NULL;
		for (size_t i = 0; body && i < 2 * fields; ++i) {
			if (body->kind != IR_LAMBDA) { body = NULL; break; }
			keys[i] = body->as.lambda.binder; body = body->as.lambda.body;
		}
		body = body ? ir_cbpv_apply(owner->cbpv->cbpv, IR_CBPV_THUNK, 1, &body) : NULL;
		for (size_t i = 2 * fields; body && i; --i) body = ir_lambda(graph, keys[i - 1], body);
		free(keys);
		const struct ir_term *row = body ? ir_datatype_branch(data, label, body) : NULL;
		result = row ? ir_datatype_branches_push(data, row, result) : NULL;
		if (!result) return NULL;
		rows = entry[1];
	}
	return ir_datatype_branches_reverse(data, result);
}

static const struct ir_term *empty_fiber(struct ir_elaboration_match *adapter,
	const struct ir_term *const *a, const struct ir_sequent *value,
	const struct ir_sequent *expected, const struct ir_sequent *probe)
{
	struct ir_elaboration_datatype *owner = adapter->induction->datatype;
	struct ir_elaboration *source = owner->source;
	struct ir_datatypes *data = owner->rules->data;
	struct ir_graph *graph = data->language->graph;
	const struct ir_term *family, *actuals, *classifier = probe->classifier, *index_family, *index, *label, *arguments;
	if (!ir_datatype_type_view(data, value->classifier, &family, &actuals)) return NULL;
	size_t fields;
	if (!ir_datatype_branch_arity(adapter->induction->rules->compute, family, a[5], &fields)) return NULL;
	for (size_t i = 0; i < fields; ++i)
		if (!ir_pi_view(owner->pi->pi, classifier, NULL, NULL, &classifier)) return NULL;
	const struct ir_term *cursor = probe->classifier;
	for (size_t i = 0; i < fields; ++i) {
		const struct ir_object *key;
		if (!ir_pi_view(owner->pi->pi, cursor, NULL, &key, &cursor) || ir_free_occurs(classifier, key) != 0) return NULL;
	}
	if (!last_index(data, actuals, &index) ||
		!ir_datatype_value_view(data, index, &index_family, &label, &arguments) || arguments != data->arguments_empty) return NULL;
	if (disjoint_results(adapter, family, index_family, label) != 1) return NULL;
	struct ir_pi_parameter *indices = NULL;
	size_t count;
	const struct ir_term *bound;
	if (!ir_elaboration_match_index_parameters(data, family, &count, &indices, &bound)) return NULL;
	struct ir_binding *bindings = ir_malloc(count * sizeof(*bindings));
	const struct ir_term *result = NULL, *domain_family, *domain_indices;
	if (!bindings || !ir_datatype_type_view(data, indices[count - 1].domain, &domain_family, &domain_indices) ||
		domain_indices != data->indices_empty || ir_alpha_equal(domain_family, index_family) != 1) goto done;
	for (size_t i = 0; i + 1 < count; ++i) {
		const struct ir_term *actual;
		if (!ir_datatype_arguments_view(data, actuals, &actual, &actuals) ||
			actual->kind != IR_REFERENCE || actual->as.reference->kind != IR_BINDER) goto done;
		for (size_t j = 0; j < i; ++j) if (bindings[j].binder == actual->as.reference) goto done;
		const struct ir_term *formal = ir_reference(graph, indices[i].binder);
		if (!formal) goto done;
		bindings[i] = (struct ir_binding){actual->as.reference, formal};
	}
	const struct ir_term *target = ir_substitute(graph, expected->subject, count - 1, bindings);
	const struct ir_term *payload = target ? ir_cbpv_apply(owner->cbpv->cbpv, IR_CBPV_U, 1, &target) : NULL;
	const struct ir_term *default_type = ir_cbpv_apply(owner->cbpv->cbpv, IR_CBPV_U, 1, &classifier);
	const struct ir_term *function = payload && default_type ? ir_elaboration_match_index_function(adapter,
		index_family, indices[count - 1].domain, expected->classifier, label, payload, 0, NULL, default_type, 0, NULL) : NULL;
	const struct ir_term *at = ir_reference(graph, indices[count - 1].binder);
	const struct ir_term *code = function && at ? ir_application(graph, function, at) : NULL;
	code = code ? ir_cbpv_apply(owner->cbpv->cbpv, IR_CBPV_EXTRACT, 1, &code) : NULL;
	const struct ir_term *motive = code ? ir_cbpv_apply(owner->cbpv->cbpv, IR_CBPV_F, 3,
		(const struct ir_term *[]){owner->cbpv->cbpv->total, owner->cbpv->cbpv->empty_effects, code}) : NULL;
	const struct ir_object *self = ir_object_create(graph, IR_BINDER, NULL, NULL);
	motive = motive && self ? ir_lambda(graph, self, motive) : NULL;
	for (size_t i = count; motive && i; --i) motive = ir_lambda(graph, indices[i - 1].binder, motive);
	const struct ir_term *branches = motive ? quote_branches(adapter, family, a[2]) : NULL;
	result = branches ? ir_elaboration_match_lower_direct(adapter, a[0], a[1], family, motive, branches, value->subject) : NULL;
	result = result ? ir_elaboration_native(source, owner->cbpv->extract, 1, &result) : NULL;
	result = result ? ir_elaboration_native(source, owner->cbpv->force, 1, &result) : NULL;
	result = result ? ir_elaboration_native(source, source->inferred->verifier->proof_require, 2,
		(const struct ir_term *[]){a[6], result}) : NULL;
done:
	free(bindings); free(indices); return result;
}

int ir_elaboration_match_check_first(void *state, struct ir_elaboration *source,
	const struct ir_term *term, const struct ir_term **child)
{
	(void)source; (void)child;
	struct ir_elaboration_datatype *owner = state;
	const struct ir_term *head, *a[3];
	return owner->match && ir_spine(term, 3, &head, a) && head == owner->rules->data->match &&
		a[1] == owner->rules->data->match_infer;
}

int ir_elaboration_match_check(void *state, struct ir_elaboration *source,
	const struct ir_elaboration_input *input, const struct ir_term *expected, const struct ir_term **out)
{
	struct ir_elaboration_datatype *owner = state;
	struct ir_elaboration_match *adapter = owner->match;
	const struct ir_term *head, *a[3];
	struct ir_sequent target;
	if (!adapter || !ir_spine(input->term, 3, &head, a) || head != owner->rules->data->match ||
		a[1] != owner->rules->data->match_infer ||
		!ir_inferred_view(source->inferred, expected, NULL, &target) || target.kind != IR_COMPUTATION_TYPE) return 0;
	const struct ir_term *value = ir_elaboration_context(source, input->context, input->environment, a[0]);
	value = value ? apply(adapter, source->as_value, 1, &value) : NULL;
	*out = value ? apply(adapter, adapter->check_scrutinee, 5,
		(const struct ir_term *[]){input->context, input->environment, a[2], expected, value}) : NULL;
	return *out ? 2 : -2;
}

int ir_elaboration_match_check_reduce(struct ir_elaboration_match *adapter, struct ir_graph *graph,
	const struct ir_term *term, struct ir_reduction *out)
{
	struct ir_elaboration *source = adapter->induction->datatype->source;
	struct ir_datatypes *data = adapter->induction->datatype->rules->data;
	const struct ir_term *head, *a[7], *family, *actuals;
	int probing = ir_spine(term, 7, &head, a) && head == adapter->check_branch;
	if (!probing && (!ir_spine(term, 5, &head, a) || head != adapter->check_scrutinee)) return 0;
	struct ir_sequent value, expected, probe;
	if (!ir_inferred_view(source->inferred, a[4], NULL, &value)) { out->argument = 4; return 2; }
	if (!ir_inferred_view(source->inferred, a[3], NULL, &expected)) { out->argument = 3; return 2; }
	if (value.kind != IR_VALUE || expected.kind != IR_COMPUTATION_TYPE || !ir_same_context(&value, &expected) ||
		!ir_datatype_type_view(data, value.classifier, &family, &actuals)) return -1;
	a[1] = ir_elaboration_binding(source, a[1], value.subject, a[4]);
	if (!a[1]) return -2;
	struct ir_elaboration_datatype *owner = adapter->induction->datatype;
	if (!probing && owner->match_view) {
		int status = owner->match_view(owner->match_view_state, family, a[2], &a[2]);
		if (status != 1) return status;
	}
	if (probing) {
		if (!ir_inferred_view(source->inferred, a[6], NULL, &probe)) { out->argument = 6; return 2; }
		if (probe.kind != IR_COMPUTATION || !ir_same_context(&probe, &value)) return -1;
		out->term = empty_fiber(adapter, a, &value, &expected, &probe);
		return out->term ? 1 : -1;
	}
	const struct ir_object *self = ir_object_create(graph, IR_BINDER, NULL, NULL);
	const struct ir_term *motive = self ? ir_lambda(graph, self, expected.subject) : NULL;
	motive = motive ? ir_datatype_motive_lift(data, family, motive) : NULL;
	const struct ir_term *primary = motive ? ir_elaboration_match_lower(adapter, a[0], a[1], family, motive, a[2], value.subject) : NULL;
	int generalized = expected_motive(adapter, family, actuals, value.subject, expected.subject, &motive);
	if (generalized < 0) return generalized;
	if (generalized) {
		const struct ir_term *preferred = ir_elaboration_match_lower(adapter,
			a[0], a[1], family, motive, a[2], value.subject);
		primary = preferred && primary ? apply(adapter, source->attempt, 2,
			(const struct ir_term *[]){preferred, primary}) : NULL;
	}
	const struct ir_term *entry[2], *label, *raw;
	if (!ir_spine(a[2], 2, &head, entry) || head != data->branches_push ||
		!ir_datatype_branch_view(data, entry[0], &label, &raw)) { out->term = primary; return primary ? 1 : -2; }
	const struct ir_term *branch = ir_elaboration_match_branch(adapter, a[0], a[1], family, label, raw);
	const struct ir_term *fallback = branch ? apply(adapter, adapter->check_branch, 7,
		(const struct ir_term *[]){a[0], a[1], a[2], a[3], a[4], label, branch}) : NULL;
	out->term = primary && fallback ? apply(adapter, source->attempt, 2,
		(const struct ir_term *[]){primary, fallback}) : NULL;
	return out->term ? 1 : -2;
}
