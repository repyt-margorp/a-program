#include "elaboration_graph_scope.h"
#include "store.h"

int ir_elaboration_graph_function_view(struct ir_elaboration_graph *owner, const struct ir_term *descriptor,
	struct ir_sequent *function, const struct ir_term **type)
{
	struct ir_elaboration_datatype *data = owner->datatype;
	return ir_inferred_view(data->source->inferred, descriptor, NULL, function) && function->kind == IR_VALUE &&
		ir_cbpv_view(data->cbpv->cbpv, IR_CBPV_U, function->classifier, type);
}

int ir_elaboration_graph_scope_view(struct ir_elaboration_graph *owner, const struct ir_term *type, struct graph_scope *scope)
{
	const struct ir_term *domain, *tail, *returns[3];
	const struct ir_object *binder;
	while (ir_pi_view(owner->datatype->pi->pi, type, &domain, &binder, &tail)) {
		if (!ir_reserve((void **)&scope->parameters, &scope->capacity, scope->count + 1, sizeof(*scope->parameters))) return -1;
		scope->parameters[scope->count++] = (struct ir_pi_parameter){domain, binder}; type = tail;
	}
	if (!ir_cbpv_total_f(owner->datatype->cbpv->cbpv, type, returns)) return 0;
	scope->result = type; scope->output = returns[2]; return 1;
}

const struct ir_term *ir_elaboration_graph_apply_parameters(struct ir_graph *graph, const struct ir_term *term,
	size_t count, const struct ir_pi_parameter *parameters)
{
	for (size_t i = 0; term && i < count; ++i) {
		const struct ir_term *argument = ir_reference(graph, parameters[i].binder);
		term = argument ? ir_application(graph, term, argument) : NULL;
	}
	return term;
}


/* Follow actual typed application premises, never beta-normal code shape.
 * A returned callable's EXTRACT has an F premise, so it is a hard boundary. */
static int callable_pi(struct ir_elaboration_graph *owner, const struct ir_term *descriptor)
{
	struct ir_sequent sequent;
	const struct ir_term *type;
	if (!ir_inferred_view(owner->datatype->source->inferred, descriptor, NULL, &sequent)) return 0;
	type = sequent.classifier;
	if (sequent.kind == IR_VALUE) {
		if (!ir_cbpv_view(owner->datatype->cbpv->cbpv, IR_CBPV_U, type, &type)) return 0;
	} else if (sequent.kind != IR_COMPUTATION) return 0;
	return ir_pi_view(owner->datatype->pi->pi, type, NULL, NULL, NULL);
}

int ir_elaboration_graph_partial_view(struct ir_elaboration_graph *owner, const struct ir_term *descriptor,
	const struct ir_term **function, const struct ir_term **arguments)
{
	struct ir_elaboration *source = owner->datatype->source;
	struct ir_datatypes *data = owner->datatype->rules->data;
	struct ir_cbpv_verifier *cbpv = owner->datatype->cbpv;
	struct ir_pi_verifier *pi = owner->datatype->pi;
	const struct ir_term *cursor = descriptor, *selected = NULL, *prefix = data->arguments_empty;
	while (callable_pi(owner, cursor)) {
		const struct ir_term *original, *operation, *head, *a[2];
		if (ir_inferred_binding_view(source->inferred, cursor, NULL, &original)) {
			selected = cursor; cursor = original; continue;
		}
		int status = ir_inferred_derivation_view(source->inferred, cursor, &operation);
		if (status < 0) return -1;
		if (!status) break;
		if (ir_spine(operation, 1, &head, a) && head == source->conversion->proof_normalize) operation = a[0];
		if (ir_spine(operation, 2, &head, a) && head == pi->application) {
			struct ir_sequent argument;
			if (!ir_inferred_view(source->inferred, a[1], NULL, &argument) || !ir_value_judgement(&argument) || !callable_pi(owner, a[0])) return 0;
			prefix = ir_datatype_arguments_push(data, a[1], prefix);
			if (!prefix) return -1;
			cursor = a[0]; selected = NULL; continue;
		}
		if ((ir_spine(operation, 2, &head, a) &&
			(head == source->inferred->verifier->proof_weaken || head == source->conversion->proof_convert)) ||
			(ir_spine(operation, 1, &head, a) &&
			(head == cbpv->thunk || head == cbpv->force || head == source->conversion->proof_normalize))) {
			if (!callable_pi(owner, a[0])) break;
			cursor = a[0]; continue;
		}
		if (ir_spine(operation, 2, &head, a) && head == source->inferred->verifier->proof_require && callable_pi(owner, a[1])) {
			cursor = a[1]; continue;
		}
		break;
	}
	if (prefix == data->arguments_empty) return 0;
	*function = selected ? selected : cursor; *arguments = prefix; return 1;
}

int ir_elaboration_graph_callee_view(struct ir_elaboration_graph *owner, const struct ir_term *term,
	const struct ir_term **fields)
{
	const struct ir_term *head;
	if (ir_spine(term, 5, &head, fields) && head == owner->callee) return 1;
	if (!ir_spine(term, 4, &head, fields) || head != owner->callee) return 0;
	fields[4] = owner->datatype->rules->data->arguments_empty; return 1;
}


static size_t registry_code_view(struct ir_elaboration_graph *owner, const struct ir_term *term, const struct ir_term **fields)
{
	const struct ir_term *head;
	if (ir_spine(term, 3, &head, fields) && head == owner->code) return 3;
	return ir_spine(term, 2, &head, fields) && head == owner->code ? 2 : 0;
}

const struct ir_term *ir_elaboration_graph_registry_projection(struct ir_elaboration_graph *owner,
	const struct ir_term *registry, size_t projection)
{
	struct ir_datatypes *data = owner->datatype->rules->data;
	const struct ir_term *record, *fields[3], *code = NULL;
	while (registry != data->arguments_empty) {
		if (!ir_datatype_arguments_view(data, registry, &record, &registry)) return NULL;
		size_t arity = registry_code_view(owner, record, fields);
		if (!arity || projection >= arity) continue;
		if (code) return NULL;
		code = fields[projection];
	}
	return code;
}

const struct ir_term *ir_elaboration_graph_registry_code(struct ir_elaboration_graph *owner, const struct ir_term *registry)
{ return ir_elaboration_graph_registry_projection(owner, registry, 1); }

const struct ir_term *ir_elaboration_graph_registry_probe_set(struct ir_elaboration_graph *owner,
	const struct ir_term *registry, const struct ir_term *probe)
{
	struct ir_datatypes *data = owner->datatype->rules->data;
	const struct ir_term *reverse = data->arguments_empty, *record, *fields[3];
	int found = 0;
	while (registry != data->arguments_empty) {
		if (!ir_datatype_arguments_view(data, registry, &record, &registry)) return NULL;
		if (registry_code_view(owner, record, fields) == 3) {
			if (found++) return NULL;
			fields[2] = probe;
			record = ir_elaboration_apply(owner->datatype->source, owner->code, 3, fields);
		}
		reverse = record ? ir_datatype_arguments_push(data, record, reverse) : NULL;
		if (!reverse) return NULL;
	}
	return found ? ir_datatype_arguments_reverse(data, reverse, data->arguments_empty) : NULL;
}

/* Both projections specialize through ordinary code application. Completed
 * probe normalization is scheduled by the graph-result continuation. */
const struct ir_term *ir_elaboration_graph_registry_partial(struct ir_elaboration_graph *owner,
	const struct ir_term *registry, const struct ir_term *arguments)
{
	struct ir_datatypes *data = owner->datatype->rules->data;
	struct ir_cbpv *cbpv = owner->datatype->cbpv->cbpv;
	const struct ir_term *reverse = data->arguments_empty, *record, *fields[3];
	int found = 0;
	while (registry != data->arguments_empty) {
		if (!ir_datatype_arguments_view(data, registry, &record, &registry)) return NULL;
		size_t arity = registry_code_view(owner, record, fields);
		if (arity) {
			if (found++) return NULL;
			for (size_t i = 1; i < arity; ++i) {
				const struct ir_term *code = ir_cbpv_apply(cbpv, IR_CBPV_FORCE, 1, &fields[i]);
				code = code ? ir_datatype_apply_arguments(data, code, arguments) : NULL;
				fields[i] = code ? ir_cbpv_apply(cbpv, IR_CBPV_THUNK, 1, &code) : NULL;
				if (!fields[i]) return NULL;
			}
			record = ir_elaboration_apply(owner->datatype->source, owner->code, arity, fields);
		}
		reverse = record ? ir_datatype_arguments_push(data, record, reverse) : NULL;
		if (!reverse) return NULL;
	}
	return ir_datatype_arguments_reverse(data, reverse, data->arguments_empty);
}
