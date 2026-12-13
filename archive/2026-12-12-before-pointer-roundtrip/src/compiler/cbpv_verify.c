#include "cbpv_verify.h"

static const char proof_owner;

static int formation_f(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	struct ir_sequent *output = &conclusion->sequent;
	(void)verifier;
	struct ir_cbpv_verifier *rules = state;
	struct ir_cbpv *cbpv = rules->cbpv;
	if (premises[0].kind != IR_VALUE_TYPE || !ir_universe_level(premises[0].classifier, NULL) ||
		(arguments[1] != cbpv->total && arguments[1] != cbpv->unspecified) || arguments[2] != cbpv->empty_effects) return 0;
	const struct ir_term *subject = ir_cbpv_apply(cbpv, IR_CBPV_F, 3,
		(const struct ir_term *[]){arguments[1], arguments[2], premises[0].subject});
	if (!subject) return -1;
	*output = (struct ir_sequent){IR_COMPUTATION_TYPE, premises[0].context, subject, premises[0].classifier}; return 1;
}

static int formation_u(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	struct ir_sequent *output = &conclusion->sequent;
	(void)verifier; (void)arguments;
	struct ir_cbpv_verifier *rules = state;
	if (premises[0].kind != IR_COMPUTATION_TYPE || !ir_universe_level(premises[0].classifier, NULL)) return 0;
	const struct ir_term *subject = ir_cbpv_apply(rules->cbpv, IR_CBPV_U, 1, &premises[0].subject);
	if (!subject) return -1;
	*output = (struct ir_sequent){IR_VALUE_TYPE, premises[0].context, subject, premises[0].classifier}; return 1;
}

static int return_value(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	struct ir_sequent *output = &conclusion->sequent;
	(void)verifier; (void)arguments;
	struct ir_cbpv *cbpv = ((struct ir_cbpv_verifier *)state)->cbpv;
	if (!ir_value_judgement(&premises[0])) return 0;
	const struct ir_term *subject = ir_cbpv_apply(cbpv, IR_CBPV_RETURN, 1, &premises[0].subject);
	const struct ir_term *type = ir_cbpv_apply(cbpv, IR_CBPV_F, 3,
		(const struct ir_term *[]){cbpv->total, cbpv->empty_effects, premises[0].classifier});
	if (!subject || !type) return -1;
	*output = (struct ir_sequent){IR_COMPUTATION, premises[0].context, subject, type}; return 1;
}

static int thunk(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	struct ir_sequent *output = &conclusion->sequent;
	(void)verifier; (void)arguments;
	struct ir_cbpv *cbpv = ((struct ir_cbpv_verifier *)state)->cbpv;
	if (premises[0].kind != IR_COMPUTATION) return 0;
	const struct ir_term *subject = ir_cbpv_apply(cbpv, IR_CBPV_THUNK, 1, &premises[0].subject);
	const struct ir_term *type = ir_cbpv_apply(cbpv, IR_CBPV_U, 1, &premises[0].classifier);
	if (!subject || !type) return -1;
	*output = (struct ir_sequent){IR_VALUE, premises[0].context, subject, type}; return 1;
}

static int force(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	struct ir_sequent *output = &conclusion->sequent;
	(void)verifier; (void)arguments;
	struct ir_cbpv *cbpv = ((struct ir_cbpv_verifier *)state)->cbpv;
	const struct ir_term *contents[1];
	if (!ir_value_judgement(&premises[0]) || !ir_cbpv_view(cbpv, IR_CBPV_U, premises[0].classifier, contents)) return 0;
	const struct ir_term *subject = ir_cbpv_apply(cbpv, IR_CBPV_FORCE, 1, &premises[0].subject);
	if (!subject) return -1;
	*output = (struct ir_sequent){IR_COMPUTATION, premises[0].context, subject, contents[0]}; return 1;
}

static int extract(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	struct ir_sequent *output = &conclusion->sequent;
	(void)verifier; (void)arguments;
	struct ir_cbpv *cbpv = ((struct ir_cbpv_verifier *)state)->cbpv;
	const struct ir_term *contents[3];
	if (premises[0].kind != IR_COMPUTATION || !ir_cbpv_total_f(cbpv, premises[0].classifier, contents)) return 0;
	const struct ir_term *subject = ir_cbpv_apply(cbpv, IR_CBPV_EXTRACT, 1, &premises[0].subject);
	if (!subject) return -1;
	*output = (struct ir_sequent){IR_VALUE, premises[0].context, subject, contents[2]}; return 1;
}

static int bind(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	struct ir_sequent *output = &conclusion->sequent;
	(void)arguments;
	struct ir_cbpv_verifier *rules = state;
	struct ir_cbpv *cbpv = rules->cbpv;
	const struct ir_term *contents[3], *domain, *codomain;
	const struct ir_object *binder;
	if (premises[0].kind != IR_COMPUTATION || premises[1].kind != IR_COMPUTATION || !ir_same_context(&premises[0], &premises[1]) ||
		!ir_cbpv_total_f(cbpv, premises[0].classifier, contents) ||
		!ir_pi_view(rules->pi, premises[1].classifier, &domain, &binder, &codomain)) return 0;
	const struct ir_term *observed = ir_cbpv_apply(cbpv, IR_CBPV_EXTRACT, 1, &premises[0].subject);
	codomain = observed ? ir_substitute(verifier->language->graph, codomain, 1,
		&(struct ir_binding){binder, observed}) : NULL;
	const struct ir_term *subject = ir_cbpv_apply(cbpv, IR_CBPV_BIND, 2,
		(const struct ir_term *[]){premises[0].subject, premises[1].subject});
	if (!subject || !codomain) return -1;
	*output = (struct ir_sequent){IR_COMPUTATION, premises[0].context, subject, codomain};
	conclusion->computation = ir_conversion_equal(rules->conversion, output, domain, contents[2]);
	(void)verifier; return conclusion->computation ? 2 : -1;
}

int ir_cbpv_verifier_init(struct ir_cbpv_verifier *rules, struct ir_verifier *verifier, struct ir_cbpv *cbpv, struct ir_pi *pi,
	struct ir_conversion *conversion)
{
	if (verifier->active || !conversion || conversion->verifier != verifier) return 0;
	*rules = (struct ir_cbpv_verifier){.cbpv = cbpv, .pi = pi, .conversion = conversion};
	rules->f = ir_verifier_register(verifier, "proof_f_v1", &proof_owner, 3, 1, rules, formation_f);
	rules->u = ir_verifier_register(verifier, "proof_u_v1", &proof_owner, 1, 1, rules, formation_u);
	rules->return_ = ir_verifier_register(verifier, "proof_return_v1", &proof_owner, 1, 1, rules, return_value);
	rules->thunk = ir_verifier_register(verifier, "proof_thunk_v1", &proof_owner, 1, 1, rules, thunk);
	rules->force = ir_verifier_register(verifier, "proof_force_v1", &proof_owner, 1, 1, rules, force);
	rules->extract = ir_verifier_register(verifier, "proof_extract_v1", &proof_owner, 1, 1, rules, extract);
	rules->bind = ir_verifier_register(verifier, "proof_bind_v1", &proof_owner, 2, 2, rules, bind);
	return rules->f && rules->u && rules->return_ && rules->thunk && rules->force && rules->extract && rules->bind;
}
