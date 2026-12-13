#include "elaboration_pi_action.h"
#include "stage_symbols.h"


static const struct ir_term *proof(struct ir_elaboration_pi_action *adapter, const struct ir_term *operation,
	size_t count, const struct ir_term *const *arguments)
{
	return ir_proof(adapter->pi->source->inferred->verifier, operation, count, arguments);
}

static const struct ir_term *variable(struct ir_elaboration_pi_action *adapter, const struct ir_term *context, const struct ir_term *name)
{
	return proof(adapter, adapter->pi->source->inferred->verifier->proof_variable, 2, (const struct ir_term *[]){context, name});
}

int ir_elaboration_pi_act(void *state, struct ir_elaboration *source, const struct ir_elaboration_input *input,
	const struct ir_term *operand, const struct ir_term *type, const struct ir_term *boundary, const struct ir_term **out)
{
	struct ir_elaboration_pi *pi = state;
	struct ir_elaboration_pi_action *adapter = pi->actions;
	if (!adapter) return 0;
	struct ir_sequent sequent;
	if (!ir_inferred_view(source->inferred, operand, NULL, &sequent)) return -1;
	/* Canonical CF reflexivity is already derived by the native HOTT rule.
	 * This planner supplies only genuinely selected-boundary structure. */
	if (boundary == source->empty) return 0;
	const struct ir_term *domain;
	int is_pi = sequent.kind == IR_COMPUTATION_TYPE && ir_pi_view(pi->pi->pi, sequent.subject, &domain, NULL, NULL);
	int is_lambda = sequent.kind == IR_COMPUTATION && ir_typed_lambda_view(pi->pi->pi, sequent.subject, &domain, NULL, NULL);
	if (is_pi || is_lambda) {
		const struct ir_term *formed = ir_elaboration_context(source, input->context, input->environment, domain);
		formed = ir_elaboration_apply(source, source->as_domain, 1, &formed);
		*out = ir_elaboration_apply(source, adapter->frame, 7, (const struct ir_term *[]){input->context, input->environment,
			operand, type, boundary, formed, ir_elaboration_action(source, input->context, input->environment, formed, boundary)});
		return *out ? 1 : -1;
	}
	if (sequent.kind != IR_COMPUTATION || sequent.subject->kind != IR_APPLICATION) return 0;
	const struct ir_term *function = ir_elaboration_context(source, input->context, input->environment, sequent.subject->as.application.function);
	const struct ir_term *argument = ir_elaboration_context(source, input->context, input->environment, sequent.subject->as.application.argument);
	function = ir_elaboration_apply(source, source->as_computation, 1, &function);
	argument = ir_elaboration_apply(source, source->as_value, 1, &argument);
	*out = ir_elaboration_apply(source, adapter->application, 7, (const struct ir_term *[]){input->context, input->environment,
		operand, type, boundary, function, argument});
	return *out ? 1 : -1;
}

static int reduce(void *state, struct ir_graph *graph, const struct ir_term *term, struct ir_reduction *out)
{
	struct ir_elaboration_pi_action *adapter = state;
	struct ir_elaboration *source = adapter->pi->source;
	struct ir_verifier *verifier = source->inferred->verifier;
	struct ir_hott_boundaries *boundaries = adapter->families->boundaries;
	const struct ir_term *head, *arguments[7], *certificates[7];
	struct ir_sequent sequent;
	if (ir_spine(term, 7, &head, arguments) && head == adapter->frame) {
		if (!ir_inferred_view(source->inferred, arguments[5], &certificates[5], NULL)) { out->argument = 5; return 2; }
		if (!ir_inferred_view(source->inferred, arguments[6], &certificates[6], NULL)) { out->argument = 6; return 2; }
		if (!ir_inferred_view(source->inferred, arguments[0], &certificates[0], NULL) ||
			!ir_inferred_view(source->inferred, arguments[2], NULL, &sequent) ||
			!ir_inferred_view(source->inferred, arguments[4], &certificates[4], NULL)) return -1;
		const struct ir_term *body; const struct ir_object *binder;
		int is_pi = sequent.kind == IR_COMPUTATION_TYPE;
		if (!(is_pi ? ir_pi_view(adapter->pi->pi->pi, sequent.subject, NULL, &binder, &body)
			: ir_typed_lambda_view(adapter->pi->pi->pi, sequent.subject, NULL, &binder, &body))) return -1;
		const struct ir_term *names[3];
		for (size_t i = 0; i < 3; ++i) {
			const struct ir_object *fresh = ir_object_create(graph, IR_BINDER, NULL, NULL);
			names[i] = fresh ? ir_reference(graph, fresh) : NULL;
			if (!names[i]) return -1;
		}
		const struct ir_term *source_context = proof(adapter, verifier->proof_context_extend, 3,
			(const struct ir_term *[]){certificates[0], certificates[5], ir_reference(graph, binder)});
		const struct ir_term *destination = proof(adapter, verifier->proof_context_of, 1, &certificates[4]);
		const struct ir_term *domains[2];
		for (size_t i = 0; i < 2; ++i) {
			const struct ir_term *map = proof(adapter, i ? boundaries->proof_right : boundaries->proof_left, 1, &certificates[4]);
			domains[i] = proof(adapter, boundaries->maps->proof_substitute, 2, (const struct ir_term *[]){certificates[5], map});
		}
		const struct ir_term *first = proof(adapter, verifier->proof_context_extend, 3, (const struct ir_term *[]){destination, domains[0], names[0]});
		const struct ir_term *second_domain = proof(adapter, verifier->proof_weaken, 2, (const struct ir_term *[]){domains[1], first});
		const struct ir_term *second = proof(adapter, verifier->proof_context_extend, 3, (const struct ir_term *[]){first, second_domain, names[1]});
		const struct ir_term *relation = proof(adapter, verifier->proof_weaken, 2, (const struct ir_term *[]){certificates[6], second});
		const struct ir_term *instance = proof(adapter, boundaries->hott->instance, 3,
			(const struct ir_term *[]){relation, variable(adapter, second, names[0]), variable(adapter, second, names[1])});
		const struct ir_term *frame = proof(adapter, verifier->proof_context_extend, 3, (const struct ir_term *[]){second, instance, names[2]});
		const struct ir_term *prefix = proof(adapter, verifier->proof_weaken, 2, (const struct ir_term *[]){certificates[4], frame});
		const struct ir_term *maps[2];
		for (size_t i = 0; i < 2; ++i) {
			const struct ir_term *map = proof(adapter, i ? boundaries->proof_right : boundaries->proof_left, 1, &prefix);
			maps[i] = proof(adapter, boundaries->maps->proof_extend, 3, (const struct ir_term *[]){map, source_context, variable(adapter, frame, names[i])});
		}
		relation = proof(adapter, verifier->proof_weaken, 2, (const struct ir_term *[]){certificates[6], frame});
		const struct ir_term *extended = proof(adapter, boundaries->proof_extend, 5,
			(const struct ir_term *[]){prefix, maps[0], maps[1], relation, variable(adapter, frame, names[2])});
		const struct ir_term *child_boundary = ir_elaboration_prove(source, extended), *context = ir_elaboration_prove(source, source_context);
		const struct ir_term *child = ir_elaboration_context(source, context, arguments[1], body);
		child = ir_elaboration_apply(source, is_pi ? source->as_type : source->as_computation, 1, &child);
		const struct ir_term *acted = ir_elaboration_action(source, context, arguments[1], child, child_boundary);
		const struct ir_term *family = is_pi ? arguments[6] : ir_elaboration_action(source, arguments[0], arguments[1], arguments[3], arguments[4]);
		out->term = ir_elaboration_apply(source, is_pi ? adapter->pi_finish : adapter->lambda_finish, 5,
			(const struct ir_term *[]){arguments[2], arguments[4], family, child_boundary, acted});
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 7, &head, arguments) && head == adapter->application) {
		if (!ir_inferred_view(source->inferred, arguments[5], NULL, NULL)) { out->argument = 5; return 2; }
		if (!ir_inferred_view(source->inferred, arguments[6], &certificates[6], NULL)) { out->argument = 6; return 2; }
		if (!ir_inferred_view(source->inferred, arguments[4], &certificates[4], NULL)) return -1;
		const struct ir_term *endpoints[2];
		for (size_t i = 0; i < 2; ++i) {
			const struct ir_term *map = proof(adapter, i ? boundaries->proof_right : boundaries->proof_left, 1, &certificates[4]);
			endpoints[i] = ir_elaboration_prove(source, proof(adapter, boundaries->maps->proof_substitute, 2, (const struct ir_term *[]){certificates[6], map}));
		}
		const struct ir_term *function = ir_elaboration_action(source, arguments[0], arguments[1], arguments[5], arguments[4]);
		const struct ir_term *argument = ir_elaboration_action(source, arguments[0], arguments[1], arguments[6], arguments[4]);
		argument = ir_elaboration_apply(source, source->as_value, 1, &argument);
		const struct ir_term *candidate = ir_elaboration_apply(source, adapter->apply, 4, (const struct ir_term *[]){function, endpoints[0], endpoints[1], argument});
		out->term = ir_elaboration_apply(source, adapter->witness, 4, (const struct ir_term *[]){arguments[2], arguments[4],
			ir_elaboration_action(source, arguments[0], arguments[1], arguments[3], arguments[4]), candidate});
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 4, &head, arguments) && (head == adapter->apply || head == adapter->witness)) {
		for (size_t i = 0; i < 4; ++i)
			if (!ir_inferred_view(source->inferred, arguments[i], &certificates[i], NULL)) { out->argument = i; return 2; }
		const struct ir_term *certificate;
		if (head == adapter->witness) certificate = proof(adapter, boundaries->proof_witness, 4, certificates);
		else {
			certificate = certificates[0];
			for (size_t i = 1; certificate && i < 4; ++i) certificate = proof(adapter, adapter->pi->pi->application, 2, (const struct ir_term *[]){certificate, certificates[i]});
		}
		out->term = certificate ? ir_elaboration_prove(source, certificate) : NULL; return out->term ? 1 : -1;
	}
	if (ir_spine(term, 5, &head, arguments) && (head == adapter->pi_finish || head == adapter->lambda_finish)) {
		for (size_t i = 0; i < 5; ++i)
			if (!ir_inferred_view(source->inferred, arguments[i], &certificates[i], NULL)) { out->argument = i; return 2; }
		const struct ir_term *certificate = proof(adapter, head == adapter->pi_finish ? adapter->families->scoped : adapter->families->lambda, 5, certificates);
		out->term = certificate ? ir_elaboration_prove(source, certificate) : NULL; return out->term ? 1 : -1;
	}
	return 0;
}

int ir_elaboration_pi_action_init(struct ir_elaboration_pi_action *adapter, struct ir_elaboration_pi *pi,
	struct ir_pi_families *families)
{
	if (pi->actions || families->boundaries->hott->verifier != pi->source->inferred->verifier || families->pi != pi->pi->pi) return 0;
	*adapter = (struct ir_elaboration_pi_action){.pi = pi, .families = families}; pi->actions = adapter;
	struct ir_elaboration *source = pi->source;
	adapter->frame = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_PI_ACTION_FRAME);
	adapter->pi_finish = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_PI_ACTION_FINISH);
	adapter->lambda_finish = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_LAMBDA_ACTION_FINISH);
	adapter->application = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_APPLICATION_ACTION);
	adapter->apply = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_ACTION_APPLY);
	adapter->witness = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_ACTION_WITNESS);
	return adapter->frame && adapter->pi_finish && adapter->lambda_finish && adapter->application && adapter->apply && adapter->witness;
}

struct ir_rule ir_elaboration_pi_action_rule(struct ir_elaboration_pi_action *adapter) { return (struct ir_rule){ir_stage_owner(IR_STAGE_DOMAIN_PI_ACTION), adapter, reduce}; }
