#include "elaboration_pi.h"
#include "stage_symbols.h"
#include "elaboration_pi_action.h"
#include "elaboration_application.h"
#include "memory.h"
#include "store.h"

#include <stdlib.h>

static int code_inputs(void *state, const struct ir_proof_rule *rule, uint64_t *code, uint64_t *calls)
{
	struct ir_pi_verifier *pi = ((struct ir_elaboration_pi *)state)->pi;
	const struct ir_term *op = rule->operation;
	*calls = 0;
	if (op == pi->lambda) *code = 2;
	else if (op == pi->application) { *code = 3; *calls = 1; }
	else if (op == pi->value_type || op == pi->type_value) *code = 1;
	else return 0;
	return 1;
}

struct abstract_domains {
	const struct ir_term *operation;
	const struct ir_object *binder;
	const struct ir_term **proofs;
	size_t count, capacity;
};

static int abstract_domain_candidate(void *state, const struct ir_proof_rule *rule,
	const struct ir_term *const *arguments)
{
	struct abstract_domains *query = state;
	if (rule->operation != query->operation || arguments[2]->kind != IR_REFERENCE ||
		arguments[2]->as.reference != query->binder) return 0;
	for (size_t i = 0; i < query->count; ++i) if (query->proofs[i] == arguments[1]) return 0;
	if (!ir_reserve((void **)&query->proofs, &query->capacity, query->count + 1, sizeof(*query->proofs))) return -1;
	query->proofs[query->count++] = arguments[1];
	return 0;
}

static int abstract_computation(struct ir_elaboration_pi *adapter, const struct ir_term *term, struct ir_reduction *out)
{
	struct ir_elaboration *source = adapter->source;
	struct ir_verifier *verifier = source->inferred->verifier;
	const struct ir_term *head, *arguments[4];
	int domain = ir_spine(term, 4, &head, arguments) && head == adapter->abstract_domain;
	if (!domain && (!ir_spine(term, 3, &head, arguments) || head != source->abstract_computation)) return 0;
	struct ir_sequent body, type;
	if (!ir_inferred_view(source->inferred, arguments[0], NULL, &body)) { out->argument = 0; return 2; }
	if (!ir_inferred_view(source->inferred, arguments[1], NULL, &type)) { out->argument = 1; return 2; }
	if (body.kind != IR_COMPUTATION || type.kind != IR_COMPUTATION_TYPE || !ir_same_context(&body, &type)) return -1;
	int same = ir_alpha_equal(body.classifier, type.subject);
	if (same != 1) return same < 0 ? -2 : -1;
	if (body.context == verifier->empty_context) {
		out->term = ir_elaboration_apply(source, arguments[2], 2, arguments);
		return out->term ? 1 : -2;
	}
	const struct ir_object *binder;
	if (!ir_context_view(verifier, body.context, NULL, NULL, &binder)) return -1;
	const struct ir_term *variable = ir_reference(verifier->language->graph, binder);
	if (!variable) return -2;
	if (domain) {
		if (!ir_inferred_view(source->inferred, arguments[3], NULL, NULL)) { out->argument = 3; return 2; }
		const struct ir_term *closed = ir_elaboration_native(source, adapter->pi->lambda, 3,
			(const struct ir_term *[]){arguments[3], arguments[0], variable});
		const struct ir_term *formed = ir_elaboration_native(source, adapter->pi->pi_type, 3,
			(const struct ir_term *[]){arguments[3], arguments[1], variable});
		out->term = closed && formed ? ir_elaboration_abstract_computation(source, closed, formed, arguments[2]) : NULL;
		return out->term ? 1 : -2;
	}
	struct abstract_domains query = {.operation = verifier->proof_context_extend, .binder = binder};
	const struct ir_term *claim = ir_inferred_claim(source->inferred, arguments[0]), *found;
	int status = claim ? ir_proof_find(verifier, claim, abstract_domain_candidate, &query, &found) : -1;
	const struct ir_term *request = NULL;
	if (status >= 0) for (size_t i = query.count; i; --i) {
		/* Native Lambda/Pi check the proposed domain against the actual body
		 * context. A blocked or faulty dependency never selects another one. */
		const struct ir_term *proposed = ir_elaboration_prove_exact(source, query.proofs[i - 1]);
		const struct ir_term *candidate = proposed ? ir_elaboration_apply(source, adapter->abstract_domain, 4,
			(const struct ir_term *[]){arguments[0], arguments[1], arguments[2], proposed}) : NULL;
		if (!candidate) { status = -1; break; }
		request = request ? ir_elaboration_apply(source, source->attempt, 2,
			(const struct ir_term *[]){candidate, request}) : candidate;
		if (!request) { status = -1; break; }
	}
	free(query.proofs);
	if (status < 0) return -2;
	out->term = request;
	return request ? 1 : -1;
}

/* Build an ordinary source lambda over the target computation Pi spine.
 * The argument was already synthesized; this adapts CBPV boundaries rather
 * than treating distinct function classifiers as definitionally equal. */
static const struct ir_term *phase_argument(struct ir_elaboration_pi *adapter,
	const struct ir_term *argument, const struct ir_term *target)
{
	struct ir_elaboration *source = adapter->source;
	struct ir_graph *graph = source->inferred->verifier->language->graph;
	const struct ir_term *body;
	if (!ir_cbpv_view(adapter->cbpv->cbpv, IR_CBPV_U, target, &body)) return NULL;
	struct ir_pi_parameter *fields = NULL;
	size_t count = 0, capacity = 0;
	const struct ir_term *term = argument, *domain, *tail;
	const struct ir_object *old;
	while (ir_pi_view(adapter->pi->pi, body, &domain, &old, &tail)) {
		const struct ir_object *fresh = ir_object_create(graph, IR_BINDER, old->owner, old->payload);
		const struct ir_term *key = fresh ? ir_reference(graph, fresh) : NULL;
		if (!key || !ir_reserve((void **)&fields, &capacity, count + 1, sizeof(*fields))) { term = NULL; break; }
		fields[count++] = (struct ir_pi_parameter){domain, fresh};
		body = ir_substitute(graph, tail, 1, &(struct ir_binding){old, key});
		term = ir_application(graph, term, key);
		if (!body || !term) { term = NULL; break; }
	}
	if (!count) term = NULL;
	term = ir_pi_parameters(adapter->pi->pi, 1, count, fields, term);
	free(fields); return term;
}

static int eliminate(void *state, struct ir_elaboration *source, const struct ir_elaboration_input *input,
	const struct ir_term *function, const struct ir_term **result)
{
	struct ir_elaboration_pi *adapter = state;
	struct ir_sequent sequent;
	if (!ir_inferred_view(source->inferred, function, NULL, &sequent) || sequent.kind != IR_COMPUTATION ||
		!ir_pi_view(adapter->pi->pi, sequent.classifier, NULL, NULL, NULL)) return 0;
	const struct ir_term *argument = ir_elaboration_context(source, input->context, input->environment, input->term);
	argument = ir_elaboration_apply(source, source->as_value, 1, &argument);
	const struct ir_term *primary = ir_elaboration_apply(source, adapter->application, 2,
		(const struct ir_term *[]){function, argument});
	const struct ir_term *domain;
	if (!ir_pi_view(adapter->pi->pi, sequent.classifier, &domain, NULL, NULL)) return -1;
	const struct ir_term *expected = ir_elaboration_context(source, input->context, input->environment, domain);
	expected = expected ? ir_elaboration_apply(source, source->as_domain, 1, &expected) : NULL;
	argument = expected ? ir_elaboration_check(source, input->context, input->environment, input->term, expected) : NULL;
	const struct ir_term *fallback = argument ? ir_elaboration_apply(source, adapter->application, 2,
		(const struct ir_term *[]){function, argument}) : NULL;
	int first = ir_elaboration_check_first(source, input->term);
	if (first < 0) return -2;
	*result = primary && fallback ? ir_elaboration_apply(source, source->attempt, 2,
		(const struct ir_term *[]){first ? fallback : primary, first ? primary : fallback}) : NULL;
	return *result ? 1 : -1;
}

static int check_first(void *state, struct ir_elaboration *source,
	const struct ir_term *term, const struct ir_term **child)
{
	(void)source; (void)child;
	struct ir_elaboration_pi *adapter = state;
	return ir_typed_lambda_view(adapter->pi->pi, term, NULL, NULL, NULL);
}

static int check(void *state, struct ir_elaboration *source, const struct ir_elaboration_input *input,
	const struct ir_term *expected, const struct ir_term **out)
{
	struct ir_elaboration_pi *adapter = state;
	struct ir_sequent target;
	const struct ir_term *annotation, *body, *codomain;
	const struct ir_object *original, *formal;
	if (!ir_typed_lambda_view(adapter->pi->pi, input->term, &annotation, &original, &body) ||
		!ir_inferred_view(source->inferred, expected, NULL, &target) || target.kind != IR_COMPUTATION_TYPE ||
		!ir_pi_view(adapter->pi->pi, target.subject, NULL, &formal, &codomain)) return 0;
	struct ir_graph *graph = source->inferred->verifier->language->graph;
	const struct ir_term *known = NULL;
	int capture = original == formal ? 0 : ir_free_occurs(body, formal);
	if (capture < 0) return -2;
	int reuse = capture ? 0 : ir_elaboration_pi_codomain(source, adapter->pi, expected, formal, &known);
	if (reuse < 0) return -2;
	const struct ir_object *fresh = reuse ? formal : ir_object_create(graph, IR_BINDER, original->owner, original->payload);
	const struct ir_term *key = fresh ? ir_reference(graph, fresh) : NULL;
	body = key ? ir_substitute(graph, body, 1, &(struct ir_binding){original, key}) : NULL;
	codomain = reuse ? known : key ? ir_substitute(graph, codomain, 1, &(struct ir_binding){formal, key}) : NULL;
	const struct ir_term *domain = ir_elaboration_context(source, input->context, input->environment, annotation);
	domain = domain ? ir_elaboration_apply(source, source->as_domain, 1, &domain) : NULL;
	*out = body && codomain && domain ? ir_elaboration_apply(source, adapter->check_domain, 6,
		(const struct ir_term *[]){input->context, input->environment, key, body, codomain, domain}) : NULL;
	return *out ? 3 : -2;
}

static int synthesize(void *state, struct ir_elaboration *source, const struct ir_elaboration_input *input, const struct ir_term **result)
{
	struct ir_elaboration_pi *adapter = state;
	struct ir_pi *pi = adapter->pi->pi;
	struct ir_verifier *verifier = source->inferred->verifier;
	struct ir_graph *graph = verifier->language->graph;
	if (!ir_inferred_view(source->inferred, input->context, NULL, NULL)) return -1;
	if (ir_universe_level(input->term, NULL)) {
		*result = ir_elaboration_native(source, adapter->pi->universe, 2,
			(const struct ir_term *[]){input->context, input->term});
		return *result ? 1 : -1;
	}
	const struct ir_term *domain, *body;
	const struct ir_object *original;
	int is_pi = ir_pi_view(pi, input->term, &domain, &original, &body);
	int is_lambda = !is_pi && ir_typed_lambda_view(pi, input->term, &domain, &original, &body);
	if (!is_pi && !is_lambda) {
		return 0;
	}
	const struct ir_object *binder = ir_object_create(graph, IR_BINDER, original->owner, original->payload);
	const struct ir_term *variable = binder ? ir_reference(graph, binder) : NULL;
	const struct ir_term *fresh_body = variable ? ir_substitute(graph, body, 1, &(struct ir_binding){original, variable}) : NULL;
	const struct ir_term *domain_task = ir_elaboration_context(source, input->context, input->environment, domain);
	domain_task = ir_elaboration_apply(source, source->as_domain, 1, &domain_task);
	if (!fresh_body || !domain_task) return -1;
	*result = ir_elaboration_apply(source, is_pi ? adapter->pi_domain : adapter->lambda_domain, 5,
		(const struct ir_term *[]){input->context, input->environment, variable, fresh_body, domain_task});
	return *result ? 1 : -1;
}

static int reduce(void *state, struct ir_graph *graph, const struct ir_term *term, struct ir_reduction *out)
{
	struct ir_elaboration_pi *adapter = state;
	int hint = ir_elaboration_pi_hint_reduce(adapter, graph, term, out);
	if (hint) return hint;
	int abstraction = abstract_computation(adapter, term, out);
	if (abstraction) return abstraction;
	int recovery = ir_elaboration_application_reduce(adapter->recovery, graph, term, out);
	if (recovery) return recovery;
	struct ir_elaboration *source = adapter->source;
	struct ir_verifier *verifier = source->inferred->verifier;
	const struct ir_term *head, *arguments[6];
	struct ir_sequent domain, body;
	if (ir_spine(term, 6, &head, arguments) && head == adapter->check_domain) {
		if (!ir_inferred_view(source->inferred, arguments[5], NULL, &domain)) { out->argument = 5; return 2; }
		if (domain.kind != IR_VALUE_TYPE) return -1;
		const struct ir_term *extended = ir_elaboration_native(source, verifier->proof_context_extend, 3,
			(const struct ir_term *[]){arguments[0], arguments[5], arguments[2]});
		const struct ir_term *expected = extended ? ir_elaboration_context(source, extended, arguments[1], arguments[4]) : NULL;
		struct ir_sequent known;
		if (expected && ir_inferred_view(source->inferred, arguments[4], NULL, &known) &&
			known.kind == IR_COMPUTATION_TYPE) {
			const struct ir_term *fallback = ir_elaboration_context(source, extended, arguments[1], known.subject);
			expected = fallback ? ir_elaboration_apply(source, source->attempt, 2,
				(const struct ir_term *[]){expected, fallback}) : NULL;
		}
		expected = expected ? ir_elaboration_apply(source, source->as_type, 1, &expected) : NULL;
		const struct ir_term *child = expected ? ir_elaboration_check(source, extended, arguments[1], arguments[3], expected) : NULL;
		out->term = child ? ir_elaboration_apply(source, adapter->lambda_body, 3,
			(const struct ir_term *[]){arguments[5], arguments[2], child}) : NULL;
		return out->term ? 1 : -2;
	}
	if (ir_spine(term, 2, &head, arguments) && head == adapter->application) {
		const struct ir_term *direct = ir_elaboration_native(source, adapter->pi->application, 2, arguments);
		const struct ir_term *fallback = ir_elaboration_apply(source, adapter->application_phase, 2, arguments);
		out->term = direct && fallback ? ir_elaboration_apply(source, source->attempt, 2,
			(const struct ir_term *[]){direct, fallback}) : NULL;
		return out->term ? 1 : -2;
	}
	if (ir_spine(term, 2, &head, arguments) && head == adapter->application_phase) {
		if (!ir_inferred_view(source->inferred, arguments[0], NULL, &domain)) { out->argument = 0; return 2; }
		if (!ir_inferred_view(source->inferred, arguments[1], NULL, &body)) { out->argument = 1; return 2; }
		const struct ir_term *expected, *actual;
		if (domain.kind != IR_COMPUTATION || !ir_same_context(&domain, &body) || body.kind != IR_VALUE ||
			!ir_pi_view(adapter->pi->pi, domain.classifier, &expected, NULL, NULL) ||
			!ir_cbpv_view(adapter->cbpv->cbpv, IR_CBPV_U, body.classifier, &actual) ||
			!ir_pi_view(adapter->pi->pi, actual, NULL, NULL, NULL)) return -1;
		const struct ir_term *lambda = phase_argument(adapter, arguments[1], expected);
		if (!lambda) return -1;
		const struct ir_term *context = ir_elaboration_native(source, verifier->proof_context_of, 1, arguments);
		const struct ir_term *value = context ? ir_elaboration_context(source, context, source->empty, lambda) : NULL;
		value = value ? ir_elaboration_apply(source, source->as_value, 1, &value) : NULL;
		out->term = value ? ir_elaboration_native(source, adapter->pi->application, 2,
			(const struct ir_term *[]){arguments[0], value}) : NULL;
		return out->term ? 1 : -2;
	}
	if (ir_spine(term, 5, &head, arguments) && (head == adapter->lambda_domain || head == adapter->pi_domain)) {
		if (!ir_inferred_view(source->inferred, arguments[4], NULL, &domain)) { out->argument = 4; return 2; }
		if (domain.kind != IR_VALUE_TYPE || !ir_inferred_view(source->inferred, arguments[0], NULL, NULL)) return -1;
		const struct ir_term *extended = ir_elaboration_native(source, verifier->proof_context_extend, 3,
			(const struct ir_term *[]){arguments[0], arguments[4], arguments[2]});
		const struct ir_term *child = extended ? ir_elaboration_context(source, extended, arguments[1], arguments[3]) : NULL;
		child = ir_elaboration_apply(source, head == adapter->pi_domain ? source->as_type : source->as_computation, 1, &child);
		out->term = ir_elaboration_apply(source, head == adapter->pi_domain ? adapter->pi_body : adapter->lambda_body, 3,
			(const struct ir_term *[]){arguments[4], arguments[2], child});
		return out->term ? 1 : -1;
	}
	if (!ir_spine(term, 3, &head, arguments) || (head != adapter->pi_body && head != adapter->lambda_body)) return 0;
	if (!ir_inferred_view(source->inferred, arguments[2], NULL, &body)) { out->argument = 2; return 2; }
	if (!ir_inferred_view(source->inferred, arguments[0], NULL, &domain) || domain.kind != IR_VALUE_TYPE) return -1;
	const struct ir_term *formed_body = arguments[2];
	if (head == adapter->pi_body && body.kind == IR_VALUE_TYPE)
		formed_body = ir_elaboration_native(source, adapter->cbpv->f, 3,
			(const struct ir_term *[]){formed_body, adapter->cbpv->cbpv->total, adapter->cbpv->cbpv->empty_effects});
	else if (body.kind != (head == adapter->pi_body ? IR_COMPUTATION_TYPE : IR_COMPUTATION)) return -1;
	out->term = formed_body ? ir_elaboration_native(source, head == adapter->pi_body ? adapter->pi->pi_type : adapter->pi->lambda, 3,
		(const struct ir_term *[]){arguments[0], formed_body, arguments[1]}) : NULL;
	return out->term ? 1 : -1;
}

int ir_elaboration_pi_init(struct ir_elaboration_pi *adapter, struct ir_elaboration *source, struct ir_pi_verifier *pi, struct ir_cbpv_verifier *cbpv)
{
	*adapter = (struct ir_elaboration_pi){.source = source, .pi = pi, .cbpv = cbpv};
	adapter->lambda_domain = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_LAMBDA_DOMAIN);
	adapter->lambda_body = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_LAMBDA_BODY);
	adapter->pi_domain = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_PI_DOMAIN);
	adapter->pi_body = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_PI_BODY);
	adapter->application = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_PI_APPLICATION);
	adapter->application_phase = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_APPLICATION_PHASE);
	source->apply_computation = adapter->application;
	source->abstract_computation = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_ABSTRACT_COMPUTATION);
	adapter->abstract_domain = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_ABSTRACT_DOMAIN);
	adapter->hint_lambda = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_RESULT_LAMBDA);
	adapter->hint_lambda_body = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_RESULT_LAMBDA_BODY);
	adapter->check_domain = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_LAMBDA_CHECK_DOMAIN);
	const struct ir_term *universe = ir_universe(pi->pi, "0");
	return adapter->lambda_domain && adapter->lambda_body && adapter->pi_domain && adapter->pi_body && adapter->application && adapter->application_phase &&
		source->abstract_computation && adapter->abstract_domain && adapter->hint_lambda && adapter->hint_lambda_body && adapter->check_domain &&
		ir_elaboration_owner(source, (struct ir_elaboration_owner){.owner = pi->pi->pi->as.reference->owner, .state = adapter, .synthesize = synthesize, .code_inputs = code_inputs, .apply = eliminate, .action = ir_elaboration_pi_act, .application_action = ir_elaboration_pi_act, .hint_apply = ir_elaboration_pi_hint_apply}) &&
		ir_elaboration_owner(source, (struct ir_elaboration_owner){.owner = pi->pi->lambda->as.reference->owner, .state = adapter, .synthesize = synthesize, .action = ir_elaboration_pi_act, .hint = ir_elaboration_pi_hint, .check = check, .check_first = check_first}) &&
		ir_elaboration_owner(source, (struct ir_elaboration_owner){.owner = universe->as.reference->owner, .state = adapter, .synthesize = synthesize});
}

struct ir_rule ir_elaboration_pi_rule(struct ir_elaboration_pi *adapter) { return (struct ir_rule){ir_stage_owner(IR_STAGE_DOMAIN_PI), adapter, reduce}; }
