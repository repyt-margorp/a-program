#include "elaboration_graph_expression.h"
#include "elaboration_graph_scope.h"
#include "elaboration_graph_observation.h"
#include "elaboration_induction.h"
#include "elaboration_graph_recursion.h"
#include "store.h"
#include "memory.h"

#include <stdlib.h>

static const struct ir_term *apply(struct ir_elaboration_graph *owner, const struct ir_term *op,
	size_t count, const struct ir_term *const *arguments)
{ return ir_elaboration_apply(owner->datatype->source, op, count, arguments); }

static const struct ir_term *key(struct ir_graph *graph)
{
	const struct ir_object *binder = ir_object_create(graph, IR_BINDER, NULL, NULL);
	return binder ? ir_reference(graph, binder) : NULL;
}

struct graph_call {
	const struct ir_term *family, *arguments, *output, *observed, *witness, *projected, *probe;
};

/* Both named and opaque calls expose the same dependent telescope, result
 * and graph premise. This is a typed description, not a proof or evaluation. */
static int call_view(struct ir_elaboration_graph *owner, struct ir_table *types, struct ir_table *callees,
	const struct ir_term *body, struct graph_call *result)
{
	struct ir_pi *pi = owner->datatype->pi->pi;
	struct ir_datatypes *data = owner->datatype->rules->data;
	struct ir_cbpv *cbpv = owner->datatype->cbpv->cbpv;
	struct ir_graph *graph = pi->language->graph;
	struct graph_call call = {.arguments = data->arguments_empty};
	const struct ir_term *cursor = body, *head, *callee, *classifier, *function, *proof = NULL, *returns[3], *recursive[2];
	int named;
	for (;;) {
		if (ir_spine(cursor, 2, &head, recursive) && head == owner->recursive_call) {
			callee = recursive[0]; proof = recursive[1]; named = 2; break;
		}
		if (ir_spine(cursor, 1, &head, &callee)) {
			if (head == owner->named_call) { named = 1; break; }
			if (head == cbpv->forms[IR_CBPV_FORCE]) { named = 0; break; }
		}
		if (cursor->kind != IR_APPLICATION) return 0;
		call.arguments = ir_datatype_arguments_push(data, cursor->as.application.argument, call.arguments);
		if (!call.arguments) return -1;
		cursor = cursor->as.application.function;
	}
	if (named == 2) {
		const struct ir_term *fields[3];
		struct ir_entry *entry = ir_table_find(callees, callee, NULL, 0);
		struct ir_sequent function_sequent;
		if (!entry || !entry->first || !ir_spine(entry->value, 3, &head, fields) || head != owner->recursive_callee ||
			!ir_elaboration_graph_function_view(owner, fields[1], &function_sequent, &classifier)) return 0;
		function = function_sequent.subject; call.family = fields[2];
	} else if (named) {
		const struct ir_term *fields[5];
		struct ir_entry *entry = ir_table_find(callees, callee, NULL, 0);
		if (!entry || !entry->first || !ir_elaboration_graph_callee_view(owner, entry->value, fields)) return 0;
		struct ir_sequent function_sequent, schema, witness;
		if (!ir_elaboration_graph_function_view(owner, fields[1], &function_sequent, &classifier) ||
			!ir_inferred_view(owner->datatype->source->inferred, fields[2], NULL, &schema) ||
			!ir_inferred_view(owner->datatype->source->inferred, fields[3], NULL, &witness)) return 0;
		function = function_sequent.subject; call.family = schema.subject; proof = witness.subject;
		call.projected = ir_elaboration_graph_registry_code(owner, fields[4]);
		call.probe = ir_elaboration_graph_registry_projection(owner, fields[4], 2);
	} else {
		if (callee->kind != IR_REFERENCE || callee->as.reference->kind != IR_BINDER) return 0;
		struct ir_entry *entry = ir_table_find(types, callee->as.reference, NULL, 0);
		if (!entry || !entry->first || !ir_cbpv_view(cbpv, IR_CBPV_U, entry->value, &classifier)) return 0;
		function = callee;
		call.family = apply(owner, owner->syntax, 2, (const struct ir_term *[]){owner->opaque_origin, callee});
		static const char call_label[] = "constructor_label_v1_call";
		const struct ir_term *label = ir_language_resolve(data->language, call_label, sizeof(call_label) - 1);
		proof = call.family && label ? apply(owner, data->member, 2, (const struct ir_term *[]){call.family, label}) : NULL;
	}
	const struct ir_term *pending = call.arguments;
	while (pending != data->arguments_empty) {
		const struct ir_term *domain, *tail, *argument;
		const struct ir_object *binder;
		if (!ir_pi_view(pi, classifier, &domain, &binder, &tail) ||
			!ir_datatype_arguments_view(data, pending, &argument, &pending)) return 0;
		classifier = ir_substitute(graph, tail, 1, &(struct ir_binding){binder, argument});
		if (!classifier) return -1;
	}
	if (!ir_cbpv_total_f(cbpv, classifier, returns)) return 0;
	call.output = returns[2];
	const struct ir_term *forced = named ? ir_cbpv_apply(cbpv, IR_CBPV_FORCE, 1, &function) : NULL;
	const struct ir_term *actual = named ? (forced ? ir_datatype_apply_arguments(data, forced, call.arguments) : NULL) : body;
	call.observed = actual ? ir_cbpv_apply(cbpv, IR_CBPV_EXTRACT, 1, &actual) : NULL;
	call.witness = named == 2 ? proof : proof ? ir_datatype_apply_arguments(data, proof, call.arguments) : NULL;
	if (named == 1 && call.witness) call.witness = ir_cbpv_apply(cbpv, IR_CBPV_EXTRACT, 1, &call.witness);
	if (!call.family || !call.observed || !call.witness) return -1;
	*result = call; return 1;
}

enum expression_kind { EXPR_ATOM, EXPR_DELAYED, EXPR_PASS, EXPR_STORED, EXPR_CONSTRUCTOR, EXPR_CALL, EXPR_BIND, EXPR_CASE };
struct expression_shape {
	enum expression_kind kind;
	const struct ir_term *term, *child, *family, *label, *base, *callee, *arguments;
	const struct ir_object *binder;
	int child_computation;
};
struct expression_frame {
	const struct expression_shape *shape;
	const struct ir_term *pending, *reverse, *callee;
	const struct ir_object *preferred;
	int waiting;
};
struct expression_event {
	size_t result, proof;
	const struct ir_term *observed, *witness;
};
struct expression_plan {
	struct ir_elaboration_graph *owner;
	struct ir_graph *scratch;
	struct ir_table shapes, calls, types, callees, exposures;
	struct graph_scope scope;
	struct expression_event *events;
	size_t event_count, event_capacity;
	const struct ir_term *residual, *continuation, *fixed;
	int normalizing;
};

static const struct ir_term *expression_restore(struct expression_plan *, const struct ir_term *);

/* Shapes are shared, while the cursor visits each executable occurrence.
 * A repeated call DAG node therefore keeps two result/premise pairs. */
static const struct expression_shape *expression_shape(struct expression_plan *plan,
	const struct ir_term *term, int computation)
{
	struct ir_entry *old = ir_table_find(&plan->shapes, term, NULL, computation);
	if (old && old->first) return old->value;
	struct ir_elaboration_graph *owner = plan->owner;
	struct ir_datatypes *data = owner->datatype->rules->data;
	struct ir_cbpv *cbpv = owner->datatype->cbpv->cbpv;
	struct expression_shape shape = {.term = term};
	const struct ir_term *head, *parts[4];
	const struct ir_term *indices;
	if (!computation && (term->kind == IR_REFERENCE ||
		(ir_datatype_type_view(data, term, NULL, &indices) && indices == data->indices_empty))) shape.kind = EXPR_ATOM;
	else if (!computation && ir_cbpv_view(cbpv, IR_CBPV_THUNK, term, &shape.child)) shape.kind = EXPR_DELAYED;
	else if (!computation && ir_datatype_value_view(data, term, &shape.family, &shape.label, &shape.arguments)) shape.kind = EXPR_STORED;
	else if (!computation && ir_cbpv_view(cbpv, IR_CBPV_EXTRACT, term, &shape.child)) {
		shape.kind = EXPR_PASS; shape.child_computation = 1;
	} else if (!computation && ir_spine(term, 4, &head, parts) && head == data->observation) {
		const struct ir_term *expanded = ir_datatype_observation_expand(owner->datatype->induction->rules->compute, term);
		if (!expanded || !ir_cbpv_view(cbpv, IR_CBPV_EXTRACT, expanded, &shape.child)) return NULL;
		shape.kind = EXPR_PASS; shape.child_computation = 1;
	} else if (computation && ir_cbpv_view(cbpv, IR_CBPV_RETURN, term, &shape.child)) shape.kind = EXPR_PASS;
	else if (computation && ir_cbpv_view(cbpv, IR_CBPV_BIND, term, (const struct ir_term *[2]){0})) {
		const struct ir_term *parts[2], *domain, *tail;
		ir_cbpv_view(cbpv, IR_CBPV_BIND, term, parts);
		shape.kind = EXPR_BIND; shape.child = parts[0]; shape.base = parts[1];
		if (ir_typed_lambda_view(owner->datatype->pi->pi, shape.base, &domain, &shape.binder, &tail)) shape.base = tail;
		else if (shape.base->kind == IR_LAMBDA) {
			shape.binder = shape.base->as.lambda.binder; shape.base = shape.base->as.lambda.body;
		}
	}
	else if (computation && ir_spine(term, 4, &head, parts) && head == data->induction) {
		shape.kind = EXPR_CASE; shape.base = term; shape.child = parts[3]; shape.arguments = data->arguments_empty;
	}
	else if (computation) {
		const struct ir_term *constructed;
		int status = ir_datatype_constructed(owner->datatype->induction->rules->compute, term, &constructed);
		if (status < 0) return NULL;
		if (status) {
			shape.kind = EXPR_CONSTRUCTOR;
			if (!ir_datatype_value_view(data, constructed, &shape.family, &shape.label, &shape.arguments)) return NULL;
			shape.base = term;
			while (!ir_datatype_constructor_view(data, shape.base, NULL, NULL)) shape.base = shape.base->as.application.function;
		} else {
			shape.kind = EXPR_CALL; shape.arguments = data->arguments_empty; shape.base = term;
			for (;;) {
				if (ir_spine(shape.base, 4, &head, parts) && head == data->induction) {
					shape.kind = EXPR_CASE; shape.child = parts[3]; break;
				}
				if (ir_spine(shape.base, 2, &head, parts) && head == owner->recursive_call) break;
				if (ir_spine(shape.base, 1, &head, parts)) {
					if (head == owner->named_call) break;
					if (head == cbpv->forms[IR_CBPV_FORCE]) { shape.callee = parts[0]; break; }
				}
				if (shape.base->kind != IR_APPLICATION) return NULL;
				shape.arguments = ir_datatype_arguments_push(data, shape.base->as.application.argument, shape.arguments);
				if (!shape.arguments) return NULL;
				shape.base = shape.base->as.application.function;
			}
		}
	} else return NULL;
	struct expression_shape *stored = ir_graph_allocate(plan->scratch, sizeof(*stored));
	if (!stored) return NULL;
	*stored = shape;
	return ir_table_put(&plan->shapes, term, NULL, computation, stored) ? stored : NULL;
}

static int expression_call(struct expression_plan *plan, const struct ir_term *body,
	const struct ir_object *preferred, const struct ir_term **value)
{
	struct ir_elaboration_graph *owner = plan->owner;
	struct ir_datatypes *data = owner->datatype->rules->data;
	struct ir_graph *graph = data->language->graph;
	struct graph_call call;
	/* The callee index is fixed and existing binder types never change in
	 * this leaf. Cache exact-code descriptions, never native proof validity. */
	struct ir_entry *known = ir_table_find(&plan->calls, body, NULL, 0);
	if (known && known->first) call = *(const struct graph_call *)known->value;
	else {
		if (call_view(owner, &plan->types, &plan->callees, body, &call) != 1) return 0;
		struct graph_call *stored = ir_graph_allocate(plan->scratch, sizeof(*stored));
		if (!stored) return 0;
		*stored = call;
		if (!ir_table_put(&plan->calls, body, NULL, 0, stored)) return 0;
	}
	struct ir_entry *used = preferred ? ir_table_find(&plan->types, preferred, NULL, 0) : NULL;
	const struct ir_term *returned = preferred && (!used || !used->first) ? ir_reference(graph, preferred) : key(graph);
	const struct ir_term *trace = key(graph);
	const struct ir_term *premise = ir_datatype_apply_arguments(data, call.family, call.arguments);
	premise = premise && returned ? ir_application(graph, premise, returned) : NULL;
	if (!returned || !trace || !premise ||
		!ir_reserve((void **)&plan->scope.parameters, &plan->scope.capacity, plan->scope.count + 2, sizeof(*plan->scope.parameters)) ||
		!ir_reserve((void **)&plan->events, &plan->event_capacity, plan->event_count + 1, sizeof(*plan->events)) ||
		!ir_table_put(&plan->types, returned->as.reference, NULL, 0, call.output) ||
		!ir_table_put(&plan->types, trace->as.reference, NULL, 0, premise)) return 0;
	size_t position = plan->scope.count;
	plan->scope.parameters[plan->scope.count++] = (struct ir_pi_parameter){call.output, returned->as.reference};
	plan->scope.parameters[plan->scope.count++] = (struct ir_pi_parameter){premise, trace->as.reference};
	plan->events[plan->event_count++] = (struct expression_event){position, position + 1, call.observed, call.witness};
	*value = returned; return 1;
}

/* Reify only unfinished executable frames. Completed call observations are
 * already symbolic parameters; no descriptor or origin enters this closure. */
static const struct ir_term *expression_context(struct expression_plan *plan,
	const struct expression_frame *stack, size_t count)
{
	struct ir_elaboration_graph *owner = plan->owner;
	struct ir_datatypes *data = owner->datatype->rules->data;
	struct ir_cbpv *cbpv = owner->datatype->cbpv->cbpv;
	struct ir_graph *graph = data->language->graph;
	const struct ir_term *hole = key(graph), *body = hole;
	for (size_t i = count; body && i; --i) {
		const struct expression_frame *frame = &stack[i - 1];
		const struct expression_shape *shape = frame->shape;
		if (shape->kind == EXPR_PASS && frame->waiting == 3) {
			body = ir_cbpv_apply(cbpv, shape->child_computation ? IR_CBPV_EXTRACT : IR_CBPV_RETURN, 1, &body);
		} else if (shape->kind == EXPR_BIND && frame->waiting == 3) continue;
		else if (shape->kind == EXPR_BIND && frame->waiting == 4) {
			const struct ir_term *parts[2];
			if (!ir_cbpv_view(cbpv, IR_CBPV_BIND, shape->term, parts)) return NULL;
			body = ir_cbpv_apply(cbpv, IR_CBPV_BIND, 2, (const struct ir_term *[]){body, parts[1]});
		} else if (shape->kind == EXPR_CASE && frame->waiting == 5) {
			const struct ir_term *head, *parts[4];
			if (!ir_spine(shape->base, 4, &head, parts) || head != data->induction) return NULL;
			parts[3] = body;
			body = apply(owner, data->induction, 4, parts);
			body = body ? ir_datatype_apply_arguments(data, body, shape->arguments) : NULL;
		} else if (frame->waiting == 1 || frame->waiting == 2) {
			const struct ir_term *arguments = frame->pending, *prefix = frame->reverse, *value;
			if (frame->waiting == 1) arguments = ir_datatype_arguments_push(data, body, arguments);
			while (arguments && prefix != data->arguments_empty) {
				if (!ir_datatype_arguments_view(data, prefix, &value, &prefix)) return NULL;
				arguments = ir_datatype_arguments_push(data, value, arguments);
			}
			if (!arguments) return NULL;
			if (shape->kind == EXPR_STORED) body = ir_datatype_value(data, shape->family, shape->label, arguments);
			else {
				const struct ir_term *callee = frame->waiting == 2 ? body : frame->callee;
				const struct ir_term *base = callee ? ir_cbpv_apply(cbpv, IR_CBPV_FORCE, 1, &callee) : shape->base;
				body = base ? ir_datatype_apply_arguments(data, base, arguments) : NULL;
			}
		} else return NULL;
	}
	return hole && body ? ir_lambda(graph, hole->as.reference, body) : NULL;
}

/* Complete calls in the discriminant before suspending its case. The same
 * pending-expression closure preserves applications outside that case. */
static int expression_case_suspend(struct expression_plan *plan, const struct expression_frame *stack,
	size_t count, const struct ir_term *body)
{
	int pending = 0;
	for (size_t i = 0; i + 1 < count; ++i) if (stack[i].waiting != 3) pending = 1;
	if (pending) {
		plan->continuation = expression_context(plan, stack, count - 1);
		if (!plan->continuation) return 0;
	}
	plan->residual = body; return 1;
}

static int expression_expose(struct expression_plan *plan, const struct ir_term *body, const struct ir_term **expanded)
{
	struct ir_entry *known = ir_table_find(&plan->exposures, body, NULL, 0);
	if (known && known->first) { *expanded = known->value; return 1; }
	struct graph_call call;
	if (call_view(plan->owner, &plan->types, &plan->callees, body, &call) != 1) return 0;
	int exposed = ir_elaboration_graph_probe_case(plan->owner, &plan->callees, call.probe, call.arguments, plan->fixed);
	if (exposed < 0) return 0;
	*expanded = NULL;
	if (exposed && call.projected) {
		struct ir_cbpv *cbpv = plan->owner->datatype->cbpv->cbpv;
		*expanded = ir_cbpv_apply(cbpv, IR_CBPV_FORCE, 1, &call.projected);
		*expanded = *expanded ? ir_datatype_apply_arguments(plan->owner->datatype->rules->data, *expanded, call.arguments) : NULL;
		if (!*expanded) return 0;
	}
	return ir_table_put(&plan->exposures, body, NULL, 0, *expanded) != 0;
}

static const struct ir_term *expression_value(struct expression_plan *plan, const struct ir_term *body)
{
	struct ir_elaboration_graph *owner = plan->owner;
	struct ir_datatypes *data = owner->datatype->rules->data;
	struct ir_cbpv *cbpv = owner->datatype->cbpv->cbpv;
	struct expression_frame *stack = NULL;
	size_t count = 0, capacity = 0;
	const struct ir_term *result = NULL;
	const struct expression_shape *shape = expression_shape(plan, body, 1);
	if (!shape || !ir_reserve((void **)&stack, &capacity, 1, sizeof(*stack))) goto done;
	stack[count++] = (struct expression_frame){.shape = shape, .pending = shape->arguments, .reverse = data->arguments_empty};
	while (count) {
		struct expression_frame *frame = &stack[count - 1]; shape = frame->shape;
		if (result) {
			if (frame->waiting == 5) {
				const struct ir_term *head, *parts[4];
				if (!ir_spine(shape->base, 4, &head, parts) || head != data->induction) goto done;
				parts[3] = result;
				const struct ir_term *body = apply(owner, data->induction, 4, parts);
				body = body ? ir_datatype_apply_arguments(data, body, shape->arguments) : NULL;
				if (!body || !expression_case_suspend(plan, stack, count, body)) goto done;
				result = NULL; goto done;
			}
			if (frame->waiting == 4) {
				/* Reuse the lexical continuation binder when possible. Any
				 * necessary code-only renaming uses Core's existing scoped
				 * substitution; no proof metadata goes under beta. */
				const struct ir_term *body = shape->base;
				if (shape->binder) {
					if (!ir_reference_is(result, shape->binder)) body = ir_substitute(data->language->graph,
						body, 1, &(struct ir_binding){shape->binder, result});
				} else body = ir_application(data->language->graph, body, result);
				const struct expression_shape *next = body ? expression_shape(plan, body, 1) : NULL;
				const struct ir_object *preferred = frame->preferred;
				frame->waiting = 3; result = NULL;
				if (!next || !ir_reserve((void **)&stack, &capacity, count + 1, sizeof(*stack))) goto done;
				stack[count++] = (struct expression_frame){.shape = next, .pending = next->arguments,
					.reverse = data->arguments_empty, .preferred = preferred}; continue;
			}
			if (frame->waiting == 2) frame->callee = result;
			else if (frame->waiting == 1) {
				frame->reverse = ir_datatype_arguments_push(data, result, frame->reverse);
				if (!frame->reverse) { result = NULL; goto done; }
			} else if (frame->waiting == 3) { --count; continue; }
			else { result = NULL; goto done; }
			frame->waiting = 0; result = NULL;
		}
		if (shape->kind == EXPR_ATOM) { result = shape->term; --count; continue; }
		if (shape->kind == EXPR_DELAYED) {
			/* Stored code has not run. Its native heads belong in the value;
			 * planning-only graph proof operands do not become row parameters. */
			result = expression_restore(plan, shape->term);
			if (!result) goto done;
			--count; continue;
		}
		if (shape->kind == EXPR_CASE && shape->child->kind == IR_REFERENCE &&
			shape->child->as.reference->kind == IR_BINDER) {
			if (!expression_case_suspend(plan, stack, count, shape->term)) goto done;
			goto done;
		}
		const struct ir_term *child = NULL; int computation = 0;
		const struct ir_object *preferred = NULL;
		if (shape->kind == EXPR_CASE) {
			child = shape->child; frame->waiting = 5;
		} else if (shape->kind == EXPR_PASS) {
			child = shape->child; computation = shape->child_computation; frame->waiting = 3; preferred = frame->preferred;
		} else if (shape->kind == EXPR_BIND) {
			child = shape->child; computation = 1; preferred = shape->binder; frame->waiting = 4;
		} else if (shape->callee && !frame->callee) { child = shape->callee; frame->waiting = 2; }
		else if (frame->pending != data->arguments_empty) {
			if (!ir_datatype_arguments_view(data, frame->pending, &child, &frame->pending)) goto done;
			frame->waiting = 1;
		}
		if (child) {
			const struct expression_shape *next = expression_shape(plan, child, computation);
			if (!next || !ir_reserve((void **)&stack, &capacity, count + 1, sizeof(*stack))) goto done;
			stack[count++] = (struct expression_frame){.shape = next, .pending = next->arguments, .reverse = data->arguments_empty, .preferred = preferred}; continue;
		}
		const struct ir_term *arguments = ir_datatype_arguments_reverse(data, frame->reverse, data->arguments_empty);
		if (!arguments) goto done;
		if (shape->kind == EXPR_STORED) result = ir_datatype_value(data, shape->family, shape->label, arguments);
		else {
			const struct ir_term *base = frame->callee ? ir_cbpv_apply(cbpv, IR_CBPV_FORCE, 1, &frame->callee) : shape->base;
			const struct ir_term *code = base ? ir_datatype_apply_arguments(data, base, arguments) : NULL;
			if (!code) goto done;
			if (shape->kind == EXPR_CONSTRUCTOR) result = ir_cbpv_apply(cbpv, IR_CBPV_EXTRACT, 1, &code);
			else {
				const struct ir_term *expanded;
				if (!expression_expose(plan, code, &expanded)) goto done;
				if (expanded) {
					plan->normalizing = 1;
					if (!expression_case_suspend(plan, stack, count, expanded)) goto done;
					goto done;
				}
				if (!expression_call(plan, code, frame->preferred, &result)) goto done;
			}
		}
		if (!result) goto done;
		--count;
	}
done:
	free(stack); return count ? NULL : result;
}


static const struct ir_term *expression_close(struct expression_plan *plan, size_t inputs,
	const struct ir_term *witness)
{
	struct ir_pi *pi = plan->owner->datatype->pi->pi;
	struct ir_graph *graph = pi->language->graph;
	for (size_t i = plan->event_count; witness && i; --i) {
		struct expression_event *event = &plan->events[i - 1];
		struct ir_pi_parameter *returned = &plan->scope.parameters[event->result], *proof = &plan->scope.parameters[event->proof];
		witness = ir_typed_lambda(pi, proof->domain, proof->binder, witness);
		witness = witness ? ir_typed_lambda(pi, returned->domain, returned->binder, witness) : NULL;
		witness = witness ? ir_application(graph, witness, event->observed) : NULL;
		witness = witness ? ir_application(graph, witness, event->witness) : NULL;
	}
	return witness ? ir_pi_parameters(pi, 1, inputs, plan->scope.parameters, witness) : NULL;
}

/* Restore selected executable heads in one exact DAG pass. Registry entries
 * denote closed native functions; they are inserted as code, never traversed
 * or normalized here. There is no binder substitution or proof operation. */
static const struct ir_term *expression_restore(struct expression_plan *plan, const struct ir_term *body)
{
	struct ir_elaboration_graph *owner = plan->owner;
	struct ir_graph *graph = owner->datatype->pi->pi->language->graph;
	struct restore_frame { const struct ir_term *term; int entered; } *stack = NULL;
	size_t count = 0, capacity = 0;
	struct ir_table memo = {0};
	const struct ir_term *result = NULL;
	if (!ir_reserve((void **)&stack, &capacity, 1, sizeof(*stack))) goto done;
	stack[count++] = (struct restore_frame){body, 0};
	while (count) {
		struct restore_frame *frame = &stack[count - 1];
		const struct ir_term *term = frame->term, *head, *identity, *value = NULL;
		struct ir_entry *known = ir_table_find(&memo, term, NULL, 0);
		if (known && known->first) { --count; continue; }
		const struct ir_term *recursive[2];
		int self_call = ir_spine(term, 2, &head, recursive) && head == owner->recursive_call;
		if (self_call || (ir_spine(term, 1, &head, &identity) && head == owner->named_call)) {
			if (self_call) identity = recursive[0];
			struct ir_entry *entry = ir_table_find(&plan->callees, identity, NULL, 0);
			const struct ir_term *fields[5], *type;
			struct ir_sequent function;
			if (!entry || !entry->first || !(self_call ? ir_spine(entry->value, 3, &head, fields) && head == owner->recursive_callee :
				ir_elaboration_graph_callee_view(owner, entry->value, fields)) ||
				!ir_elaboration_graph_function_view(owner, fields[1], &function, &type)) goto done;
			value = ir_cbpv_apply(owner->datatype->cbpv->cbpv, IR_CBPV_FORCE, 1, &function.subject);
		} else if (term->kind == IR_REFERENCE) value = term;
		else if (!frame->entered) {
			frame->entered = 1;
			if (!ir_reserve((void **)&stack, &capacity, count + 2, sizeof(*stack))) goto done;
			if (term->kind == IR_LAMBDA) stack[count++] = (struct restore_frame){term->as.lambda.body, 0};
			else {
				stack[count++] = (struct restore_frame){term->as.application.argument, 0};
				stack[count++] = (struct restore_frame){term->as.application.function, 0};
			}
			continue;
		} else if (term->kind == IR_LAMBDA) {
			known = ir_table_find(&memo, term->as.lambda.body, NULL, 0);
			value = known && known->first ? ir_lambda(graph, term->as.lambda.binder, known->value) : NULL;
		} else {
			struct ir_entry *function = ir_table_find(&memo, term->as.application.function, NULL, 0);
			struct ir_entry *argument = ir_table_find(&memo, term->as.application.argument, NULL, 0);
			value = function && function->first && argument && argument->first ? ir_application(graph, function->value, argument->value) : NULL;
		}
		if (!value || !ir_table_put(&memo, term, NULL, 0, value)) goto done;
		--count;
	}
	struct ir_entry *entry = ir_table_find(&memo, body, NULL, 0);
	result = entry && entry->first ? entry->value : NULL;
done:
	free(memo.entries); free(stack); return result;
}

static const struct ir_term *expression_split(struct expression_plan *plan,
	const struct ir_graph_expression_input *input, size_t inputs)
{
	struct ir_elaboration_graph *owner = plan->owner;
	struct ir_datatypes *data = owner->datatype->rules->data;
	struct ir_pi *pi = owner->datatype->pi->pi;
	struct ir_cbpv *cbpv = owner->datatype->cbpv->cbpv;
	struct ir_graph *graph = pi->language->graph;
	const struct ir_term *residual = plan->residual;
	const struct ir_term *code = plan->continuation ? ir_substitute(graph, plan->continuation->as.lambda.body,
		1, &(struct ir_binding){plan->continuation->as.lambda.binder, residual}) : residual;
	const struct ir_term *body = code ? expression_restore(plan, code) : NULL;
	const struct ir_term *case_head, *case_parts[4], *case_base = residual;
	while (!plan->normalizing && !(ir_spine(case_base, 4, &case_head, case_parts) && case_head == data->induction)) {
		if (case_base->kind != IR_APPLICATION) return NULL;
		case_base = case_base->as.application.function;
	}
	int concrete = plan->normalizing || !(case_parts[3]->kind == IR_REFERENCE && case_parts[3]->as.reference->kind == IR_BINDER);
	if (concrete && !plan->normalizing) {
		const struct ir_term *value = case_parts[3], *computation;
		if (!ir_datatype_value_view(data, value, NULL, NULL, NULL)) {
			if (!ir_cbpv_view(cbpv, IR_CBPV_EXTRACT, value, &computation) ||
				ir_datatype_constructed(owner->datatype->induction->rules->compute, computation, &value) != 1) return NULL;
		}
	}
	const struct ir_term *context = plan->continuation;
	if (concrete && !context) {
		context = key(graph);
		context = context ? ir_lambda(graph, context->as.reference, context) : NULL;
	}
	if (context) residual = apply(owner, concrete ? owner->resume_context : owner->case_context, 2,
		(const struct ir_term *[]){context, residual});
	body = body ? ir_pi_parameters(pi, 1, plan->scope.count, plan->scope.parameters, body) : NULL;
	const struct ir_term *function = body ? ir_cbpv_apply(cbpv, IR_CBPV_THUNK, 1, &body) : NULL;
	const struct ir_term *type = ir_pi_parameters(pi, 0, plan->scope.count, plan->scope.parameters, plan->scope.result);
	const struct ir_term *arguments = data->arguments_empty;
	for (size_t i = plan->scope.count; arguments && i; --i) {
		const struct ir_term *value = ir_reference(graph, plan->scope.parameters[i - 1].binder);
		arguments = value ? ir_datatype_arguments_push(data, value, arguments) : NULL;
	}
	const struct ir_term *continuation = key(graph);
	const struct ir_term *witness = continuation;
	if (plan->event_count) {
		witness = continuation ? ir_elaboration_graph_apply_parameters(graph, continuation, plan->scope.count, plan->scope.parameters) : NULL;
		witness = witness ? expression_close(plan, inputs, witness) : NULL;
	}
	witness = witness ? ir_lambda(graph, continuation->as.reference, witness) : NULL;
	const struct ir_term *scan = function && type && arguments && residual ? apply(owner, owner->scan, 9,
		(const struct ir_term *[]){type, input->arguments, input->self, function, residual,
			data->arguments_empty, input->counter, input->registry, arguments}) : NULL;
	return scan && witness ? apply(owner, owner->trace_join, 2, (const struct ir_term *[]){witness, scan}) : NULL;
}

const struct ir_term *ir_elaboration_graph_expression(struct ir_elaboration_graph *owner,
	const struct ir_graph_expression_input *input)
{
	struct ir_pi *pi = owner->datatype->pi->pi;
	struct ir_datatypes *data = owner->datatype->rules->data;
	struct ir_graph *graph = pi->language->graph;
	struct expression_plan plan = {.owner = owner, .scratch = ir_graph_create(), .fixed = input->arguments};
	const struct ir_term *result = NULL;
	if (!plan.scratch || input->self->kind != IR_REFERENCE || input->self->as.reference->kind != IR_BINDER ||
		ir_elaboration_graph_scope_view(owner, input->type, &plan.scope) != 1) goto done;
	size_t inputs = plan.scope.count;
	for (size_t i = 0; i < inputs; ++i) {
		struct ir_entry *old = ir_table_find(&plan.types, plan.scope.parameters[i].binder, NULL, 0);
		if ((old && old->first) || !ir_table_put(&plan.types, plan.scope.parameters[i].binder, NULL, 0, plan.scope.parameters[i].domain)) goto done;
	}
	const struct ir_term **registries = NULL;
	size_t registry_count = 0, registry_capacity = 0;
	struct ir_table visited = {0};
	if (!ir_reserve((void **)&registries, &registry_capacity, 1, sizeof(*registries))) goto done;
	registries[registry_count++] = input->registry;
	int indexed = 1;
	while (registry_count && indexed) {
		const struct ir_term *registry = registries[--registry_count], *record, *head, *fields[5];
		int root = registry == input->registry;
		struct ir_entry *seen = ir_table_find(&visited, registry, NULL, 0);
		if (seen && seen->first) continue;
		if (!ir_table_put(&visited, registry, NULL, 0, registry)) { indexed = 0; break; }
		while (registry != data->arguments_empty) {
			if (!ir_datatype_arguments_view(data, registry, &record, &registry)) { indexed = 0; break; }
			if ((ir_spine(record, 2, &head, fields) && (head == owner->hypothesis || head == owner->code)) ||
				(ir_spine(record, 3, &head, fields) && head == owner->code)) continue;
			if (ir_spine(record, 3, &head, fields) && head == owner->observed) {
				if (!ir_table_put(&plan.callees, fields[0], NULL, 0, record)) indexed = 0;
				continue;
			}
			if (ir_spine(record, 3, &head, fields) && head == owner->recursive_callee) {
				if (root && !ir_table_put(&plan.callees, fields[0], NULL, 0, record)) indexed = 0;
				continue;
			}
			if (!ir_elaboration_graph_callee_view(owner, record, fields) ||
				!ir_table_put(&plan.callees, fields[0], NULL, 0, record) ||
				!ir_reserve((void **)&registries, &registry_capacity, registry_count + 1, sizeof(*registries))) { indexed = 0; break; }
			registries[registry_count++] = fields[4];
		}
	}
	free(registries); free(visited.entries);
	if (!indexed) goto done;
	const struct ir_term *value = expression_value(&plan, input->body);
	if (!value) {
		if (plan.residual) result = expression_split(&plan, input, inputs);
		goto done;
	}
	const struct ir_term *row = ir_datatype_apply_arguments(data, input->self, input->arguments);
	row = row ? ir_application(graph, row, value) : NULL;
	row = row ? ir_pi_parameters(pi, 0, plan.scope.count, plan.scope.parameters, row) : NULL;
	const struct ir_term *label = input->label, *next = input->next;
	row = row && label ? ir_datatype_schema(data, label, input->self->as.reference, row) : NULL;
	const struct ir_term *member = label ? apply(owner, data->member, 2, (const struct ir_term *[]){input->self, label}) : NULL;
	const struct ir_term *witness = member ? ir_elaboration_graph_apply_parameters(graph, member, plan.scope.count, plan.scope.parameters) : NULL;
	witness = witness ? expression_close(&plan, inputs, witness) : NULL;
	result = row && witness && next ? apply(owner, owner->node, 3, (const struct ir_term *[]){row, witness, next}) : NULL;
done:
	free(plan.scope.parameters); free(plan.events); free(plan.shapes.entries); free(plan.calls.entries); free(plan.types.entries); free(plan.callees.entries); free(plan.exposures.entries);
	ir_graph_destroy(plan.scratch); return result;
}

