#include "elaboration_match.h"
#include "../index_default.h"
#include "index_context.h"
#include "memory.h"
#include "store.h"

#include <stdlib.h>
#include <string.h>

/* Transient syntax construction only. The completed candidate retains its
 * motive, parameter domains, branches and original arguments as ordinary IR. */
struct context_refinement {
	struct ir_pi_parameter *context, *parameters, *pattern_fields, *pattern_indices, *motive_indices;
	unsigned char *affected, *selected;
	struct ir_binding *bindings;
	const struct ir_object **formals;
	struct ir_binding *index_terms;
	size_t *index_bindings;
	size_t context_count, parameter_count, binding_count, target_count, index_count;
	size_t binding_capacity, formal_capacity, index_capacity;
	size_t pattern_count, pattern_index, pattern_binding, pattern_index_count, motive_index_count;
	int has_self;
	const struct ir_term *motive_body, *pattern_family, *pattern_label, *pattern_domain, *pattern_arguments;
};

static void destroy(struct context_refinement *r)
{
	free(r->context); free(r->parameters); free(r->affected); free(r->selected);
	free(r->bindings); free(r->formals); free(r->pattern_fields); free(r->pattern_indices);
	free(r->motive_indices); free(r->index_terms); free(r->index_bindings);
	*r = (struct context_refinement){0};
}

static int target(const struct context_refinement *r, const struct ir_object *binder)
{
	for (size_t i = 0; i < r->target_count; ++i) if (r->bindings[i].binder == binder) return 1;
	return 0;
}

static int binding(struct context_refinement *r, const struct ir_object *binder, const struct ir_term *value)
{
	for (size_t i = 0; i < r->binding_count; ++i) if (r->bindings[i].binder == binder) return 0;
	if (!value || !ir_reserve((void **)&r->bindings, &r->binding_capacity,
		r->binding_count + 1, sizeof(*r->bindings))) return -1;
	r->bindings[r->binding_count++] = (struct ir_binding){binder, value}; return 1;
}

static int formal(struct context_refinement *r, const struct ir_object *binder)
{
	if (!ir_reserve((void **)&r->formals, &r->formal_capacity,
		r->index_count + 1, sizeof(*r->formals)) ||
		!ir_reserve((void **)&r->index_bindings, &r->index_capacity,
			r->index_count + 1, sizeof(*r->index_bindings))) return 0;
	r->index_bindings[r->index_count] = SIZE_MAX;
	r->formals[r->index_count++] = binder; return 1;
}

static int prepare_pattern(struct ir_elaboration_match *adapter,
	struct context_refinement *r, const struct ir_term *actual, const struct ir_term *domain)
{
	struct ir_datatypes *data = adapter->induction->datatype->rules->data;
	const struct ir_term *arguments, *signature, *domain_family, *bound;
	if (!ir_datatype_value_view(data, actual, &r->pattern_family, &r->pattern_label, &arguments) ||
		!ir_datatype_family_view(data, r->pattern_family, NULL, NULL, &signature, NULL) ||
		!ir_datatype_type_view(data, domain, &domain_family, &r->pattern_arguments) ||
		ir_alpha_equal(domain_family, r->pattern_family) != 1) return 0;
	/* The dependent domain comes from the checked family telescope. Its
	 * preceding formal indices are actual arguments of the type-code function. */
	for (size_t i = 0; i < r->binding_count; ++i) {
		int used = ir_free_occurs(r->pattern_family, r->bindings[i].binder);
		if (used) return used < 0 ? -1 : 0;
	}
	struct ir_datatype_branch_description description = {0};
	int status = ir_datatype_describe_branch(adapter->induction->rules->compute,
		r->pattern_family, r->pattern_label, NULL, 1, &description);
	if (status != 1) goto done;
	const struct ir_term *formal_arguments = data->indices_empty;
	if (signature != data->indices_empty) {
		if (!ir_elaboration_match_index_parameters(data, r->pattern_family,
			&r->pattern_index_count, &r->pattern_indices, &bound)) { status = -1; goto done; }
		for (size_t i = r->pattern_index_count; formal_arguments && i; --i) {
			const struct ir_term *value = ir_reference(data->language->graph, r->pattern_indices[i - 1].binder);
			formal_arguments = value ? ir_datatype_arguments_push(data, value, formal_arguments) : NULL;
		}
	}
	r->pattern_domain = formal_arguments ? ir_datatype_type(data, r->pattern_family, formal_arguments) : NULL;
	if (!r->pattern_domain || description.count > SIZE_MAX / sizeof(*r->pattern_fields)) { status = -1; goto done; }
	r->pattern_count = description.count;
	r->pattern_binding = r->binding_count;
	r->pattern_fields = description.count ? ir_malloc(description.count * sizeof(*r->pattern_fields)) : NULL;
	if (description.count && !r->pattern_fields) { status = -1; goto done; }
	for (size_t i = 0; i < description.count; ++i) {
		const struct ir_term *field;
		if (!ir_datatype_arguments_view(data, arguments, &field, &arguments) ||
			field->kind != IR_REFERENCE || field->as.reference->kind != IR_BINDER) { status = 0; goto done; }
		status = binding(r, field->as.reference, description.fields[i].value);
		if (status != 1) goto done;
		r->pattern_fields[i] = (struct ir_pi_parameter){description.fields[i].domain, description.fields[i].binder};
	}
	if (arguments != data->arguments_empty) status = 0;
done:
	ir_datatype_branch_description_destroy(&description); return status;
}

static int prepare(struct ir_elaboration_match *adapter, struct context_refinement *r,
	const struct ir_sequent *value, const struct ir_term *motive, const struct ir_term *branches)
{
	struct ir_elaboration_datatype *owner = adapter->induction->datatype;
	struct ir_datatypes *data = owner->rules->data;
	struct ir_graph *graph = data->language->graph;
	const struct ir_term *indices;
	const struct ir_term *family, *bound, *signature;
	if (!ir_datatype_type_view(data, value->classifier, &family, &indices)) return 0;
	if (!ir_datatype_family_view(data, family, NULL, NULL, &signature, NULL)) return 0;
	if (signature != data->indices_empty && !ir_elaboration_match_index_parameters(data, family,
		&r->motive_index_count, &r->motive_indices, &bound)) return -1;
	r->index_terms = r->motive_index_count ? ir_calloc(r->motive_index_count, sizeof(*r->index_terms)) : NULL;
	if (r->motive_index_count && !r->index_terms) return -1;
	/* One constructor pattern may occur anywhere in the telescope. Other
	 * constructed actuals need no invented binder equation: the checked
	 * pattern's fields supply the scoped substitutions used by this candidate. */
	size_t pattern_index = SIZE_MAX, index = 0;
	const struct ir_term *scan = indices;
	while (scan != data->indices_empty) {
		const struct ir_term *actual;
		if (!ir_datatype_arguments_view(data, scan, &actual, &scan)) return 0;
		if (ir_datatype_value_view(data, actual, NULL, NULL, NULL)) pattern_index = index;
		++index;
	}
	while (indices != data->indices_empty) {
		const struct ir_term *actual;
		if (!ir_datatype_arguments_view(data, indices, &actual, &indices) || motive->kind != IR_LAMBDA) return 0;
		const struct ir_object *old = motive->as.lambda.binder;
		const struct ir_object *fresh = ir_object_create(graph, IR_BINDER, old->owner, old->payload);
		const struct ir_term *variable = fresh ? ir_reference(graph, fresh) : NULL;
		if (!variable || !formal(r, fresh)) return -1;
		index = r->index_count - 1;
		if (index >= r->motive_index_count) return 0;
		const struct ir_term *domain = ir_substitute(graph, r->motive_indices[index].domain, index, r->index_terms);
		if (!domain) return -1;
		r->index_terms[index] = (struct ir_binding){r->motive_indices[index].binder, variable};
		int status = 1;
		if (index == pattern_index) {
			r->pattern_index = index;
			status = prepare_pattern(adapter, r, actual, domain);
		} else if (actual->kind == IR_REFERENCE && actual->as.reference->kind == IR_BINDER) {
			r->index_bindings[index] = r->binding_count;
			status = binding(r, actual->as.reference, variable);
		} else if (pattern_index == SIZE_MAX) return 0;
		if (status != 1) return status;
		motive = ir_substitute(graph, motive->as.lambda.body, 1, &(struct ir_binding){old, variable});
		if (!motive) return -1;
	}
	if (motive->kind != IR_LAMBDA) return 0;
	if (!ir_reserve((void **)&r->formals, &r->formal_capacity, r->index_count + 1, sizeof(*r->formals))) return -1;
	const struct ir_object *old = motive->as.lambda.binder;
	const struct ir_object *fresh = ir_object_create(graph, IR_BINDER, old->owner, old->payload);
	const struct ir_term *variable = fresh ? ir_reference(graph, fresh) : NULL;
	if (!variable) return -1;
	r->formals[r->index_count] = fresh;
	r->motive_body = ir_substitute(graph, motive->as.lambda.body, 1, &(struct ir_binding){old, variable});
	if (!r->motive_body) return -1;
	if (value->subject->kind == IR_REFERENCE && value->subject->as.reference->kind == IR_BINDER) {
		int status = binding(r, value->subject->as.reference, variable);
		if (status != 1) return status;
		r->has_self = 1;
	}
	r->target_count = r->binding_count;
	if (!r->target_count) return 0;
	const struct ir_term *context = value->context;
	size_t capacity = 0;
	while (context != owner->source->inferred->verifier->empty_context) {
		struct ir_pi_parameter parameter;
		if (!ir_context_view(owner->source->inferred->verifier, context,
			&context, &parameter.domain, &parameter.binder)) return 0;
		if (!ir_reserve((void **)&r->context, &capacity, r->context_count + 1, sizeof(*r->context))) return -1;
		r->context[r->context_count++] = parameter;
	}
	for (size_t i = 0; i < r->context_count / 2; ++i) {
		struct ir_pi_parameter swap = r->context[i];
		r->context[i] = r->context[r->context_count - i - 1];
		r->context[r->context_count - i - 1] = swap;
	}
	if (!r->context_count) return 0;
	r->affected = ir_calloc(r->context_count, sizeof(*r->affected));
	r->selected = ir_calloc(r->context_count, sizeof(*r->selected));
	if (!r->affected || !r->selected) return -1;
	for (size_t i = 0; i < r->context_count; ++i) {
		if (target(r, r->context[i].binder)) continue;
		for (size_t j = 0; j < r->target_count && !r->affected[i]; ++j) {
			int used = ir_free_occurs(r->context[i].domain, r->bindings[j].binder);
			if (used < 0) return -1;
			r->affected[i] = used != 0;
		}
		for (size_t j = 0; j < i && !r->affected[i]; ++j) if (r->affected[j]) {
			int used = ir_free_occurs(r->context[i].domain, r->context[j].binder);
			if (used < 0) return -1;
			r->affected[i] = used != 0;
		}
		if (r->affected[i]) {
			int body_used = ir_free_occurs(branches, r->context[i].binder);
			int type_used = ir_free_occurs(r->motive_body, r->context[i].binder);
			if (body_used < 0 || type_used < 0) return -1;
			r->selected[i] = body_used || type_used;
		}
	}
	/* A selected dependent argument retains the arguments used by its domain. */
	for (size_t i = r->context_count; i; --i) if (r->selected[i - 1]) {
		for (size_t j = 0; j + 1 < i; ++j) if (r->affected[j]) {
			int used = ir_free_occurs(r->context[i - 1].domain, r->context[j].binder);
			if (used < 0) return -1;
			if (used) r->selected[j] = 1;
		}
	}
	for (size_t i = 0; i < r->context_count; ++i) if (r->selected[i]) ++r->parameter_count;
	if (r->parameter_count > SIZE_MAX / sizeof(*r->parameters)) return -1;
	r->parameters = r->parameter_count ? ir_malloc(r->parameter_count * sizeof(*r->parameters)) : NULL;
	if (r->parameter_count && !r->parameters) return -1;
	size_t count = 0;
	for (size_t i = 0; i < r->context_count; ++i) if (r->selected[i]) {
		const struct ir_object *old = r->context[i].binder;
		const struct ir_object *fresh = ir_object_create(graph, IR_BINDER, old->owner, old->payload);
		const struct ir_term *variable = fresh ? ir_reference(graph, fresh) : NULL;
		if (!variable || binding(r, old, variable) != 1) return -1;
		r->parameters[count++] = (struct ir_pi_parameter){r->context[i].domain, fresh};
	}
	for (size_t i = 0; i < count; ++i) {
		r->parameters[i].domain = ir_substitute(graph, r->parameters[i].domain, r->binding_count, r->bindings);
		if (!r->parameters[i].domain) return -1;
	}
	return 1;
}

/* Refinement adds ambient parameters to every recursive motive instance.
 * Restore the authored IH interface through the shared positive position;
 * ordinary native checking still validates each supplied ambient value. */
static const struct ir_term *refined_hypotheses(struct ir_elaboration_datatype *owner,
	const struct context_refinement *r, const struct ir_datatype_branch_description *description,
	const struct ir_term *body)
{
	if (!r->parameter_count && !r->pattern_family) return body;
	struct ir_graph *graph = owner->pi->pi->language->graph;
	struct ir_cbpv *cbpv = owner->cbpv->cbpv;
	struct ir_binding *bindings = description->count ? ir_malloc(description->count * sizeof(*bindings)) : NULL;
	if (description->count && !bindings) return NULL;
	size_t count = 0;
	for (size_t i = 0; body && i < description->count; ++i) {
		const struct ir_datatype_branch_field *field = &description->fields[i];
		if (!field->position.value) continue;
		const struct ir_term *value = ir_reference(graph, field->ih_binder);
		value = value ? ir_cbpv_apply(cbpv, IR_CBPV_FORCE, 1, &value) : NULL;
		for (size_t j = 0; value && j < field->position.count; ++j) {
			const struct ir_term *argument = ir_reference(graph, field->position.binders[j].binder);
			value = argument ? ir_application(graph, value, argument) : NULL;
		}
		if (r->pattern_family) {
			value = value ? ir_cbpv_apply(cbpv, IR_CBPV_EXTRACT, 1, &value) : NULL;
			value = value ? ir_cbpv_apply(cbpv, IR_CBPV_FORCE, 1, &value) : NULL;
		}
		for (size_t j = 0; value && j < r->parameter_count; ++j) {
			const struct ir_term *argument = ir_reference(graph, r->parameters[j].binder);
			value = argument ? ir_application(graph, value, argument) : NULL;
		}
		value = value ? ir_datatype_position_abstract(owner->pi->pi, &field->position, value, 1) : NULL;
		value = value ? ir_cbpv_apply(cbpv, IR_CBPV_THUNK, 1, &value) : NULL;
		if (!value) { body = NULL; break; }
		bindings[count++] = (struct ir_binding){field->ih_binder, value};
	}
	body = body ? ir_substitute(graph, body, count, bindings) : NULL;
	free(bindings); return body;
}

static const struct ir_term *refined_branch(struct ir_elaboration_match *adapter,
	const struct context_refinement *r, const struct ir_term *family, const struct ir_term *label, const struct ir_term *raw)
{
	struct ir_elaboration_datatype *owner = adapter->induction->datatype;
	struct ir_datatypes *data = owner->rules->data;
	struct ir_graph *graph = data->language->graph;
	struct ir_datatype_branch_description description = {0};
	struct ir_binding *bindings = NULL;
	struct ir_pi_parameter *parameters = NULL;
	const struct ir_term *result = NULL;
	if (ir_datatype_describe_branch(adapter->induction->rules->compute, family, label, NULL, 1, &description) != 1) goto done;
	for (size_t i = 0; i < description.count; ++i) {
		description.fields[i].ih_binder = ir_object_create(graph, IR_BINDER, NULL, NULL);
		if (!description.fields[i].ih_binder) goto done;
	}
	bindings = ir_malloc(r->binding_count * sizeof(*bindings));
	parameters = r->parameter_count ? ir_malloc(r->parameter_count * sizeof(*parameters)) : NULL;
	if (!bindings || (r->parameter_count && !parameters)) goto done;
	memcpy(bindings, r->bindings, r->binding_count * sizeof(*bindings));
	const struct ir_term *indices = description.result_indices;
	for (size_t i = 0; i < r->index_count; ++i) {
		const struct ir_term *index;
		if (!ir_datatype_arguments_view(data, indices, &index, &indices)) goto done;
		if (r->pattern_family && i == r->pattern_index) {
			const struct ir_term *pattern_family, *pattern_label, *fields;
			if (!ir_datatype_value_view(data, index, &pattern_family, &pattern_label, &fields) ||
				ir_alpha_equal(pattern_family, r->pattern_family) != 1) goto done;
			const char *wanted = ir_label_view(r->pattern_label, IR_LABEL_CONSTRUCTOR);
			const char *found = ir_label_view(pattern_label, IR_LABEL_CONSTRUCTOR);
			if (!wanted || !found || strcmp(wanted, found)) goto done;
			for (size_t j = 0; j < r->pattern_count; ++j)
				if (!ir_datatype_arguments_view(data, fields, &bindings[r->pattern_binding + j].value, &fields)) goto done;
			if (fields != data->arguments_empty) goto done;
		} else if (r->index_bindings[i] != SIZE_MAX) bindings[r->index_bindings[i]].value = index;
	}
	if (indices != data->indices_empty) goto done;
	const struct ir_term *arguments = data->arguments_empty;
	for (size_t i = description.count; arguments && i; --i)
		arguments = ir_datatype_arguments_push(data, description.fields[i - 1].value, arguments);
	if (r->has_self) {
		bindings[r->target_count - 1].value = arguments ? ir_datatype_value(data, family, label, arguments) : NULL;
		if (!bindings[r->target_count - 1].value) goto done;
	}
	if (ir_datatype_branch_bind(graph, &description, raw, 1, &result) != 1) goto done;
	result = refined_hypotheses(owner, r, &description, result);
	result = result ? ir_substitute(graph, result, r->binding_count, bindings) : NULL;
	size_t count = 0;
	for (size_t i = 0; result && i < r->context_count; ++i) if (r->selected[i]) {
		const struct ir_term *domain = ir_substitute(graph, r->context[i].domain, r->binding_count, bindings);
		if (!domain) { result = NULL; break; }
		parameters[count] = (struct ir_pi_parameter){domain, r->parameters[count].binder}; ++count;
	}
	result = result ? ir_pi_parameters(owner->pi->pi, 1, count, parameters, result) : NULL;
	if (r->pattern_family) result = result ? ir_cbpv_apply(owner->cbpv->cbpv, IR_CBPV_THUNK, 1, &result) : NULL;
	for (size_t i = description.count; result && i; --i) {
		result = ir_lambda(graph, description.fields[i - 1].ih_binder, result);
		result = result ? ir_lambda(graph, description.fields[i - 1].binder, result) : NULL;
	}
done:
	free(bindings); free(parameters); ir_datatype_branch_description_destroy(&description); return result;
}

/* Check the actual fiber before selecting its value/computation adaptation.
 * An empty ambient telescope may end in a value type; Pi formation normally
 * performs this adaptation for nonempty telescopes. */
static const struct ir_term *actual_type(struct ir_elaboration_match *adapter,
	const struct context_refinement *r, const struct ir_sequent *value, const struct ir_term *motive)
{
	struct ir_elaboration_datatype *owner = adapter->induction->datatype;
	struct ir_graph *graph = owner->rules->data->language->graph;
	const struct ir_term *indices;
	if (!ir_datatype_type_view(owner->rules->data, value->classifier, NULL, &indices)) return NULL;
	const struct ir_binding *bindings = r->bindings + r->target_count;
	const struct ir_term *body = ir_datatype_motive_instance(owner->rules->data, motive, indices, value->subject);
	body = body ? ir_substitute(graph, body, r->parameter_count, bindings) : NULL;
	struct ir_pi_parameter *parameters = ir_malloc(r->parameter_count * sizeof(*parameters));
	if (!parameters) return NULL;
	size_t count = 0;
	for (size_t i = 0; body && i < r->context_count; ++i) if (r->selected[i]) {
		const struct ir_term *domain = ir_substitute(graph, r->context[i].domain, r->parameter_count, bindings);
		if (!domain) { body = NULL; break; }
		parameters[count] = (struct ir_pi_parameter){domain, r->parameters[count].binder}; ++count;
	}
	body = body ? ir_pi_parameters(owner->pi->pi, 0, count, parameters, body) : NULL;
	free(parameters);
	return body;
}

/* Fill only constructor-disjoint missing rows. The ordinary type-code motive
 * gives these rows an inhabited identity type. Native checking must still
 * establish the complete candidate; no index equality is assumed here. */
static const struct ir_term *pattern_defaults(struct ir_elaboration_match *adapter,
	const struct context_refinement *r, const struct ir_term *family,
	const struct ir_term *provided, const struct ir_term *dummy)
{
	struct ir_datatypes *data = adapter->induction->datatype->rules->data;
	struct ir_graph *graph = data->language->graph;
	const struct ir_term *rows;
	if (!ir_datatype_family_view(data, family, NULL, NULL, NULL, &rows)) return NULL;
	rows = ir_datatype_schema_rows(data, rows);
	const struct ir_term *result = ir_datatype_branches_reverse(data, provided);
	while (result && rows != data->schemas_empty) {
		const struct ir_term *row, *label;
		if (!ir_datatype_schemas_view(data, rows, &row, &rows) ||
			!ir_datatype_schema_view(data, row, &label, NULL, NULL)) return NULL;
		int present = ir_datatype_branch_lookup(data, provided, label, NULL);
		if (present < 0) return NULL;
		if (present) continue;
		struct ir_datatype_branch_description description = {0};
		const struct ir_term *body = NULL, *index, *indices;
		if (ir_datatype_describe_branch(adapter->induction->rules->compute,
			family, label, NULL, 1, &description) == 1) {
			indices = description.result_indices;
			size_t i = 0;
			for (; i <= r->pattern_index; ++i)
				if (!ir_datatype_arguments_view(data, indices, &index, &indices)) break;
			const struct ir_term *pattern_family, *pattern_label;
			if (i > r->pattern_index && ir_datatype_value_view(data, index, &pattern_family, &pattern_label, NULL) &&
				ir_alpha_equal(pattern_family, r->pattern_family) == 1) {
				const char *wanted = ir_label_view(r->pattern_label, IR_LABEL_CONSTRUCTOR);
				const char *found = ir_label_view(pattern_label, IR_LABEL_CONSTRUCTOR);
				if (wanted && found && strcmp(wanted, found)) body = dummy;
			}
			for (size_t j = description.count; body && j; --j) {
				const struct ir_object *ih = ir_object_create(graph, IR_BINDER, NULL, NULL);
				body = ih ? ir_lambda(graph, ih, body) : NULL;
				body = body ? ir_lambda(graph, description.fields[j - 1].binder, body) : NULL;
			}
		}
		ir_datatype_branch_description_destroy(&description);
		row = body ? ir_datatype_branch(data, label, body) : NULL;
		result = row ? ir_datatype_branches_push(data, row, result) : NULL;
	}
	return result ? ir_datatype_branches_reverse(data, result) : NULL;
}

int ir_elaboration_match_refine_reduce(struct ir_elaboration_match *adapter, struct ir_graph *graph,
	const struct ir_term *term, struct ir_reduction *out)
{
	struct ir_elaboration_datatype *owner = adapter->induction->datatype;
	struct ir_elaboration *source = owner->source;
	struct ir_datatypes *data = owner->rules->data;
	const struct ir_term *head, *a[7];
	int encoded = ir_spine(term, 7, &head, a) && head == adapter->refine_code;
	if (!encoded && (!ir_spine(term, 6, &head, a) || head != adapter->refine)) return 0;
	struct ir_sequent value, context, formed = {0};
	if (!ir_inferred_view(source->inferred, a[0], NULL, &context)) { out->argument = 0; return 2; }
	if (!ir_inferred_view(source->inferred, a[5], NULL, &value)) { out->argument = 5; return 2; }
	if (encoded && !ir_inferred_view(source->inferred, a[6], NULL, &formed)) { out->argument = 6; return 2; }
	const struct ir_term *family;
	if (context.kind != IR_CONTEXT || value.kind != IR_VALUE ||
		ir_alpha_equal(context.subject, value.context) != 1 ||
		!ir_datatype_type_view(data, value.classifier, &family, NULL) || ir_alpha_equal(family, a[2]) != 1) return -1;
	struct context_refinement r = {0};
	int status = prepare(adapter, &r, &value, a[3], a[4]);
	if (status != 1) { destroy(&r); return status < 0 ? -2 : -1; }
	if (r.pattern_family && !encoded) {
		const struct ir_term *type = actual_type(adapter, &r, &value, a[3]);
		type = type ? ir_elaboration_normalized_context(source, a[0], a[1], type) : NULL;
		type = type ? ir_elaboration_apply(source, source->as_type, 1, &type) : NULL;
		out->term = type ? ir_elaboration_apply(source, adapter->refine_code, 7,
			(const struct ir_term *[]){a[0], a[1], a[2], a[3], a[4], a[5], type}) : NULL;
		destroy(&r); return out->term ? 1 : -2;
	}
	if (encoded && (!r.pattern_family || (formed.kind != IR_VALUE_TYPE && formed.kind != IR_COMPUTATION_TYPE) ||
		ir_alpha_equal(formed.context, context.subject) != 1 || !ir_universe_level(formed.classifier, NULL))) {
		destroy(&r); return -1;
	}
	const struct ir_term *motive = ir_substitute(graph, r.motive_body, r.binding_count, r.bindings);
	motive = motive ? ir_pi_parameters(owner->pi->pi, 0, r.parameter_count, r.parameters, motive) : NULL;
	const struct ir_term *dummy = NULL;
	if (encoded) {
		/* Use the checked judgement kind, not the raw body's shape, to add
		 * the ordinary F boundary when no Pi parameter has supplied one. */
		if (!r.parameter_count && formed.kind == IR_VALUE_TYPE)
			motive = motive ? ir_cbpv_apply(owner->cbpv->cbpv, IR_CBPV_F, 3,
				(const struct ir_term *[]){owner->cbpv->cbpv->total, owner->cbpv->cbpv->empty_effects, motive}) : NULL;
		const struct ir_term *actual = formed.subject;
		if (formed.kind == IR_VALUE_TYPE)
			actual = ir_cbpv_apply(owner->cbpv->cbpv, IR_CBPV_F, 3,
				(const struct ir_term *[]){owner->cbpv->cbpv->total, owner->cbpv->cbpv->empty_effects, actual});
		actual = actual ? ir_cbpv_apply(owner->cbpv->cbpv, IR_CBPV_U, 1, &actual) : NULL;
		const struct ir_term *dummy_type;
		dummy = actual ? ir_elaboration_match_index_default(adapter, actual, 0, NULL, &dummy_type) : NULL;
		const struct ir_term *payload = motive ? ir_cbpv_apply(owner->cbpv->cbpv, IR_CBPV_U, 1, &motive) : NULL;
		int dependent = 0;
		if (r.has_self && !r.pattern_index_count) {
			dependent = ir_free_occurs(r.motive_body, r.formals[r.index_count]);
			if (dependent < 0) { destroy(&r); return -2; }
		}
		const struct ir_term *function = NULL;
		if (payload && dummy) {
			if (dependent) {
				const struct ir_match_index_context context = {family, r.motive_indices, r.formals,
					r.index_count, r.pattern_index};
				function = ir_elaboration_match_index_context_function(adapter,
					r.pattern_family, r.pattern_domain, formed.classifier, r.pattern_label, payload,
					r.pattern_count, r.pattern_fields, dummy_type, &context);
			} else function = ir_elaboration_match_index_function(adapter,
				r.pattern_family, r.pattern_domain, formed.classifier, r.pattern_label, payload,
				r.pattern_count, r.pattern_fields, dummy_type, r.pattern_index_count, r.pattern_indices);
		}
		const struct ir_term *arguments = r.pattern_arguments;
		while (function && arguments != data->indices_empty) {
			const struct ir_term *argument;
			if (!ir_datatype_arguments_view(data, arguments, &argument, &arguments)) { function = NULL; break; }
			function = ir_application(graph, function, argument);
		}
		const struct ir_term *at = ir_reference(graph, r.formals[r.pattern_index]);
		const struct ir_term *code = function && at ? ir_application(graph, function, at) : NULL;
		if (dependent) {
			code = code ? ir_cbpv_apply(owner->cbpv->cbpv, IR_CBPV_EXTRACT, 1, &code) : NULL;
			code = code ? ir_cbpv_apply(owner->cbpv->cbpv, IR_CBPV_FORCE, 1, &code) : NULL;
			for (size_t i = r.pattern_index + 1; code && i <= r.index_count; ++i) {
				const struct ir_term *argument = ir_reference(graph, r.formals[i]);
				code = argument ? ir_application(graph, code, argument) : NULL;
			}
		}
		code = code ? ir_cbpv_apply(owner->cbpv->cbpv, IR_CBPV_EXTRACT, 1, &code) : NULL;
		motive = code ? ir_cbpv_apply(owner->cbpv->cbpv, IR_CBPV_F, 3,
			(const struct ir_term *[]){owner->cbpv->cbpv->total, owner->cbpv->cbpv->empty_effects, code}) : NULL;
	}
	for (size_t i = r.index_count + 1; motive && i; --i) motive = ir_lambda(graph, r.formals[i - 1], motive);
	const struct ir_term *rows = a[4], *branches = data->branches_empty;
	while (motive && rows != data->branches_empty) {
		const struct ir_term *entry[2], *label, *raw;
		if (!ir_spine(rows, 2, &head, entry) || head != data->branches_push ||
			!ir_datatype_branch_view(data, entry[0], &label, &raw)) { motive = NULL; break; }
		raw = refined_branch(adapter, &r, family, label, raw);
		const struct ir_term *row = raw ? ir_datatype_branch(data, label, raw) : NULL;
		branches = row ? ir_datatype_branches_push(data, row, branches) : NULL;
		if (!branches) { motive = NULL; break; }
		rows = entry[1];
	}
	branches = motive ? ir_datatype_branches_reverse(data, branches) : NULL;
	if (encoded && branches) branches = pattern_defaults(adapter, &r, family, branches, dummy);
	const struct ir_term *environment = encoded ? ir_elaboration_binding(source, a[1], formed.subject, a[6]) : a[1];
	const struct ir_term *result = branches && environment ? ir_elaboration_match_lower_direct(adapter,
		a[0], environment, family, motive, branches, value.subject) : NULL;
	if (encoded) {
		result = result ? ir_elaboration_native(source, owner->cbpv->extract, 1, &result) : NULL;
		result = result ? ir_elaboration_native(source, owner->cbpv->force, 1, &result) : NULL;
	}
	for (size_t i = 0; result && i < r.parameter_count; ++i) {
		const struct ir_term *variable = ir_reference(graph, r.bindings[r.target_count + i].binder);
		const struct ir_term *argument = variable ? ir_elaboration_context(source, a[0], a[1], variable) : NULL;
		argument = argument ? ir_elaboration_apply(source, source->as_value, 1, &argument) : NULL;
		result = argument ? ir_elaboration_apply_computation(source, result, argument) : NULL;
	}
	if (encoded) result = result ? ir_elaboration_native(source, source->inferred->verifier->proof_require, 2,
		(const struct ir_term *[]){a[6], result}) : NULL;
	out->term = result; destroy(&r);
	return result ? 1 : -1;
}
