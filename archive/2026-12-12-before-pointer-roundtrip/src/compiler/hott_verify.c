#include "hott_verify.h"
#include "cbpv_verify.h"

static const char family_owner, proof_owner;

static const struct ir_term *apply(struct ir_hott_verifier *rules, const struct ir_term *operation,
	size_t count, const struct ir_term *const *arguments)
{
	for (size_t i = 0; operation && i < count; ++i)
		operation = ir_application(rules->verifier->language->graph, operation, arguments[i]);
	return operation;
}

static int universe_bound(const struct ir_hott_verifier *rules, const struct ir_term *bound)
{
	const struct ir_natural *level;
	return ir_universe_level(bound, &level) && bound == ir_universe(rules->pi, level->digits);
}

int ir_hott_family_view(const struct ir_hott_verifier *rules, const struct ir_sequent *sequent,
	enum ir_judgement *phase, const struct ir_term **left, const struct ir_term **right, const struct ir_term **bound)
{
	const struct ir_term *head, *arguments[3];
	if (sequent->kind != IR_LOCAL || !ir_spine(sequent->classifier, 3, &head, arguments) ||
		(head != rules->value_family && head != rules->computation_family) || !universe_bound(rules, arguments[2])) return 0;
	if (phase) *phase = head == rules->value_family ? IR_VALUE_TYPE : IR_COMPUTATION_TYPE;
	if (left) *left = arguments[0];
	if (right) *right = arguments[1];
	if (bound) *bound = arguments[2];
	return 1;
}

static int diagonal(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)verifier; (void)arguments;
	struct ir_hott_verifier *rules = state;
	if ((premises[0].kind != IR_VALUE_TYPE && premises[0].kind != IR_COMPUTATION_TYPE) ||
		!universe_bound(rules, premises[0].classifier)) return 0;
	const struct ir_term *descriptor = apply(rules, premises[0].kind == IR_VALUE_TYPE ? rules->value_family : rules->computation_family,
		3, (const struct ir_term *[]){premises[0].subject, premises[0].subject, premises[0].classifier});
	const struct ir_term *family = ir_hott_act(rules->hott, premises[0].subject);
	if (!descriptor || !family) return -1;
	conclusion->sequent = (struct ir_sequent){IR_LOCAL, premises[0].context, family, descriptor}; return 1;
}

static int endpoint_kind(enum ir_judgement phase, const struct ir_sequent *endpoint)
{
	return phase == IR_VALUE_TYPE ? ir_value_judgement(endpoint) : endpoint->kind == IR_COMPUTATION;
}

int ir_hott_partial_view(const struct ir_hott_verifier *rules, const struct ir_sequent *sequent, enum ir_judgement *phase,
	const struct ir_term **family, const struct ir_term **left, const struct ir_term **right_type, const struct ir_term **bound)
{
	const struct ir_term *head, *arguments[3];
	if (sequent->kind != IR_LOCAL || !ir_spine(sequent->classifier, 3, &head, arguments) || head != rules->partial_family) return 0;
	struct ir_sequent original = {IR_LOCAL, sequent->context, arguments[1], arguments[0]};
	if (!ir_hott_family_view(rules, &original, phase, NULL, right_type, bound)) return 0;
	if (sequent->subject->kind != IR_APPLICATION || ir_alpha_equal(sequent->subject->as.application.function, arguments[1]) != 1 ||
		ir_alpha_equal(sequent->subject->as.application.argument, arguments[2]) != 1) return 0;
	if (family) *family = arguments[1];
	if (left) *left = arguments[2];
	return 1;
}

static const struct ir_term *finish_instance(struct ir_hott_verifier *rules, const struct ir_term *context,
	const struct ir_term *family, const struct ir_term *left, const struct ir_sequent *right,
	enum ir_judgement phase, const struct ir_term *right_type, const struct ir_term *bound)
{
	const struct ir_term *subject = ir_hott_instance(rules->hott, family, left, right->subject);
	if (!subject) return NULL;
	const struct ir_sequent result = {phase, context, subject, bound};
	return ir_conversion_guard(rules->conversion, ir_sequent_term(rules->verifier, &result), right_type, right->classifier);
}

static int apply_left(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)arguments;
	struct ir_hott_verifier *rules = state;
	enum ir_judgement phase;
	const struct ir_term *left;
	if (!ir_hott_family_view(rules, &premises[0], &phase, &left, NULL, NULL) ||
		!endpoint_kind(phase, &premises[1]) || !ir_same_context(&premises[0], &premises[1])) return 0;
	const struct ir_term *descriptor = apply(rules, rules->partial_family, 3,
		(const struct ir_term *[]){premises[0].classifier, premises[0].subject, premises[1].subject});
	const struct ir_term *subject = ir_application(verifier->language->graph, premises[0].subject, premises[1].subject);
	if (!descriptor || !subject) return -1;
	const struct ir_sequent result = {IR_LOCAL, premises[0].context, subject, descriptor};
	conclusion->computation = ir_conversion_guard(rules->conversion, ir_sequent_term(verifier, &result), left, premises[1].classifier);
	return conclusion->computation ? 2 : -1;
}

static int apply_right(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)verifier; (void)arguments;
	struct ir_hott_verifier *rules = state;
	enum ir_judgement phase;
	const struct ir_term *family, *left, *right_type, *bound;
	if (!ir_hott_partial_view(rules, &premises[0], &phase, &family, &left, &right_type, &bound) ||
		!endpoint_kind(phase, &premises[1]) || !ir_same_context(&premises[0], &premises[1])) return 0;
	conclusion->computation = finish_instance(rules, premises[0].context, family, left, &premises[1], phase, right_type, bound);
	return conclusion->computation ? 2 : -1;
}

static int instance(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)verifier; (void)arguments;
	struct ir_hott_verifier *rules = state;
	enum ir_judgement phase;
	const struct ir_term *left, *right, *bound;
	if (!ir_hott_family_view(rules, &premises[0], &phase, &left, &right, &bound) ||
		!endpoint_kind(phase, &premises[1]) || !endpoint_kind(phase, &premises[2]) ||
		!ir_same_context(&premises[0], &premises[1]) || !ir_same_context(&premises[0], &premises[2])) return 0;
	const struct ir_term *request = finish_instance(rules, premises[0].context, premises[0].subject, premises[1].subject, &premises[2], phase, right, bound);
	conclusion->computation = ir_conversion_guard(rules->conversion, request, left, premises[1].classifier);
	return conclusion->computation ? 2 : -1;
}

static int family_value(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)verifier; (void)arguments;
	struct ir_hott_verifier *rules = state;
	enum ir_judgement phase;
	const struct ir_term *left, *right, *bound;
	if (!ir_hott_family_view(rules, &premises[0], &phase, &left, &right, &bound) || phase != IR_VALUE_TYPE) return 0;
	const struct ir_term *type = ir_hott_instance(rules->hott, ir_hott_act(rules->hott, bound), left, right);
	if (!type) return -1;
	conclusion->sequent = (struct ir_sequent){IR_VALUE, premises[0].context, premises[0].subject, type}; return 1;
}

static int value_family(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)verifier; (void)arguments;
	struct ir_hott_verifier *rules = state;
	const struct ir_term *head, *type[3];
	if (premises[0].kind != IR_VALUE || !ir_spine(premises[0].classifier, 3, &head, type) || head != rules->hott->act ||
		!universe_bound(rules, type[0])) return 0;
	const struct ir_term *descriptor = apply(rules, rules->value_family, 3, (const struct ir_term *[]){type[1], type[2], type[0]});
	if (!descriptor) return -1;
	conclusion->sequent = (struct ir_sequent){IR_LOCAL, premises[0].context, premises[0].subject, descriptor}; return 1;
}

static int equality_frame(struct ir_hott_verifier *rules, const struct ir_sequent *type,
	const struct ir_sequent *left, const struct ir_sequent *right, struct ir_sequent *result)
{
	if ((type->kind != IR_VALUE_TYPE && type->kind != IR_COMPUTATION_TYPE) || !universe_bound(rules, type->classifier) ||
		!endpoint_kind(type->kind, left) || !endpoint_kind(type->kind, right) || !ir_same_context(type, left) || !ir_same_context(type, right)) return 0;
	const struct ir_term *classifier = ir_hott_instance(rules->hott, ir_hott_act(rules->hott, type->subject), left->subject, right->subject);
	if (!classifier) return -1;
	*result = (struct ir_sequent){type->kind == IR_VALUE_TYPE ? IR_VALUE : IR_COMPUTATION, type->context, NULL, classifier};
	return 1;
}

static const struct ir_term *guard_endpoints(struct ir_hott_verifier *rules, const struct ir_sequent *type,
	const struct ir_sequent *left, const struct ir_sequent *right, const struct ir_term *request, int confirmation)
{
	if (confirmation) request = ir_conversion_guard(rules->conversion, request, left->subject, right->subject);
	request = ir_conversion_guard(rules->conversion, request, type->subject, right->classifier);
	return ir_conversion_guard(rules->conversion, request, type->subject, left->classifier);
}

int ir_hott_confirmation_check(struct ir_hott_verifier *rules, const struct ir_sequent *type,
	const struct ir_sequent *left, const struct ir_sequent *right, const struct ir_sequent *witness,
	const struct ir_term *continuation, const struct ir_term **computation)
{
	struct ir_sequent expected;
	int result = equality_frame(rules, type, left, right, &expected);
	if (result != 1) return result;
	if (witness->kind != expected.kind || !ir_same_context(witness, &expected)) return 0;
	const struct ir_term *request = ir_conversion_guard(rules->conversion, continuation, witness->classifier, expected.classifier);
	*computation = guard_endpoints(rules, type, left, right, request, 1);
	return *computation ? 2 : -1;
}

const struct ir_term *ir_hott_confirmation_proof(struct ir_hott_verifier *rules, const struct ir_term *type,
	const struct ir_term *left, const struct ir_term *right, const struct ir_term *witness)
{
	struct ir_verifier *verifier = rules->verifier;
	if (!witness) return ir_proof(verifier, rules->confirmation, 3, (const struct ir_term *[]){type, left, right});
	const struct ir_term *family = ir_proof(verifier, rules->diagonal, 1, &type);
	const struct ir_term *instance = ir_proof(verifier, rules->instance, 3, (const struct ir_term *[]){family, left, right});
	return ir_proof(verifier, rules->conversion->proof_convert, 2, (const struct ir_term *[]){witness, instance});
}

static int act(struct ir_hott_verifier *rules, struct ir_verifier *verifier,
	const struct ir_term *const *arguments, const struct ir_sequent *premises,
	struct ir_conclusion *conclusion, int confirmation)
{
	const struct ir_sequent *type = &premises[0], *left = &premises[1], *right = confirmation ? &premises[2] : left;
	struct ir_sequent result;
	int status = equality_frame(rules, type, left, right, &result);
	if (status != 1) return status;
	if (type->kind == IR_COMPUTATION_TYPE) {
		const struct ir_term *contents[3];
		if (!ir_cbpv_total_f(rules->cbpv, type->subject, contents)) {
			/* VALUE reflexivity of THUNK c, followed by FORCE and one strict
			 * qualified step, derives Act c without evaluating residual c. */
			const struct ir_term *quoted_type = ir_proof(verifier, rules->cbpv_rules->u, 1, arguments);
			const struct ir_term *quoted = ir_proof(verifier, rules->cbpv_rules->thunk, 1, &arguments[1]);
			const struct ir_term *value = quoted_type && quoted ? ir_proof(verifier, rules->reflexivity, 2,
				(const struct ir_term *[]){quoted_type, quoted}) : NULL;
			const struct ir_term *family = ir_proof(verifier, rules->diagonal, 1, arguments);
			const struct ir_term *identity = family ? ir_proof(verifier, rules->instance, 3,
				(const struct ir_term *[]){family, arguments[1], confirmation ? arguments[2] : arguments[1]}) : NULL;
			const struct ir_term *quoted_identity = identity ? ir_proof(verifier, rules->cbpv_rules->u, 1, &identity) : NULL;
			value = value && quoted_identity ? ir_proof(verifier, rules->conversion->proof_convert, 2,
				(const struct ir_term *[]){value, quoted_identity}) : NULL;
			value = value ? ir_proof(verifier, rules->cbpv_rules->force, 1, &value) : NULL;
			value = value ? ir_proof(verifier, rules->conversion->proof_step, 1, &value) : NULL;
			const struct ir_term *checked = value ? ir_application(verifier->language->graph, verifier->check, value) : NULL;
			conclusion->computation = checked ? guard_endpoints(rules, type, left, right, checked, confirmation) : NULL;
			return conclusion->computation ? 2 : -1;
		}
	}
	result.subject = ir_hott_act(rules->hott, left->subject);
	if (!result.subject) return -1;
	conclusion->computation = guard_endpoints(rules, type, left, right, ir_sequent_term(verifier, &result), confirmation);
	return conclusion->computation ? 2 : -1;
}

static int reflexivity(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	return act(state, verifier, arguments, premises, conclusion, 0);
}

static int confirmation(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	return act(state, verifier, arguments, premises, conclusion, 1);
}

static int field(struct ir_hott_verifier *rules, struct ir_verifier *verifier, const struct ir_sequent *premises,
	struct ir_conclusion *conclusion, enum ir_hott_field field)
{
	enum ir_judgement phase;
	const struct ir_term *left, *right;
	if (!ir_hott_family_view(rules, &premises[0], &phase, &left, &right, NULL) || phase != IR_VALUE_TYPE ||
		!ir_value_judgement(&premises[1]) || !ir_same_context(&premises[0], &premises[1])) return 0;
	const struct ir_term *family = premises[0].subject, *value = premises[1].subject;
	const struct ir_term *subject = ir_hott_field(rules->hott, field, family, value);
	const struct ir_term *classifier = field == IR_TRR ? right : left;
	if (field == IR_LIFTR) classifier = ir_hott_instance(rules->hott, family, value, ir_hott_field(rules->hott, IR_TRR, family, value));
	else if (field == IR_LIFTL) classifier = ir_hott_instance(rules->hott, family, ir_hott_field(rules->hott, IR_TRL, family, value), value);
	if (!subject || !classifier) return -1;
	const struct ir_sequent result = {IR_VALUE, premises[0].context, subject, classifier};
	conclusion->computation = ir_conversion_guard(rules->conversion, ir_sequent_term(verifier, &result),
		field == IR_TRR || field == IR_LIFTR ? left : right, premises[1].classifier);
	return conclusion->computation ? 2 : -1;
}

static int trr(void *s, struct ir_verifier *v, const struct ir_term *const *a, const struct ir_sequent *p, struct ir_conclusion *r)
{ (void)a; return field(s, v, p, r, IR_TRR); }
static int trl(void *s, struct ir_verifier *v, const struct ir_term *const *a, const struct ir_sequent *p, struct ir_conclusion *r)
{ (void)a; return field(s, v, p, r, IR_TRL); }
static int liftr(void *s, struct ir_verifier *v, const struct ir_term *const *a, const struct ir_sequent *p, struct ir_conclusion *r)
{ (void)a; return field(s, v, p, r, IR_LIFTR); }
static int liftl(void *s, struct ir_verifier *v, const struct ir_term *const *a, const struct ir_sequent *p, struct ir_conclusion *r)
{ (void)a; return field(s, v, p, r, IR_LIFTL); }

static const struct ir_term *intrinsic(struct ir_language *language, const char *name)
{
	const struct ir_object *object = ir_object_create(language->graph, IR_SEMANTIC, &family_owner, NULL);
	const struct ir_term *term = object ? ir_reference(language->graph, object) : NULL;
	return term && ir_language_register(language, name, term) ? term : NULL;
}

int ir_hott_verifier_init(struct ir_hott_verifier *rules, struct ir_verifier *verifier, struct ir_hott *hott,
	struct ir_pi *pi, struct ir_cbpv_verifier *cbpv, struct ir_conversion *conversion)
{
	if (verifier->active || hott->language != verifier->language || pi->language != verifier->language ||
		cbpv->cbpv->language != verifier->language || cbpv->pi != pi || cbpv->conversion != conversion || conversion->verifier != verifier) return 0;
	*rules = (struct ir_hott_verifier){.verifier = verifier, .hott = hott, .pi = pi, .cbpv = cbpv->cbpv,
		.cbpv_rules = cbpv, .conversion = conversion};
	rules->value_family = intrinsic(verifier->language, "value_family_v1");
	rules->computation_family = intrinsic(verifier->language, "computation_family_v1");
	rules->partial_family = intrinsic(verifier->language, "family_right_v1");
	rules->diagonal = ir_verifier_register(verifier, "proof_diagonal_family_v1", &proof_owner, 1, 1, rules, diagonal);
	rules->instance = ir_verifier_register(verifier, "proof_family_instance_v1", &proof_owner, 3, 3, rules, instance);
	rules->apply_left = ir_verifier_register(verifier, "proof_family_left_v1", &proof_owner, 2, 2, rules, apply_left);
	rules->apply_right = ir_verifier_register(verifier, "proof_family_right_v1", &proof_owner, 2, 2, rules, apply_right);
	rules->family_value = ir_verifier_register(verifier, "proof_family_value_v1", &proof_owner, 1, 1, rules, family_value);
	rules->value_family_proof = ir_verifier_register(verifier, "proof_value_family_v1", &proof_owner, 1, 1, rules, value_family);
	rules->reflexivity = ir_verifier_register(verifier, "proof_reflexivity_v1", &proof_owner, 2, 2, rules, reflexivity);
	rules->confirmation = ir_verifier_register(verifier, "proof_confirmation_v1", &proof_owner, 3, 3, rules, confirmation);
	int (*callbacks[])(void *, struct ir_verifier *, const struct ir_term *const *, const struct ir_sequent *, struct ir_conclusion *) = {trr, trl, liftr, liftl};
	const char *names[] = {"proof_trr_v1", "proof_trl_v1", "proof_liftr_v1", "proof_liftl_v1"};
	for (size_t i = 0; i < IR_HOTT_FIELD_COUNT; ++i) {
		rules->fields[i] = ir_verifier_register(verifier, names[i], &proof_owner, 2, 2, rules, callbacks[i]);
		if (!rules->fields[i]) return 0;
	}
	return rules->value_family && rules->computation_family && rules->partial_family && rules->apply_left && rules->apply_right && rules->diagonal && rules->instance &&
		rules->family_value && rules->value_family_proof && rules->reflexivity && rules->confirmation;
}
