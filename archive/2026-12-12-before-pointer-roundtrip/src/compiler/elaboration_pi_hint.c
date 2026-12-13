#include "elaboration_pi.h"

struct function_scope {
	const struct ir_term *operation, *body, *domain;
	const struct ir_object *binder;
};

static int select_function(void *state, const struct ir_proof_rule *rule, const struct ir_term *const *arguments)
{
	struct function_scope *query = state;
	if (rule->operation != query->operation || !ir_reference_is(arguments[2], query->binder)) return 0;
	query->domain = arguments[0]; query->body = arguments[1]; return 1;
}

static int find_scope(struct ir_elaboration *source, const struct ir_term *operation,
	const struct ir_term *probe, const struct ir_object *binder, struct function_scope *query)
{
	*query = (struct function_scope){.operation = operation, .binder = binder};
	const struct ir_term *certificate = ir_inferred_claim(source->inferred, probe), *found;
	return certificate ? ir_proof_find(source->inferred->verifier, certificate, select_function, query, &found) : -1;
}

int ir_elaboration_pi_scope(struct ir_elaboration *source, struct ir_pi_verifier *pi,
	const struct ir_term *probe, const struct ir_object *binder,
	const struct ir_term **context, const struct ir_term **domain)
{
	struct function_scope query;
	int result = find_scope(source, pi->lambda, probe, binder, &query);
	if (result != 1) return result;
	const struct ir_term *body = ir_elaboration_prove_exact(source, query.body);
	*context = body ? ir_elaboration_native(source, source->inferred->verifier->proof_context_of, 1, &body) : NULL;
	if (domain) *domain = ir_elaboration_prove_exact(source, query.domain);
	return *context && (!domain || *domain) ? 1 : -1;
}

int ir_elaboration_pi_codomain(struct ir_elaboration *source, struct ir_pi_verifier *pi,
	const struct ir_term *expected, const struct ir_object *binder, const struct ir_term **out)
{
	*out = NULL;
	struct function_scope query;
	int result = find_scope(source, pi->pi_type, expected, binder, &query);
	if (result != 1) return result;
	struct ir_verifier *verifier = source->inferred->verifier;
	struct ir_sequent target, claimed;
	const struct ir_term *domain, *body;
	if (!ir_inferred_view(source->inferred, expected, NULL, &target) || target.kind != IR_COMPUTATION_TYPE ||
		!ir_pi_view(pi->pi, target.subject, &domain, NULL, &body) ||
		!ir_inferred_claim_view(source->inferred, query.body, &claimed) ||
		claimed.kind != IR_COMPUTATION_TYPE) return 0;
	const struct ir_term *context = ir_context_extend(verifier, target.context, domain, binder);
	if (!context) return -1;
	int same = ir_alpha_equal(context, claimed.context);
	if (same == 1) same = ir_alpha_equal(body, claimed.subject);
	if (same != 1) return same;
	/* Descriptive evidence only. The complete original producer remains in
	 * the native certificate; no displayed premise becomes a trusted cache. */
	const struct ir_term *producer = ir_inferred_claim(source->inferred, expected);
	const struct ir_term *certificate = producer ? ir_proof(verifier, verifier->proof_require, 2,
		(const struct ir_term *[]){producer, query.body}) : NULL;
	*out = certificate ? ir_inferred_term(source->inferred, certificate, &claimed) : NULL;
	return *out ? 1 : -1;
}

int ir_elaboration_pi_hint_apply(void *state, struct ir_elaboration *source,
	const struct ir_elaboration_input *input, const struct ir_term *function, const struct ir_term **out)
{
	struct ir_elaboration_pi *adapter = state;
	struct ir_sequent checked;
	const struct ir_object *binder;
	const struct ir_term *body;
	if (!ir_inferred_view(source->inferred, function, NULL, &checked) || checked.kind != IR_COMPUTATION_TYPE ||
		!ir_pi_view(adapter->pi->pi, checked.subject, NULL, &binder, &body)) return -1;
	int used = ir_free_occurs(body, binder);
	if (used) return used < 0 ? -2 : -1;
	const struct ir_term *formed = ir_elaboration_context(source, input->context, input->environment, body);
	*out = formed ? ir_elaboration_apply(source, source->as_type, 1, &formed) : NULL;
	return *out ? 1 : -2;
}

int ir_elaboration_pi_hint(void *state, struct ir_elaboration *source,
	const struct ir_elaboration_input *input, const struct ir_term **out)
{
	struct ir_elaboration_pi *adapter = state;
	const struct ir_term *domain, *body;
	const struct ir_object *binder;
	if (!ir_typed_lambda_view(adapter->pi->pi, input->term, &domain, &binder, &body)) return 0;
	const struct ir_term *probe = ir_typed_lambda(adapter->pi->pi, domain, binder, ir_universe(adapter->pi->pi, "0"));
	probe = probe ? ir_elaboration_context(source, input->context, input->environment, probe) : NULL;
	probe = probe ? ir_elaboration_apply(source, source->as_computation, 1, &probe) : NULL;
	*out = probe ? ir_elaboration_apply(source, adapter->hint_lambda, 4,
		(const struct ir_term *[]){input->context, input->environment, input->term, probe}) : NULL;
	return *out ? 2 : -2;
}

int ir_elaboration_pi_hint_reduce(struct ir_elaboration_pi *adapter, struct ir_graph *graph,
	const struct ir_term *term, struct ir_reduction *out)
{
	struct ir_elaboration *source = adapter->source;
	const struct ir_term *head, *a[4];
	struct ir_sequent probe, result;
	if (ir_spine(term, 4, &head, a) && head == adapter->hint_lambda) {
		if (!ir_inferred_view(source->inferred, a[3], NULL, &probe)) { out->argument = 3; return 2; }
		const struct ir_object *original, *binder;
		const struct ir_term *body, *context, *domain;
		if (probe.kind != IR_COMPUTATION || !ir_pi_view(adapter->pi->pi, probe.classifier, NULL, &binder, NULL) ||
			!ir_typed_lambda_view(adapter->pi->pi, a[2], NULL, &original, &body)) return -1;
		int status = ir_elaboration_pi_scope(source, adapter->pi, a[3], binder, &context, &domain);
		if (status != 1) return status < 0 ? -2 : -1;
		const struct ir_term *variable = ir_reference(graph, binder);
		body = variable ? ir_substitute(graph, body, 1, &(struct ir_binding){original, variable}) : NULL;
		const struct ir_term *child = body ? ir_elaboration_result_hint(source, context, a[1], body) : NULL;
		out->term = child ? ir_elaboration_apply(source, adapter->hint_lambda_body, 3,
			(const struct ir_term *[]){domain, variable, child}) : NULL;
		return out->term ? 1 : -2;
	}
	if (ir_spine(term, 3, &head, a) && head == adapter->hint_lambda_body) {
		if (!ir_inferred_view(source->inferred, a[2], NULL, &result)) { out->argument = 2; return 2; }
		if (result.kind != IR_COMPUTATION_TYPE) return -1;
		out->term = ir_elaboration_native(source, adapter->pi->pi_type, 3,
			(const struct ir_term *[]){a[0], a[2], a[1]});
		return out->term ? 1 : -2;
	}
	return 0;
}
