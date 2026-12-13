#include "elaboration_graph_recursion.h"
#include "elaboration_graph_scope.h"
#include "memory.h"
#include "store.h"

#include <stdlib.h>

const struct ir_term *ir_elaboration_graph_recursive_value(struct ir_elaboration_graph *owner,
	const struct ir_graph_recursive_input *input)
{
	struct ir_datatypes *data = owner->datatype->rules->data;
	struct ir_pi *pi = owner->datatype->pi->pi;
	struct ir_cbpv *cbpv = owner->datatype->cbpv->cbpv;
	struct ir_graph *graph = pi->language->graph;
	const struct ir_datatype_branch_field *field = input->field;
	const struct ir_term *cursor = input->registry, *record, *head, *fields[3], *identity = NULL;
	while (cursor != data->arguments_empty) {
		if (!ir_datatype_arguments_view(data, cursor, &record, &cursor)) return NULL;
		if (ir_spine(record, 3, &head, fields) && head == owner->recursive_callee) { identity = fields[0]; break; }
	}
	if (!identity || !field->position.value || !field->ih_binder) return NULL;
	const struct ir_term *type = ir_datatype_motive_instance(data, input->motive,
		field->position.indices, field->position.value);
	const struct ir_term *arguments = ir_substitute(graph, input->arguments, input->binding_count, input->bindings);
	const struct ir_term *ih = ir_reference(graph, field->ih_binder);
	const struct ir_term *proof = ih ? ir_cbpv_apply(cbpv, IR_CBPV_FORCE, 1, &ih) : NULL;
	proof = proof ? ir_elaboration_graph_apply_parameters(graph, proof, field->position.count, field->position.binders) : NULL;
	proof = proof ? ir_elaboration_graph_apply_parameters(graph, proof, input->remaining_count, input->remaining) : NULL;
	proof = proof ? ir_elaboration_graph_apply_parameters(graph, proof, input->witness_count, input->witnesses) : NULL;
	proof = proof ? ir_cbpv_apply(cbpv, IR_CBPV_EXTRACT, 1, &proof) : NULL;
	struct ir_pi_parameter *tail_parameters = NULL;
	size_t count = 0, capacity = 0;
	const struct ir_term *pending = input->pending, *result = NULL;
	while (pending != data->arguments_empty) {
		const struct ir_term *value, *domain, *tail;
		const struct ir_object *formal;
		if (!type || !ir_pi_view(pi, type, &domain, &formal, &tail) ||
			!ir_datatype_arguments_view(data, pending, &value, &pending) || value->kind != IR_REFERENCE ||
			value->as.reference->kind != IR_BINDER) goto done;
		/* A root Pi tail must expose its actual parameter. A computed
		 * application needs its own typed recursor interface, not guessing. */
		int present = 0;
		for (size_t i = 0; i < input->remaining_count; ++i)
			if (input->remaining[i].binder == value->as.reference) present = 1;
		for (size_t i = 0; i < count; ++i) if (tail_parameters[i].binder == value->as.reference) present = 0;
		if (!present || !ir_reserve((void **)&tail_parameters, &capacity, count + 1, sizeof(*tail_parameters))) goto done;
		tail_parameters[count++] = (struct ir_pi_parameter){domain, value->as.reference};
		type = ir_substitute(graph, tail, 1, &(struct ir_binding){formal, value});
	}
	if (!type || !ir_cbpv_total_f(cbpv, type, NULL) || !arguments || !proof) goto done;
	result = ir_elaboration_apply(owner->datatype->source, owner->recursive_call, 2,
		(const struct ir_term *[]){identity, proof});
	result = result ? ir_datatype_apply_arguments(data, result, arguments) : NULL;
	result = result ? ir_pi_parameters(pi, 1, count, tail_parameters, result) : NULL;
	result = result ? ir_datatype_position_abstract(pi, &field->position, result, 1) : NULL;
	result = result ? ir_cbpv_apply(cbpv, IR_CBPV_THUNK, 1, &result) : NULL;
done:
	free(tail_parameters); return result;
}

/* Instantiate child code before binding the witness-only IHs. Substituting
 * a child closure under those binders would correctly avoid their capture,
 * leaving the intended IH unbound. The common normalizer performs beta. */
int ir_elaboration_graph_recursion_reduce(struct ir_elaboration_graph *owner, struct ir_graph *graph,
	const struct ir_term *term, struct ir_reduction *out)
{
	struct ir_elaboration *source = owner->datatype->source;
	struct ir_datatypes *data = owner->datatype->rules->data;
	const struct ir_term *head, *a[4], *node[3];
	if (ir_spine(term, 3, &head, a) && head == owner->recursive_bind) {
		if (!ir_spine(a[2], 3, &head, node) || head != owner->node) { out->argument = 2; return 2; }
		const struct ir_term *code = ir_datatype_apply_arguments(data, node[1], a[1]);
		code = code ? ir_conversion_request(source->conversion, code) : NULL;
		out->term = code ? ir_elaboration_apply(source, owner->recursive_bound, 4,
			(const struct ir_term *[]){a[0], node[0], node[2], code}) : NULL;
		return out->term ? 1 : -2;
	}
	if (ir_spine(term, 4, &head, a) && head == owner->recursive_bound) {
		const struct ir_term *code;
		if (!ir_conversion_normal(source->conversion, a[3], &code)) { out->argument = 3; return 2; }
		struct graph_scope scope = {0};
		if (ir_elaboration_graph_scope_view(owner, a[0], &scope) != 1) { free(scope.parameters); return -1; }
		code = ir_pi_parameters(owner->datatype->pi->pi, 1, scope.count, scope.parameters, code);
		free(scope.parameters);
		out->term = code ? ir_elaboration_apply(source, owner->node, 3,
			(const struct ir_term *[]){a[1], code, a[2]}) : NULL;
		return out->term ? 1 : -2;
	}
	(void)graph; return 0;
}

const struct ir_term *ir_elaboration_graph_branch_code(struct ir_elaboration_graph *owner,
	const struct ir_datatype_branch_description *description, const struct ir_term *body, unsigned char *used)
{
	struct ir_pi *pi = owner->datatype->pi->pi;
	struct ir_graph *graph = pi->language->graph;
	struct ir_pi_parameter *slots = NULL;
	struct ir_binding *mapping = NULL, *hypotheses = NULL;
	const struct ir_term **roots = NULL;
	size_t *indices = NULL;
	unsigned char *selected = NULL;
	size_t amount = description->count * 2, count = 0, ih_count = 0, root_count = 1;
	const struct ir_term *result = NULL;
	if (description->count > SIZE_MAX / 2 || amount > SIZE_MAX / sizeof(*slots)) return NULL;
	slots = amount ? ir_malloc(amount * sizeof(*slots)) : NULL;
	mapping = amount ? ir_malloc(amount * sizeof(*mapping)) : NULL;
	hypotheses = amount ? ir_malloc(amount * sizeof(*hypotheses)) : NULL;
	roots = ir_malloc((description->count + 1) * sizeof(*roots));
	indices = description->count ? ir_malloc(description->count * sizeof(*indices)) : NULL;
	selected = description->count ? ir_calloc(description->count, 1) : NULL;
	if ((amount && (!slots || !mapping || !hypotheses)) || !roots ||
		(description->count && (!indices || !selected))) goto done;
	for (size_t i = 0; i < description->count; ++i) {
		indices[i] = SIZE_MAX;
		for (size_t role = 0; role < (description->fields[i].ih_domain ? 2u : 1u); ++role) {
			const struct ir_term *domain, *tail;
			const struct ir_object *original;
			if (!ir_typed_lambda_view(pi, body, &domain, &original, &tail)) goto done;
			domain = ir_substitute(graph, domain, count, mapping);
			const struct ir_term *value;
			if (!role) value = description->fields[i].value;
			else {
				const struct ir_object *fresh = ir_object_create(graph, IR_BINDER, original->owner, original->payload);
				value = fresh ? ir_reference(graph, fresh) : NULL;
			}
			if (!domain || !value) goto done;
			slots[count] = (struct ir_pi_parameter){domain, value->as.reference};
			mapping[count++] = (struct ir_binding){original, value};
			if (!role) roots[root_count++] = domain;
			else {
				indices[i] = count - 1;
				hypotheses[ih_count++] = (struct ir_binding){value->as.reference, domain};
			}
			body = tail;
		}
	}
	body = ir_substitute(graph, body, count, mapping);
	if (!body) goto done;
	roots[0] = body;
	if (ir_free_closure(root_count, roots, ih_count, hypotheses, selected) != 1) goto done;
	size_t index = 0;
	for (size_t i = 0; i < description->count; ++i) {
		used[i] = indices[i] != SIZE_MAX ? selected[index++] : 0;
	}
	for (size_t i = count; body && i; --i) {
		int retain = 1;
		for (size_t j = 0; j < description->count; ++j) if (indices[j] == i - 1) retain = used[j];
		if (retain) body = ir_typed_lambda(pi, slots[i - 1].domain, slots[i - 1].binder, body);
	}
	result = body;
done:
	free(slots); free(mapping); free(hypotheses); free(roots); free(indices); free(selected); return result;
}

int ir_elaboration_graph_hypotheses(struct ir_elaboration_graph *owner, const struct ir_term *registry, struct graph_scope *scope)
{
	struct ir_datatypes *data = owner->datatype->rules->data;
	const struct ir_term *record, *head, *a[2];
	while (registry != data->arguments_empty) {
		if (!ir_datatype_arguments_view(data, registry, &record, &registry)) return 0;
		if (!ir_spine(record, 2, &head, a) || head != owner->hypothesis) continue;
		if (a[0]->kind != IR_REFERENCE || a[0]->as.reference->kind != IR_BINDER ||
			!ir_reserve((void **)&scope->parameters, &scope->capacity, scope->count + 1, sizeof(*scope->parameters))) return 0;
		scope->parameters[scope->count++] = (struct ir_pi_parameter){a[1], a[0]->as.reference};
	}
	for (size_t i = 0; i < scope->count / 2; ++i) {
		struct ir_pi_parameter swap = scope->parameters[i];
		scope->parameters[i] = scope->parameters[scope->count - i - 1];
		scope->parameters[scope->count - i - 1] = swap;
	}
	return 1;
}

const struct ir_term *ir_elaboration_graph_refine_hypotheses(struct ir_elaboration_graph *owner, const struct ir_term *registry,
	size_t count, const struct ir_binding *bindings)
{
	struct ir_datatypes *data = owner->datatype->rules->data;
	struct ir_graph *graph = data->language->graph;
	const struct ir_term *reverse = data->arguments_empty, *record, *head, *a[2];
	while (registry != data->arguments_empty) {
		if (!ir_datatype_arguments_view(data, registry, &record, &registry)) return NULL;
		if (ir_spine(record, 2, &head, a) && head == owner->hypothesis) {
			a[1] = ir_substitute(graph, a[1], count, bindings);
			record = a[1] ? ir_elaboration_apply(owner->datatype->source, owner->hypothesis, 2, a) : NULL;
		}
		reverse = record ? ir_datatype_arguments_push(data, record, reverse) : NULL;
		if (!reverse) return NULL;
	}
	return ir_datatype_arguments_reverse(data, reverse, data->arguments_empty);
}
