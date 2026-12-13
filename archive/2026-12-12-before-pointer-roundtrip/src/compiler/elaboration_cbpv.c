#include "elaboration_cbpv.h"
#include "stage_symbols.h"


static int code_inputs(void *state, const struct ir_proof_rule *rule, uint64_t *code, uint64_t *calls)
{
	struct ir_cbpv_verifier *cbpv = ((struct ir_elaboration_cbpv *)state)->cbpv;
	const struct ir_term *op = rule->operation;
	*calls = 0;
	if (op == cbpv->force) { *code = 1; *calls = 1; }
	else if (op == cbpv->return_ || op == cbpv->thunk || op == cbpv->extract) *code = 1;
	else if (op == cbpv->bind) { *code = 3; *calls = 2; }
	else return 0;
	return 1;
}

static const struct ir_term *unary(struct ir_elaboration_cbpv *adapter, const struct ir_term *operation, const struct ir_term *input)
{
	return ir_elaboration_apply(adapter->source, adapter->unary, 2, (const struct ir_term *[]){operation, input});
}

int ir_elaboration_cbpv_function_view(struct ir_cbpv_verifier *rules, const struct ir_sequent *sequent,
	const struct ir_term **operation, enum ir_judgement *kind, const struct ir_term **classifier)
{
	const struct ir_term *contents[3];
	if (sequent->kind == IR_VALUE && ir_cbpv_view(rules->cbpv, IR_CBPV_U, sequent->classifier, contents)) {
		*operation = rules->force; *kind = IR_COMPUTATION; *classifier = contents[0]; return 1;
	}
	if (sequent->kind == IR_COMPUTATION && ir_cbpv_total_f(rules->cbpv, sequent->classifier, contents)) {
		*operation = rules->extract; *kind = IR_VALUE; *classifier = contents[2]; return 1;
	}
	return 0;
}

const struct ir_term *ir_elaboration_cbpv_callable_type(struct ir_cbpv_verifier *rules, const struct ir_term *type)
{
	struct ir_sequent view = {.kind = IR_COMPUTATION, .classifier = type};
	const struct ir_term *operation;
	while (ir_elaboration_cbpv_function_view(rules, &view, &operation, &view.kind, &view.classifier)) {}
	return view.kind == IR_COMPUTATION ? view.classifier : NULL;
}

int ir_elaboration_cbpv_function(struct ir_elaboration *source, struct ir_cbpv_verifier *rules,
	const struct ir_term *descriptor, const struct ir_term **next)
{
	struct ir_sequent sequent; const struct ir_term *operation, *classifier;
	enum ir_judgement kind;
	if (!ir_inferred_view(source->inferred, descriptor, NULL, &sequent)) return -1;
	if (!ir_elaboration_cbpv_function_view(rules, &sequent, &operation, &kind, &classifier)) return 0;
	*next = ir_elaboration_native(source, operation, 1, &descriptor); return *next ? 1 : -1;
}

static int eliminate(void *state, struct ir_elaboration *source, const struct ir_elaboration_input *input,
	const struct ir_term *function, const struct ir_term **result)
{
	struct ir_elaboration_cbpv *adapter = state;
	const struct ir_term *next;
	int status = ir_elaboration_cbpv_function(source, adapter->cbpv, function, &next);
	if (status != 1) return status;
	*result = ir_elaboration_apply(source, source->callee, 4, (const struct ir_term *[]){input->context, input->environment, input->term,
		next});
	return *result ? 1 : -1;
}

static int check(void *state, struct ir_elaboration *source, const struct ir_elaboration_input *input,
	const struct ir_term *expected, const struct ir_term **out)
{
	struct ir_elaboration_cbpv *adapter = state;
	const struct ir_term *head, *body, *type;
	struct ir_sequent target;
	if (!ir_inferred_view(source->inferred, expected, NULL, &target) || target.kind != IR_VALUE_TYPE ||
		!ir_cbpv_view(adapter->cbpv->cbpv, IR_CBPV_U, target.subject, &type)) return 0;
	if (!(ir_spine(input->term, 1, &head, &body) && head == adapter->source_quote) &&
		!ir_cbpv_view(adapter->cbpv->cbpv, IR_CBPV_THUNK, input->term, &body)) return 0;
	const struct ir_term *formed = ir_elaboration_context(source, input->context, input->environment, type);
	formed = formed ? ir_elaboration_apply(source, source->as_type, 1, &formed) : NULL;
	const struct ir_term *checked = formed ? ir_elaboration_check(source, input->context, input->environment, body, formed) : NULL;
	*out = checked ? ir_elaboration_native(source, adapter->cbpv->thunk, 1, &checked) : NULL;
	if (!*out) return -2;
	return ir_typed_lambda_view(adapter->pi->pi, body, NULL, NULL, NULL) ? 3 : 1;
}

static int check_first(void *state, struct ir_elaboration *source,
	const struct ir_term *term, const struct ir_term **child)
{
	(void)source;
	struct ir_elaboration_cbpv *adapter = state;
	const struct ir_term *head;
	if ((ir_spine(term, 1, &head, child) && head == adapter->source_quote) ||
		ir_cbpv_view(adapter->cbpv->cbpv, IR_CBPV_THUNK, term, child)) return 2;
	return 0;
}

static int let_syntax(struct ir_elaboration_cbpv *adapter, const struct ir_term *lambda,
	const struct ir_term **key, const struct ir_term **body)
{
	if (lambda->kind != IR_LAMBDA) return -1;
	struct ir_graph *graph = adapter->cbpv->cbpv->language->graph;
	const struct ir_object *old = lambda->as.lambda.binder;
	const struct ir_object *fresh = ir_object_create(graph, IR_BINDER, old->owner, old->payload);
	*key = fresh ? ir_reference(graph, fresh) : NULL;
	*body = *key ? ir_substitute(graph, lambda->as.lambda.body, 1, &(struct ir_binding){old, *key}) : NULL;
	return *body ? 1 : -2;
}

static const struct ir_term *let_plan(struct ir_elaboration_cbpv *adapter,
	const struct ir_elaboration_input *input, const struct ir_term *left,
	const struct ir_term *key, const struct ir_term *body, const struct ir_term *finish)
{
	struct ir_elaboration *source = adapter->source;
	const struct ir_term *child = ir_elaboration_context(source, input->context, input->environment, left);
	child = child ? ir_elaboration_apply(source, source->as_term, 1, &child) : NULL;
	return child ? ir_elaboration_apply(source, adapter->let_value, 6,
		(const struct ir_term *[]){input->context, input->environment, key, body, child, finish}) : NULL;
}

static int hint(void *state, struct ir_elaboration *source, const struct ir_elaboration_input *input,
	const struct ir_term **result)
{
	struct ir_elaboration_cbpv *adapter = state;
	const struct ir_term *head, *a[2], *key, *body, *continuation;
	if (!(ir_spine(input->term, 2, &head, a) && head == adapter->source_let)) {
		const struct ir_object *binder;
		if (!ir_cbpv_view(adapter->cbpv->cbpv, IR_CBPV_BIND, input->term, a) ||
			!ir_typed_lambda_view(adapter->pi->pi, a[1], NULL, &binder, &body)) return 0;
		continuation = ir_lambda(adapter->cbpv->cbpv->language->graph, binder, body);
		if (!continuation) return -2;
	} else continuation = a[1];
	int status = let_syntax(adapter, continuation, &key, &body);
	if (status != 1) return status;
	const struct ir_term *candidate = ir_elaboration_result_hint(source, input->context, input->environment, body);
	candidate = candidate ? ir_elaboration_apply(source, adapter->let_hint_closed, 2,
		(const struct ir_term *[]){key, candidate}) : NULL;
	const struct ir_term *dependent = let_plan(adapter, input, a[0], key, body, adapter->let_hint_body);
	*result = candidate && dependent ? ir_elaboration_apply(source, source->attempt, 2,
		(const struct ir_term *[]){candidate, dependent}) : NULL;
	return *result ? 1 : -2;
}

static int hint_apply(void *state, struct ir_elaboration *source, const struct ir_elaboration_input *input,
	const struct ir_term *callee, const struct ir_term **result)
{
	struct ir_elaboration_cbpv *adapter = state;
	struct ir_sequent type;
	if (!ir_inferred_view(source->inferred, callee, NULL, &type) || type.kind != IR_COMPUTATION_TYPE) return -1;
	const struct ir_term *callable = ir_elaboration_cbpv_callable_type(adapter->cbpv, type.subject);
	if (!callable || callable == type.subject) return -1;
	const struct ir_term *formed = ir_elaboration_context(source, input->context, input->environment, callable);
	formed = formed ? ir_elaboration_apply(source, source->as_type, 1, &formed) : NULL;
	*result = formed ? ir_elaboration_apply(source, source->result_callee, 4,
		(const struct ir_term *[]){input->context, input->environment, input->term, formed}) : NULL;
	return *result ? 1 : -2;
}

static int synthesize(void *state, struct ir_elaboration *source, const struct ir_elaboration_input *input, const struct ir_term **result)
{
	struct ir_elaboration_cbpv *adapter = state;
	struct ir_cbpv *cbpv = adapter->cbpv->cbpv;
	const struct ir_term *arguments[3], *head;
	if (ir_spine(input->term, 1, &head, arguments) && head == adapter->source_quote) {
		const struct ir_term *child = ir_elaboration_context(source, input->context, input->environment, arguments[0]);
		child = child ? ir_elaboration_apply(source, source->as_term, 1, &child) : NULL;
		*result = child ? ir_elaboration_apply(source, adapter->quote_ready, 1, &child) : NULL;
		return *result ? 1 : -2;
	}
	if (ir_spine(input->term, 2, &head, arguments) && head == adapter->source_let) {
		const struct ir_term *key, *body;
		int status = let_syntax(adapter, arguments[1], &key, &body);
		if (status != 1) return status;
		*result = let_plan(adapter, input, arguments[0], key, body, adapter->let_body);
		return *result ? 1 : -2;
	}
	if (ir_cbpv_view(cbpv, IR_CBPV_F, input->term, arguments)) {
		const struct ir_term *value_type = ir_elaboration_context(source, input->context, input->environment, arguments[2]);
		value_type = ir_elaboration_apply(source, source->as_domain, 1, &value_type);
		*result = ir_elaboration_apply(source, adapter->f_type, 3, (const struct ir_term *[]){arguments[0], arguments[1], value_type});
		return *result ? 1 : -1;
	}
	const enum ir_cbpv_form forms[] = {IR_CBPV_U, IR_CBPV_RETURN, IR_CBPV_THUNK, IR_CBPV_FORCE, IR_CBPV_EXTRACT};
	const struct ir_term *proofs[] = {adapter->cbpv->u, adapter->cbpv->return_, adapter->cbpv->thunk, adapter->cbpv->force, adapter->cbpv->extract};
	const struct ir_term *adapt[] = {source->as_type, source->as_value, source->as_computation, source->as_value, source->as_computation};
	for (size_t i = 0; i < sizeof(forms)/sizeof(*forms); ++i) {
		if (!ir_cbpv_view(cbpv, forms[i], input->term, arguments)) continue;
		const struct ir_term *child = ir_elaboration_context(source, input->context, input->environment, arguments[0]);
		child = ir_elaboration_apply(source, adapt[i], 1, &child); *result = unary(adapter, proofs[i], child);
		return *result ? 1 : -1;
	}
	if (ir_cbpv_view(cbpv, IR_CBPV_BIND, input->term, arguments)) {
		const struct ir_term *left = ir_elaboration_context(source, input->context, input->environment, arguments[0]);
		const struct ir_term *right = ir_elaboration_context(source, input->context, input->environment, arguments[1]);
		left = ir_elaboration_apply(source, source->as_computation, 1, &left);
		right = ir_elaboration_apply(source, source->as_computation, 1, &right);
		*result = ir_elaboration_apply(source, adapter->binary, 3, (const struct ir_term *[]){adapter->cbpv->bind, left, right});
		return *result ? 1 : -1;
	}
	return 0;
}

static int adapt(struct ir_elaboration_cbpv *adapter, const struct ir_term *operation, const struct ir_term *input, const struct ir_term **output)
{
	struct ir_elaboration *source = adapter->source;
	struct ir_cbpv *cbpv = adapter->cbpv->cbpv;
	const struct ir_term *proof_operation = NULL, *contents[3];
	struct ir_sequent sequent;
	if (!ir_inferred_view(source->inferred, input, NULL, &sequent)) return 0;
	if (operation == source->as_value) {
		if (ir_value_judgement(&sequent)) { *output = input; return 1; }
		if (sequent.kind == IR_COMPUTATION_TYPE) proof_operation = adapter->cbpv->u;
		else if (sequent.kind == IR_COMPUTATION) {
			if (ir_cbpv_view(cbpv, IR_CBPV_F, sequent.classifier, contents)) {
				if (!ir_cbpv_total_f(cbpv, sequent.classifier, NULL)) return -1;
				proof_operation = adapter->cbpv->extract;
			} else proof_operation = adapter->cbpv->thunk;
		}
	} else if (operation == source->as_type) {
		if (sequent.kind == IR_VALUE_TYPE || sequent.kind == IR_COMPUTATION_TYPE) { *output = input; return 1; }
		if (sequent.kind == IR_VALUE && ir_universe_level(sequent.classifier, NULL)) proof_operation = adapter->pi->value_type;
		else if (sequent.kind == IR_COMPUTATION) {
			*output = ir_elaboration_apply(source, source->as_type, 1,
				(const struct ir_term *[]){ir_elaboration_apply(source, source->as_value, 1, &input)}); return *output ? 1 : -1;
		}
	} else if (operation == source->as_computation) {
		if (sequent.kind == IR_COMPUTATION) { *output = input; return 1; }
		if (ir_value_judgement(&sequent)) proof_operation = adapter->cbpv->return_;
		else if (sequent.kind == IR_COMPUTATION_TYPE) {
			*output = ir_elaboration_apply(source, source->as_computation, 1,
				(const struct ir_term *[]){ir_elaboration_apply(source, source->as_value, 1, &input)}); return *output ? 1 : -1;
		}
	} else if (operation == source->as_domain) {
		if (sequent.kind == IR_VALUE_TYPE) { *output = input; return 1; }
		if (sequent.kind == IR_COMPUTATION_TYPE) proof_operation = adapter->cbpv->u;
		else {
			*output = ir_elaboration_apply(source, source->as_domain, 1,
				(const struct ir_term *[]){ir_elaboration_apply(source, source->as_type, 1, &input)}); return *output ? 1 : -1;
		}
	} else if (operation == source->as_term) {
		if (sequent.kind == IR_VALUE || sequent.kind == IR_COMPUTATION) { *output = input; return 1; }
		if (sequent.kind == IR_VALUE_TYPE) proof_operation = adapter->pi->type_value;
		else if (sequent.kind == IR_COMPUTATION_TYPE) {
			*output = ir_elaboration_apply(source, source->as_term, 1,
				(const struct ir_term *[]){ir_elaboration_apply(source, source->as_value, 1, &input)}); return *output ? 1 : -1;
		}
	}
	if (!proof_operation) return ir_elaboration_adapt(source, operation, input, output);
	*output = ir_elaboration_native(source, proof_operation, 1, &input); return *output ? 1 : -1;
}

static int action(void *state, struct ir_elaboration *source, const struct ir_elaboration_input *input,
	const struct ir_term *operand, const struct ir_term *type, const struct ir_term *boundary, const struct ir_term **out)
{
	struct ir_elaboration_cbpv *adapter = state;
	if (!adapter->actions || boundary == source->empty) return 0;
	struct ir_cbpv *cbpv = adapter->cbpv->cbpv;
	struct ir_sequent sequent; const struct ir_term *parts[3];
	if (!ir_inferred_view(source->inferred, operand, NULL, &sequent)) return -1;
	if (sequent.kind == IR_VALUE_TYPE && ir_cbpv_view(cbpv, IR_CBPV_U, sequent.subject, parts)) {
		const struct ir_term *inner = parts[0];
		if (!ir_cbpv_total_f(cbpv, inner, parts)) return 0;
		const struct ir_term *value = ir_elaboration_context(source, input->context, input->environment, parts[2]);
		value = ir_elaboration_apply(source, source->as_type, 1, &value);
		const struct ir_term *computation = ir_elaboration_context(source, input->context, input->environment, inner);
		computation = ir_elaboration_apply(source, source->as_type, 1, &computation);
		*out = ir_elaboration_apply(source, adapter->action_u, 4, (const struct ir_term *[]){operand, boundary,
			ir_elaboration_action(source, input->context, input->environment, value, boundary),
			ir_elaboration_action(source, input->context, input->environment, computation, boundary)});
		return *out ? 1 : -1;
	}
	if (sequent.kind == IR_VALUE && ir_cbpv_view(cbpv, IR_CBPV_THUNK, sequent.subject, parts)) {
		const struct ir_term *computation = ir_elaboration_context(source, input->context, input->environment, parts[0]);
		computation = ir_elaboration_apply(source, source->as_computation, 1, &computation);
		*out = ir_elaboration_apply(source, adapter->action_thunk, 4, (const struct ir_term *[]){operand, boundary,
			ir_elaboration_action(source, input->context, input->environment, type, boundary),
			ir_elaboration_action(source, input->context, input->environment, computation, boundary)});
		return *out ? 1 : -1;
	}
	int extraction = sequent.kind == IR_VALUE && ir_cbpv_view(cbpv, IR_CBPV_EXTRACT, sequent.subject, parts);
	int forcing = !extraction && sequent.kind == IR_COMPUTATION && ir_cbpv_view(cbpv, IR_CBPV_FORCE, sequent.subject, parts);
	if (extraction || forcing) {
		const struct ir_term *computation = ir_elaboration_context(source, input->context, input->environment, parts[0]);
		computation = ir_elaboration_apply(source, forcing ? source->as_value : source->as_computation, 1, &computation);
		*out = ir_elaboration_apply(source, forcing ? adapter->action_force : adapter->action_extract, 4, (const struct ir_term *[]){operand, boundary,
			ir_elaboration_action(source, input->context, input->environment, type, boundary),
			ir_elaboration_action(source, input->context, input->environment, computation, boundary)});
		return *out ? 1 : -1;
	}
	if (sequent.kind == IR_COMPUTATION_TYPE && ir_cbpv_view(adapter->cbpv->cbpv, IR_CBPV_F, sequent.subject, parts)) {
		if (!ir_cbpv_total_f(cbpv, sequent.subject, parts)) return 0;
		const struct ir_term *value = ir_elaboration_context(source, input->context, input->environment, parts[2]);
		value = ir_elaboration_apply(source, source->as_type, 1, &value);
		*out = ir_elaboration_apply(source, adapter->action_f, 3,
			(const struct ir_term *[]){operand, boundary, ir_elaboration_action(source, input->context, input->environment, value, boundary)});
		return *out ? 1 : -1;
	}
	if (sequent.kind != IR_COMPUTATION || !ir_cbpv_view(adapter->cbpv->cbpv, IR_CBPV_RETURN, sequent.subject, parts)) return 0;
	const struct ir_term *value = ir_elaboration_context(source, input->context, input->environment, parts[0]);
	value = ir_elaboration_apply(source, source->as_value, 1, &value);
	const struct ir_term *acted_value = ir_elaboration_action(source, input->context, input->environment, value, boundary);
	acted_value = ir_elaboration_apply(source, source->as_value, 1, &acted_value);
	*out = ir_elaboration_apply(source, adapter->action_return, 4, (const struct ir_term *[]){operand, boundary,
		ir_elaboration_action(source, input->context, input->environment, type, boundary), acted_value});
	return *out ? 1 : -1;
}

static int reduce(void *state, struct ir_graph *graph, const struct ir_term *term, struct ir_reduction *out)
{
	(void)graph;
	struct ir_elaboration_cbpv *adapter = state;
	struct ir_elaboration *source = adapter->source;
	struct ir_verifier *verifier = source->inferred->verifier;
	const struct ir_term *head, *arguments[7], *left_certificate, *right_certificate;
	struct ir_sequent left, right;
	if (ir_spine(term, 1, &head, arguments) && head == adapter->quote_ready) {
		if (!ir_inferred_view(source->inferred, arguments[0], NULL, &left)) { out->argument = 0; return 2; }
		if (left.kind == IR_COMPUTATION) {
			out->term = ir_elaboration_native(source, adapter->cbpv->thunk, 1, arguments);
			return out->term ? 1 : -2;
		}
		if (left.kind != IR_VALUE || !ir_cbpv_view(adapter->cbpv->cbpv, IR_CBPV_U, left.classifier, NULL)) return -1;
		out->term = arguments[0]; return 1;
	}
	if (ir_spine(term, 6, &head, arguments) && head == adapter->let_value) {
		if (arguments[5] != adapter->let_body && arguments[5] != adapter->let_hint_body) return -1;
		if (!ir_inferred_view(source->inferred, arguments[4], NULL, &left)) { out->argument = 4; return 2; }
		const struct ir_term *computation = arguments[4];
		if (left.kind != IR_COMPUTATION || !ir_cbpv_total_f(adapter->cbpv->cbpv, left.classifier, NULL)) {
			const struct ir_term *value = ir_elaboration_apply(source, source->as_value, 1, &computation);
			computation = value ? ir_elaboration_native(source, adapter->cbpv->return_, 1, &value) : NULL;
		}
		out->term = computation ? ir_elaboration_apply(source, adapter->let_ready, 6,
			(const struct ir_term *[]){arguments[0], arguments[1], arguments[2], arguments[3], computation, arguments[5]}) : NULL;
		return out->term ? 1 : -2;
	}
	if (ir_spine(term, 6, &head, arguments) && head == adapter->let_ready) {
		if (arguments[5] != adapter->let_body && arguments[5] != adapter->let_hint_body) return -1;
		if (!ir_inferred_view(source->inferred, arguments[4], NULL, &left)) { out->argument = 4; return 2; }
		const struct ir_term *parts[3];
		if (left.kind != IR_COMPUTATION || !ir_cbpv_total_f(adapter->cbpv->cbpv, left.classifier, parts)) return -1;
		const struct ir_term *domain = ir_elaboration_context(source, arguments[0], arguments[1], parts[2]);
		domain = domain ? ir_elaboration_apply(source, source->as_domain, 1, &domain) : NULL;
		out->term = domain ? ir_elaboration_apply(source, adapter->let_domain, 7,
			(const struct ir_term *[]){arguments[4], arguments[0], arguments[1], arguments[2], arguments[3], domain, arguments[5]}) : NULL;
		return out->term ? 1 : -2;
	}
	if (ir_spine(term, 7, &head, arguments) && head == adapter->let_domain) {
		if (arguments[6] != adapter->let_body && arguments[6] != adapter->let_hint_body) return -1;
		if (!ir_inferred_view(source->inferred, arguments[5], NULL, &left)) { out->argument = 5; return 2; }
		if (left.kind != IR_VALUE_TYPE) return -1;
		const struct ir_term *extended = ir_elaboration_native(source, verifier->proof_context_extend, 3,
			(const struct ir_term *[]){arguments[1], arguments[5], arguments[3]});
		if (arguments[6] == adapter->let_hint_body) {
			const struct ir_term *body = extended ? ir_elaboration_result_hint(source, extended, arguments[2], arguments[4]) : NULL;
			out->term = body ? ir_elaboration_apply(source, adapter->let_hint_body, 6,
				(const struct ir_term *[]){arguments[1], arguments[2], arguments[0], arguments[5], arguments[3], body}) : NULL;
		} else {
			const struct ir_term *body = extended ? ir_elaboration_context(source, extended, arguments[2], arguments[4]) : NULL;
			body = body ? ir_elaboration_apply(source, source->as_computation, 1, &body) : NULL;
			out->term = body ? ir_elaboration_apply(source, adapter->let_body, 4,
				(const struct ir_term *[]){arguments[0], arguments[5], arguments[3], body}) : NULL;
		}
		return out->term ? 1 : -2;
	}
	if (ir_spine(term, 2, &head, arguments) && head == adapter->let_hint_closed) {
		if (!ir_inferred_view(source->inferred, arguments[1], NULL, &right)) { out->argument = 1; return 2; }
		if (right.kind != IR_COMPUTATION_TYPE || arguments[0]->kind != IR_REFERENCE ||
			arguments[0]->as.reference->kind != IR_BINDER) return -1;
		int used = ir_free_occurs(right.subject, arguments[0]->as.reference);
		if (used) return used < 0 ? -2 : -1;
		out->term = arguments[1]; return 1;
	}
	if (ir_spine(term, 6, &head, arguments) && head == adapter->let_hint_body) {
		if (!ir_inferred_view(source->inferred, arguments[2], NULL, &left)) { out->argument = 2; return 2; }
		if (!ir_inferred_view(source->inferred, arguments[5], NULL, &right)) { out->argument = 5; return 2; }
		if (left.kind != IR_COMPUTATION || right.kind != IR_COMPUTATION_TYPE ||
			!ir_cbpv_total_f(adapter->cbpv->cbpv, left.classifier, NULL) ||
			arguments[4]->kind != IR_REFERENCE || arguments[4]->as.reference->kind != IR_BINDER) return -1;
		const struct ir_term *observed = ir_cbpv_apply(adapter->cbpv->cbpv, IR_CBPV_EXTRACT, 1, &left.subject);
		const struct ir_term *type = observed ? ir_substitute(graph, right.subject, 1,
			&(struct ir_binding){arguments[4]->as.reference, observed}) : NULL;
		type = type ? ir_elaboration_context(source, arguments[0], arguments[1], type) : NULL;
		out->term = type ? ir_elaboration_apply(source, source->as_type, 1, &type) : NULL;
		return out->term ? 1 : -2;
	}
	if (ir_spine(term, 4, &head, arguments) && head == adapter->let_body) {
		if (!ir_inferred_view(source->inferred, arguments[3], NULL, &left)) { out->argument = 3; return 2; }
		const struct ir_term *lambda = ir_elaboration_native(source, adapter->pi->lambda, 3,
			(const struct ir_term *[]){arguments[1], arguments[3], arguments[2]});
		out->term = lambda ? ir_elaboration_native(source, adapter->cbpv->bind, 2,
			(const struct ir_term *[]){arguments[0], lambda}) : NULL;
		return out->term ? 1 : -2;
	}
	if (ir_spine(term, 1, &head, arguments) && (head == source->as_value || head == source->as_type ||
		head == source->as_computation || head == source->as_term || head == source->as_domain)) {
		int result = adapt(adapter, head, arguments[0], &out->term);
		if (!result) { out->argument = 0; return 2; } return result;
	}
	if (ir_spine(term, 3, &head, arguments) && head == adapter->action_f) {
		const struct ir_term *proofs[3];
		for (size_t i = 0; i < 3; ++i)
			if (!ir_inferred_view(source->inferred, arguments[i], &proofs[i], NULL)) { out->argument = i; return 2; }
		const struct ir_term *proof = ir_proof(verifier, adapter->actions->f, 3, proofs);
		out->term = proof ? ir_elaboration_prove(source, proof) : NULL; return out->term ? 1 : -1;
	}
	if (ir_spine(term, 4, &head, arguments) && (head == adapter->action_return || head == adapter->action_extract ||
		head == adapter->action_u || head == adapter->action_thunk || head == adapter->action_force)) {
		const struct ir_term *proofs[4];
		for (size_t i = 0; i < 4; ++i)
			if (!ir_inferred_view(source->inferred, arguments[i], &proofs[i], NULL)) { out->argument = i; return 2; }
		const struct ir_term *operation = adapter->actions->return_;
		if (head == adapter->action_u) operation = adapter->actions->u;
		if (head == adapter->action_thunk) operation = adapter->actions->thunk;
		if (head == adapter->action_extract || head == adapter->action_force) {
			proofs[3] = ir_proof(verifier, source->conversion->proof_normalize, 1, &proofs[3]);
			proofs[3] = ir_proof(verifier, head == adapter->action_force ? adapter->cbpv->force : adapter->cbpv->extract, 1, &proofs[3]);
			operation = adapter->actions->boundaries->proof_witness;
		}
		const struct ir_term *proof = ir_proof(verifier, operation, 4, proofs);
		out->term = proof ? ir_elaboration_prove(source, proof) : NULL; return out->term ? 1 : -1;
	}
	if (ir_spine(term, 2, &head, arguments) && head == adapter->unary) {
		out->term = ir_elaboration_native(source, arguments[0], 1, &arguments[1]);
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 3, &head, arguments) && head == adapter->binary) {
		out->term = ir_elaboration_native(source, arguments[0], 2, &arguments[1]);
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 3, &head, arguments) && head == adapter->f_type) {
		out->term = ir_elaboration_native(source, adapter->cbpv->f, 3,
			(const struct ir_term *[]){arguments[2], arguments[0], arguments[1]});
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 4, &head, arguments) && head == source->assert) {
		const struct ir_term *context = ir_elaboration_prove(source, arguments[0]);
		const struct ir_term *left_task = ir_elaboration_context(source, context, arguments[1], arguments[2]);
		out->term = ir_elaboration_apply(source, adapter->assert_left, 4,
			(const struct ir_term *[]){context, arguments[1], arguments[3], ir_elaboration_apply(source, source->as_term, 1, &left_task)});
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 4, &head, arguments) && head == adapter->assert_left) {
		if (!ir_inferred_view(source->inferred, arguments[3], NULL, NULL)) { out->argument = 3; return 2; }
		const struct ir_term *right_task = ir_elaboration_context(source, arguments[0], arguments[1], arguments[2]);
		right_task = ir_elaboration_apply(source, source->as_type, 1, &right_task);
		out->term = ir_elaboration_apply(source, adapter->assert_right, 2, (const struct ir_term *[]){arguments[3], right_task});
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 2, &head, arguments) && head == adapter->assert_right) {
		if (!ir_inferred_view(source->inferred, arguments[1], &right_certificate, &right)) { out->argument = 1; return 2; }
		if (!ir_inferred_view(source->inferred, arguments[0], &left_certificate, &left)) return -1;
		const struct ir_term *expected = arguments[1];
		if (left.kind == IR_COMPUTATION && right.kind == IR_VALUE_TYPE) {
			const struct ir_term *proof = ir_proof(verifier, adapter->cbpv->f, 3,
				(const struct ir_term *[]){right_certificate, adapter->cbpv->cbpv->total, adapter->cbpv->cbpv->empty_effects});
			expected = ir_elaboration_prove(source, proof);
		} else if (left.kind == IR_VALUE && right.kind == IR_COMPUTATION_TYPE) expected = unary(adapter, adapter->cbpv->u, expected);
		else if ((left.kind == IR_VALUE && right.kind != IR_VALUE_TYPE) ||
			(left.kind == IR_COMPUTATION && right.kind != IR_COMPUTATION_TYPE)) return -1;
		out->term = ir_elaboration_apply(source, adapter->assert_expected, 2, (const struct ir_term *[]){arguments[0], expected});
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 2, &head, arguments) && head == adapter->assert_expected) {
		if (!ir_inferred_view(source->inferred, arguments[1], &right_certificate, &right)) { out->argument = 1; return 2; }
		if (!ir_inferred_view(source->inferred, arguments[0], &left_certificate, &left) || !ir_same_context(&left, &right)) return -1;
		const struct ir_term *claim = ir_proof(verifier, source->conversion->proof_convert, 2,
			(const struct ir_term *[]){left_certificate, right_certificate});
		out->term = claim ? ir_elaboration_prove(source, claim) : NULL; return out->term ? 1 : -1;
	}
	return 0;
}

int ir_elaboration_cbpv_init(struct ir_elaboration_cbpv *adapter, struct ir_elaboration *source, struct ir_cbpv_verifier *cbpv, struct ir_pi_verifier *pi)
{
	*adapter = (struct ir_elaboration_cbpv){.source = source, .cbpv = cbpv, .pi = pi};
	source->as_value = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_AS_VALUE);
	source->as_type = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_AS_TYPE);
	source->as_computation = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_AS_COMPUTATION);
	source->as_term = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_AS_TERM);
	source->as_domain = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_AS_DOMAIN);
	source->assert = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_ASSERT);
	adapter->unary = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_UNARY);
	adapter->binary = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_BINARY);
	adapter->f_type = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_F_TYPE);
	adapter->source_quote = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_SOURCE_QUOTE);
	adapter->quote_ready = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_QUOTE_READY);
	adapter->source_let = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_SOURCE_LET);
	adapter->let_value = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_LET_VALUE);
	adapter->let_ready = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_LET_READY);
	adapter->let_domain = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_LET_DOMAIN);
	adapter->let_body = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_LET_BODY);
	adapter->let_hint_body = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_LET_HINT_BODY);
	adapter->let_hint_closed = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_LET_HINT_CLOSED);
	adapter->assert_left = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_ASSERT_LEFT);
	adapter->assert_right = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_ASSERT_RIGHT);
	adapter->assert_expected = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_ASSERT_EXPECTED);
	return adapter->source_quote && adapter->quote_ready && adapter->source_let && adapter->let_value && adapter->let_ready && adapter->let_domain && adapter->let_body &&
		adapter->let_hint_body && adapter->let_hint_closed &&
		source->as_value && source->as_type && source->as_computation && source->as_term && source->as_domain && source->assert &&
		adapter->unary && adapter->binary && adapter->f_type && adapter->assert_left && adapter->assert_right && adapter->assert_expected &&
		ir_elaboration_owner(source, (struct ir_elaboration_owner){.owner = ir_stage_owner(IR_STAGE_DOMAIN_CBPV), .state = adapter, .synthesize = synthesize, .code_inputs = code_inputs, .hint = hint, .check = check, .check_first = check_first}) &&
		ir_elaboration_owner(source, (struct ir_elaboration_owner){.owner = cbpv->cbpv->forms[IR_CBPV_F]->as.reference->owner, .state = adapter, .synthesize = synthesize, .apply = eliminate, .action = action, .hint = hint, .hint_apply = hint_apply, .check = check, .check_first = check_first}) &&
		ir_elaboration_owner(source, (struct ir_elaboration_owner){.owner = cbpv->cbpv->forms[IR_CBPV_FORCE]->as.reference->owner, .state = adapter, .synthesize = synthesize, .action = action, .hint = hint, .check = check, .check_first = check_first});
}

int ir_elaboration_cbpv_actions(struct ir_elaboration_cbpv *adapter, struct ir_cbpv_hott *actions)
{
	if (adapter->actions || actions->cbpv != adapter->cbpv) return 0;
	adapter->actions = actions;
	adapter->action_f = ir_stage_symbol(adapter->source->inferred->verifier->language, IR_STAGE_F_ACTION);
	adapter->action_return = ir_stage_symbol(adapter->source->inferred->verifier->language, IR_STAGE_RETURN_ACTION);
	adapter->action_extract = ir_stage_symbol(adapter->source->inferred->verifier->language, IR_STAGE_EXTRACT_ACTION);
	adapter->action_u = ir_stage_symbol(adapter->source->inferred->verifier->language, IR_STAGE_U_ACTION);
	adapter->action_thunk = ir_stage_symbol(adapter->source->inferred->verifier->language, IR_STAGE_THUNK_ACTION);
	adapter->action_force = ir_stage_symbol(adapter->source->inferred->verifier->language, IR_STAGE_FORCE_ACTION);
	return adapter->action_f && adapter->action_return && adapter->action_extract && adapter->action_u && adapter->action_thunk && adapter->action_force;
}

struct ir_rule ir_elaboration_cbpv_rule(struct ir_elaboration_cbpv *adapter) { return (struct ir_rule){ir_stage_owner(IR_STAGE_DOMAIN_CBPV), adapter, reduce}; }
