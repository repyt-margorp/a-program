#include "pi_verify.h"

static const char proof_owner;

static int universe(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	struct ir_sequent *output = &conclusion->sequent;
	(void)verifier;
	struct ir_pi *pi = state;
	const struct ir_natural *level;
	if (premises[0].kind != IR_CONTEXT || !ir_universe_level(arguments[1], &level) ||
		arguments[1] != ir_universe(pi, level->digits)) return 0;
	const struct ir_term *classifier = ir_universe_successor(pi, arguments[1]);
	if (!classifier) return -1;
	*output = (struct ir_sequent){IR_VALUE_TYPE, premises[0].subject, arguments[1], classifier};
	return 1;
}

static int value_type(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	struct ir_sequent *output = &conclusion->sequent;
	(void)state; (void)verifier; (void)arguments;
	if (premises[0].kind != IR_VALUE || !ir_universe_level(premises[0].classifier, NULL)) return 0;
	*output = premises[0]; output->kind = IR_VALUE_TYPE; return 1;
}

static int type_value(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	struct ir_sequent *output = &conclusion->sequent;
	(void)state; (void)verifier; (void)arguments;
	if (premises[0].kind != IR_VALUE_TYPE) return 0;
	*output = premises[0]; output->kind = IR_VALUE; return 1;
}

static int function(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion, int introduction)
{
	struct ir_sequent *output = &conclusion->sequent;
	struct ir_pi *pi = state;
	if (premises[0].kind != IR_VALUE_TYPE || premises[1].kind != (introduction ? IR_COMPUTATION : IR_COMPUTATION_TYPE) ||
		arguments[2]->kind != IR_REFERENCE || arguments[2]->as.reference->kind != IR_BINDER) return 0;
	const struct ir_object *binder = arguments[2]->as.reference;
	const struct ir_term *extended = ir_context_extend(verifier, premises[0].context, premises[0].subject, binder);
	if (!extended) return -1;
	if (ir_alpha_equal(extended, premises[1].context) != 1) return 0;
	const struct ir_term *subject = introduction ? ir_typed_lambda(pi, premises[0].subject, binder, premises[1].subject)
		: ir_pi_type(pi, premises[0].subject, binder, premises[1].subject);
	const struct ir_term *classifier;
	if (introduction) classifier = ir_pi_type(pi, premises[0].subject, binder, premises[1].classifier);
	else {
		if (!ir_universe_level(premises[0].classifier, NULL) || !ir_universe_level(premises[1].classifier, NULL)) return 0;
		classifier = ir_universe_max(pi, premises[0].classifier, premises[1].classifier);
	}
	if (!subject || !classifier) return -1;
	*output = (struct ir_sequent){introduction ? IR_COMPUTATION : IR_COMPUTATION_TYPE, premises[0].context, subject, classifier};
	return 1;
}

static int pi_type(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	return function(state, verifier, arguments, premises, conclusion, 0);
}

static int lambda(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	return function(state, verifier, arguments, premises, conclusion, 1);
}

static int application(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	struct ir_sequent *output = &conclusion->sequent;
	(void)arguments;
	struct ir_pi_verifier *rules = state;
	struct ir_pi *pi = rules->pi;
	const struct ir_term *domain, *codomain;
	const struct ir_object *binder;
	if (premises[0].kind != IR_COMPUTATION || !ir_value_judgement(&premises[1]) || !ir_same_context(&premises[0], &premises[1]) ||
		!ir_pi_view(pi, premises[0].classifier, &domain, &binder, &codomain)) return 0;
	const struct ir_term *subject = ir_application(verifier->language->graph, premises[0].subject, premises[1].subject);
	const struct ir_term *classifier = ir_substitute(verifier->language->graph, codomain, 1,
		&(struct ir_binding){binder, premises[1].subject});
	if (!subject || !classifier) return -1;
	*output = (struct ir_sequent){IR_COMPUTATION, premises[0].context, subject, classifier};
	conclusion->computation = ir_conversion_equal(rules->conversion, output, domain, premises[1].classifier);
	return conclusion->computation ? 2 : -1;
}

int ir_pi_verifier_init(struct ir_pi_verifier *rules, struct ir_verifier *verifier, struct ir_pi *pi, struct ir_conversion *conversion)
{
	if (verifier->active || !conversion || conversion->verifier != verifier) return 0;
	*rules = (struct ir_pi_verifier){.pi = pi, .conversion = conversion};
	rules->universe = ir_verifier_register(verifier, "proof_universe_v1", &proof_owner, 2, 1, pi, universe);
	rules->value_type = ir_verifier_register(verifier, "proof_value_type_v1", &proof_owner, 1, 1, pi, value_type);
	rules->type_value = ir_verifier_register(verifier, "proof_type_value_v1", &proof_owner, 1, 1, pi, type_value);
	rules->pi_type = ir_verifier_register(verifier, "proof_pi_v1", &proof_owner, 3, 2, pi, pi_type);
	rules->lambda = ir_verifier_register(verifier, "proof_lambda_v1", &proof_owner, 3, 2, pi, lambda);
	rules->application = ir_verifier_register(verifier, "proof_application_v1", &proof_owner, 2, 2, rules, application);
	return rules->universe && rules->value_type && rules->type_value && rules->pi_type && rules->lambda && rules->application;
}
