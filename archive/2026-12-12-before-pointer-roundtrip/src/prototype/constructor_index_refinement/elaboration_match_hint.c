#include "elaboration_match.h"
#include "observed_hint.h"
#include "elaboration_pi.h"
#include "memory.h"
#include "pattern.h"

#include <stdlib.h>

static const struct ir_term *apply(struct ir_elaboration_match *adapter, const struct ir_term *operation,
	size_t count, const struct ir_term *const *arguments)
{
	return ir_elaboration_apply(adapter->induction->datatype->source, operation, count, arguments);
}

/* Probe only the shared constructor telescope, replacing the entire authored
 * body by a universe. It assumes no type for an IH or the original body. */
const struct ir_term *ir_elaboration_match_hint_branch(struct ir_elaboration_match *adapter,
	const struct ir_term *context, const struct ir_term *environment, const struct ir_term *family,
	const struct ir_term *label, const struct ir_term *raw, const struct ir_term *continuation)
{
	return ir_elaboration_match_hint_observed(adapter, context, environment, family,
		label, raw, continuation, NULL);
}

const struct ir_term *ir_elaboration_match_hint_observed(struct ir_elaboration_match *adapter,
	const struct ir_term *context, const struct ir_term *environment, const struct ir_term *family,
	const struct ir_term *label, const struct ir_term *raw, const struct ir_term *continuation,
	const struct ir_term *observation)
{
	struct ir_elaboration_datatype *owner = adapter->induction->datatype;
	struct ir_graph *graph = owner->rules->data->language->graph;
	size_t count = 0;
	const struct ir_term *cursor = raw;
	while (cursor && cursor->kind == IR_LAMBDA) {
		if (cursor->as.lambda.body->kind != IR_LAMBDA) return NULL;
		++count; cursor = cursor->as.lambda.body->as.lambda.body;
	}
	if (count > SIZE_MAX / (2 * sizeof(const struct ir_object *))) return NULL;
	const struct ir_object **binders = count ? ir_malloc(2 * count * sizeof(*binders)) : NULL;
	if (count && !binders) return NULL;
	cursor = raw;
	const struct ir_term *probe = ir_universe(owner->pi->pi, "0");
	for (size_t i = 0; i < 2 * count; ++i) {
		if (cursor->kind != IR_LAMBDA) { probe = NULL; break; }
		binders[i] = cursor->as.lambda.binder; cursor = cursor->as.lambda.body;
	}
	for (size_t i = 2 * count; probe && i; --i) probe = ir_lambda(graph, binders[i - 1], probe);
	free(binders);
	probe = probe ? ir_elaboration_match_branch(adapter, context, environment, family, label, probe) : NULL;
	return probe ? apply(adapter, adapter->hint_probe, 8,
		(const struct ir_term *[]){context, environment, family, label, raw, continuation, probe,
			observation ? observation : owner->source->empty}) : NULL;
}

static int hint_view(struct ir_elaboration *source, const struct ir_term *term,
	const struct ir_term *operation, const struct ir_term **arguments)
{
	const struct ir_term *head;
	if (ir_spine(term, 8, &head, arguments) && head == operation) return 1;
	if (!ir_spine(term, 7, &head, arguments) || head != operation) return 0;
	arguments[7] = source->empty; return 1;
}

/* A constructor index can determine branch fields even when another index
 * determines the result family. Reuse the shared scoped pattern proposal,
 * then the existing preimage builder. The complete induction is still checked. */
static int observed_preimage(struct ir_elaboration_match *adapter,
	const struct ir_term *observation, const struct ir_term *family, const struct ir_term *label,
	size_t count, const struct ir_term *arguments, const struct ir_term *classifier,
	const struct ir_term **motive)
{
	struct ir_elaboration_datatype *owner = adapter->induction->datatype;
	struct ir_datatypes *data = owner->rules->data;
	struct ir_graph *graph = data->language->graph;
	struct ir_sequent actual;
	const struct ir_term *actual_family, *actual_indices;
	*motive = NULL;
	if (!count || observation == owner->source->empty ||
		!ir_inferred_view(owner->source->inferred, observation, NULL, &actual) || actual.kind != IR_VALUE ||
		!ir_datatype_type_view(data, actual.classifier, &actual_family, &actual_indices) ||
		ir_alpha_equal(family, actual_family) != 1) return 0;
	struct ir_datatype_branch_description description = {0};
	const struct ir_object **holes = NULL;
	struct ir_binding *fields = NULL, *bindings = NULL;
	int status = -1;
	if (ir_datatype_describe_branch(adapter->induction->rules->compute,
		family, label, NULL, 1, &description) != 1 || description.count != count) { status = 0; goto done; }
	if (count > SIZE_MAX / sizeof(*fields)) { ir_memory_fail(); goto done; }
	holes = ir_malloc(count * sizeof(*holes)); fields = ir_malloc(count * sizeof(*fields));
	bindings = ir_calloc(count, sizeof(*bindings));
	if (!holes || !fields || !bindings) goto done;
	const struct ir_term *cursor = arguments;
	for (size_t i = 0; i < count; ++i) {
		const struct ir_term *value;
		if (!ir_datatype_arguments_view(data, cursor, &value, &cursor) ||
			value->kind != IR_REFERENCE || value->as.reference->kind != IR_BINDER) { status = 0; goto done; }
		holes[i] = value->as.reference;
		fields[i] = (struct ir_binding){description.fields[i].binder, value};
	}
	if (cursor != data->arguments_empty) { status = 0; goto done; }
	cursor = ir_substitute(graph, description.result_indices, count, fields);
	if (!cursor) goto done;
	while (cursor != data->indices_empty && actual_indices != data->indices_empty) {
		const struct ir_term *pattern, *value;
		if (!ir_datatype_arguments_view(data, cursor, &pattern, &cursor) ||
			!ir_datatype_arguments_view(data, actual_indices, &value, &actual_indices)) { status = 0; goto done; }
		if (!ir_datatype_value_view(data, value, NULL, NULL, NULL)) continue;
		status = ir_pattern_match(graph, pattern, value, count, holes, bindings);
		if (status != 1) goto done;
	}
	if (cursor != data->indices_empty || actual_indices != data->indices_empty) { status = 0; goto done; }
	size_t bound = 0;
	for (size_t i = 0; i < count; ++i) if (bindings[i].value) bindings[bound++] = bindings[i];
	if (!bound) { status = 0; goto done; }
	arguments = ir_substitute(graph, arguments, bound, bindings);
	classifier = ir_substitute(graph, classifier, bound, bindings);
	if (!arguments || !classifier) { status = -1; goto done; }
	*motive = ir_datatype_branch_preimage(adapter->induction->rules->compute,
		family, label, arguments, classifier);
	status = *motive ? 1 : 0;
done:
	free(holes); free(fields); free(bindings);
	ir_datatype_branch_description_destroy(&description); return status;
}

int ir_elaboration_match_hint(void *state, struct ir_elaboration *source,
	const struct ir_elaboration_input *input, const struct ir_term **out)
{
	struct ir_elaboration_datatype *owner = state;
	struct ir_elaboration_match *adapter = owner->match;
	const struct ir_term *head, *a[3];
	if (!adapter || !ir_spine(input->term, 3, &head, a) || head != owner->rules->data->match ||
		a[1] != owner->rules->data->match_infer) return 0;
	const struct ir_term *value = ir_elaboration_context(source, input->context, input->environment, a[0]);
	value = value ? ir_elaboration_apply(source, source->as_value, 1, &value) : NULL;
	*out = value ? apply(adapter, adapter->hint_match, 4,
		(const struct ir_term *[]){input->context, input->environment, a[2], value}) : NULL;
	return *out ? 1 : -2;
}

int ir_elaboration_match_hint_reduce(struct ir_elaboration_match *adapter, struct ir_graph *graph,
	const struct ir_term *term, struct ir_reduction *out)
{
	struct ir_elaboration_datatype *owner = adapter->induction->datatype;
	struct ir_elaboration *source = owner->source;
	struct ir_datatypes *data = owner->rules->data;
	const struct ir_term *head, *a[8];
	struct ir_sequent checked, probe;
	if (hint_view(source, term, adapter->hint_probe, a)) {
		if (!ir_inferred_view(source->inferred, a[6], NULL, &probe)) { out->argument = 6; return 2; }
		if (probe.kind != IR_COMPUTATION) return -1;
		struct ir_datatype_branch_description description = {0};
		if (ir_datatype_describe_branch(adapter->induction->rules->compute, a[2], a[3], NULL, 1, &description) != 1) {
			ir_datatype_branch_description_destroy(&description); return -1;
		}
		const struct ir_term *body = a[4], *classifier = probe.classifier, *context = a[0];
		const struct ir_object *last = NULL;
		int status = -1;
		for (size_t i = 0; i < description.count; ++i) {
			struct ir_datatype_branch_field *field = &description.fields[i];
			if (!ir_pi_view(owner->pi->pi, classifier, &field->domain, &last, &classifier)) goto probe_done;
			field->binder = last; field->value = ir_reference(graph, last);
			if (!field->value) { status = -2; goto probe_done; }
		}
		if (description.count) {
			status = ir_elaboration_pi_scope(source, owner->pi, a[6], last, &context, NULL);
			if (status != 1) { status = status < 0 ? -2 : -1; goto probe_done; }
		}
		if (ir_datatype_branch_bind(graph, &description, body, 1, &body) != 1) { status = -1; goto probe_done; }
		const struct ir_term *hint = body ? ir_elaboration_result_hint(source, context, a[1], body) : NULL;
		out->term = hint ? apply(adapter, adapter->hint_branch, 8,
			(const struct ir_term *[]){a[0], a[1], a[2], a[3], a[5], a[6], hint, a[7]}) : NULL;
		status = out->term ? 1 : -2;
probe_done:
		ir_datatype_branch_description_destroy(&description); return status;
	}
	if (hint_view(source, term, adapter->hint_branch, a)) {
		if (!ir_inferred_view(source->inferred, a[6], NULL, &checked)) { out->argument = 6; return 2; }
		if (checked.kind != IR_COMPUTATION_TYPE || !ir_inferred_view(source->inferred, a[5], NULL, &probe)) return -1;
		size_t count;
		if (!ir_datatype_branch_arity(adapter->induction->rules->compute, a[2], a[3], &count)) return -1;
		const struct ir_term *classifier = probe.classifier, *arguments = data->arguments_empty;
		for (size_t i = 0; i < count; ++i) {
			const struct ir_object *binder;
			if (!ir_pi_view(owner->pi->pi, classifier, NULL, &binder, &classifier)) return -1;
			const struct ir_term *variable = ir_reference(graph, binder);
			arguments = variable ? ir_datatype_arguments_push(data, variable, arguments) : NULL;
			if (!arguments) return -2;
		}
		arguments = ir_datatype_arguments_reverse(data, arguments, data->arguments_empty);
		const struct ir_term *motive = arguments ? ir_datatype_branch_preimage(adapter->induction->rules->compute,
			a[2], a[3], arguments, checked.subject) : NULL;
		const struct ir_term *preimage = motive ? ir_application(graph, a[4], motive) : NULL;
		const struct ir_term *formed = ir_elaboration_context(source, a[0], a[1], checked.subject);
		formed = formed ? apply(adapter, source->as_type, 1, &formed) : NULL;
		const struct ir_term *constant = formed ? apply(adapter, adapter->hint_constant, 3,
			(const struct ir_term *[]){a[2], a[4], formed}) : NULL;
		int duplicate = motive ? ir_elaboration_match_constant_preimage(adapter, a[2], motive, checked.subject) : 0;
		if (duplicate < 0) return -1;
		out->term = constant && preimage && !duplicate ? apply(adapter, source->attempt, 2,
			(const struct ir_term *[]){constant, preimage}) : constant;
		const struct ir_term *specialized = NULL;
		int observed = observed_preimage(adapter, a[7], a[2], a[3], count, arguments, checked.subject, &specialized);
		if (observed < 0) return -2;
		if (observed && out->term) {
			specialized = ir_application(graph, a[4], specialized);
			out->term = specialized ? apply(adapter, source->attempt, 2,
				(const struct ir_term *[]){specialized, out->term}) : NULL;
		}
		return out->term ? 1 : -2;
	}
	if (ir_spine(term, 3, &head, a) && head == adapter->hint_constant) {
		if (!ir_inferred_view(source->inferred, a[2], NULL, &checked)) { out->argument = 2; return 2; }
		if (checked.kind != IR_COMPUTATION_TYPE) return -1;
		const struct ir_object *key = ir_object_create(graph, IR_BINDER, NULL, NULL);
		const struct ir_term *motive = key ? ir_lambda(graph, key, checked.subject) : NULL;
		motive = motive ? ir_datatype_motive_lift(data, a[0], motive) : NULL;
		out->term = motive ? ir_application(graph, a[1], motive) : NULL;
		return out->term ? 1 : -2;
	}
	if (ir_spine(term, 4, &head, a) && head == adapter->hint_match) {
		if (!ir_inferred_view(source->inferred, a[3], NULL, &checked)) { out->argument = 3; return 2; }
		const struct ir_term *family, *indices;
		if (checked.kind != IR_VALUE || !ir_datatype_type_view(data, checked.classifier, &family, &indices)) return -1;
		const struct ir_object *key = ir_object_create(graph, IR_BINDER, NULL, NULL);
		const struct ir_term *motive = key ? ir_reference(graph, key) : NULL;
		const struct ir_term *instance = motive;
		while (instance && indices != data->indices_empty) {
			const struct ir_term *index;
			if (!ir_datatype_arguments_view(data, indices, &index, &indices)) return -1;
			instance = ir_application(graph, instance, index);
		}
		instance = instance ? ir_application(graph, instance, checked.subject) : NULL;
		const struct ir_term *formed = instance ? ir_elaboration_normalized_context(source, a[0], a[1], instance) : NULL;
		formed = formed ? apply(adapter, source->as_type, 1, &formed) : NULL;
		const struct ir_term *continuation = formed ? ir_lambda(graph, key, formed) : NULL;
		const struct ir_term *rows = a[2], *result = NULL;
		while (rows != data->branches_empty) {
			const struct ir_term *entry[2], *label, *body;
			if (!ir_spine(rows, 2, &head, entry) || head != data->branches_push ||
				!ir_datatype_branch_view(data, entry[0], &label, &body)) return -1;
			const struct ir_term *candidate = continuation ? ir_elaboration_match_hint_observed(adapter,
				a[0], a[1], family, label, body, continuation, a[3]) : NULL;
			if (!candidate) return -1;
			result = result ? apply(adapter, source->attempt, 2, (const struct ir_term *[]){candidate, result}) : candidate;
			if (!result) return -2;
			rows = entry[1];
		}
		out->term = result; return result ? 1 : -1;
	}
	return 0;
}
