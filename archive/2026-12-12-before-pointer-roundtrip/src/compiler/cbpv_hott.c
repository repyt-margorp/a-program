#include "cbpv_hott.h"

static const char proof_owner;

static const struct ir_term *apply(struct ir_cbpv_hott *rules, const struct ir_term *operation,
	size_t count, const struct ir_term *const *arguments)
{
	for (size_t i = 0; operation && i < count; ++i)
		operation = ir_application(rules->cbpv->cbpv->language->graph, operation, arguments[i]);
	return operation;
}

static const struct ir_term *total_type(struct ir_cbpv_hott *rules, const struct ir_term *value)
{
	struct ir_cbpv *cbpv = rules->cbpv->cbpv;
	return ir_cbpv_apply(cbpv, IR_CBPV_F, 3, (const struct ir_term *[]){cbpv->total, cbpv->empty_effects, value});
}

static int returning(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)verifier; (void)arguments;
	struct ir_cbpv_hott *rules = state;
	struct ir_hott_verifier *hott = rules->boundaries->hott;
	const struct ir_term *types[2], *bound; enum ir_judgement phase;
	if (!ir_hott_family_view(hott, &premises[0], &phase, &types[0], &types[1], &bound) || phase != IR_VALUE_TYPE) return 0;
	const struct ir_term *subject = apply(rules, rules->cbpv->cbpv->returning_family, 1, &premises[0].subject);
	const struct ir_term *classifier = apply(rules, hott->computation_family, 3,
		(const struct ir_term *[]){total_type(rules, types[0]), total_type(rules, types[1]), bound});
	if (!subject || !classifier) return -1;
	conclusion->sequent = (struct ir_sequent){IR_LOCAL, premises[0].context, subject, classifier}; return 1;
}

struct returning_frame { const struct ir_term *types[2], *values[2], *bound; };

static int returning_view(struct ir_cbpv_hott *rules, const struct ir_sequent *family,
	const struct ir_sequent *value_family, struct returning_frame *frame)
{
	struct ir_hott_verifier *hott = rules->boundaries->hott;
	const struct ir_term *bound; enum ir_judgement phase;
	return ir_hott_family_view(hott, family, &phase, &frame->types[0], &frame->types[1], &frame->bound) && phase == IR_COMPUTATION_TYPE &&
		ir_hott_family_view(hott, value_family, &phase, &frame->values[0], &frame->values[1], &bound) && phase == IR_VALUE_TYPE &&
		ir_same_context(family, value_family) && ir_alpha_equal(frame->bound, bound) == 1;
}

static const struct ir_term *returning_guard(struct ir_cbpv_hott *rules, const struct ir_sequent *family,
	const struct ir_sequent *value_family, const struct returning_frame *frame, const struct ir_term *result)
{
	struct ir_conversion *conversion = rules->cbpv->conversion;
	const struct ir_term *expected = apply(rules, rules->cbpv->cbpv->returning_family, 1, &value_family->subject);
	result = ir_conversion_guard(conversion, result, family->subject, expected);
	for (size_t i = 0; result && i < 2; ++i)
		result = ir_conversion_guard(conversion, result, frame->types[i], total_type(rules, frame->values[i]));
	return result;
}

static int quoted_form(struct ir_cbpv_hott *rules, const struct ir_sequent *family,
	const struct ir_sequent *value_family, const struct ir_term *subject, struct ir_conclusion *conclusion)
{
	struct returning_frame frame;
	if (!returning_view(rules, family, value_family, &frame)) return 0;
	struct ir_cbpv *cbpv = rules->cbpv->cbpv;
	struct ir_hott_verifier *hott = rules->boundaries->hott;
	if (!subject) subject = apply(rules, cbpv->quoted_family, 1, &family->subject);
	const struct ir_term *types[2];
	for (size_t i = 0; i < 2; ++i) types[i] = ir_cbpv_apply(cbpv, IR_CBPV_U, 1, &frame.types[i]);
	const struct ir_term *classifier = apply(rules, hott->value_family, 3, (const struct ir_term *[]){types[0], types[1], frame.bound});
	if (!subject || !classifier) return -1;
	conclusion->sequent = (struct ir_sequent){IR_LOCAL, family->context, subject, classifier};
	conclusion->computation = returning_guard(rules, family, value_family, &frame, ir_sequent_term(hott->verifier, &conclusion->sequent));
	return conclusion->computation ? 2 : -1;
}

static int quoted(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)verifier; (void)arguments;
	return quoted_form(state, &premises[0], &premises[1], NULL, conclusion);
}

static int field(struct ir_cbpv_hott *rules, const struct ir_sequent *premises,
	struct ir_conclusion *conclusion, enum ir_hott_field operation)
{
	struct returning_frame frame;
	if (!returning_view(rules, &premises[0], &premises[1], &frame) || premises[2].kind != IR_COMPUTATION ||
		!ir_same_context(&premises[0], &premises[2])) return 0;
	struct ir_cbpv *cbpv = rules->cbpv->cbpv;
	struct ir_hott_verifier *hott = rules->boundaries->hott;
	unsigned side = operation == IR_TRL || operation == IR_LIFTL;
	const struct ir_term *subject = apply(rules, cbpv->returning_fields[operation], 2,
		(const struct ir_term *[]){premises[0].subject, premises[2].subject});
	const struct ir_term *classifier = frame.types[1 - side];
	if (operation >= IR_LIFTR) {
		const struct ir_term *transport = apply(rules, cbpv->returning_fields[side], 2,
			(const struct ir_term *[]){premises[0].subject, premises[2].subject});
		classifier = ir_hott_instance(hott->hott, premises[0].subject,
			side ? transport : premises[2].subject, side ? premises[2].subject : transport);
	}
	if (!subject || !classifier) return -1;
	conclusion->sequent = (struct ir_sequent){IR_COMPUTATION, premises[0].context, subject, classifier};
	const struct ir_term *request = ir_conversion_equal(rules->cbpv->conversion, &conclusion->sequent, premises[2].classifier, frame.types[side]);
	conclusion->computation = returning_guard(rules, &premises[0], &premises[1], &frame, request);
	return conclusion->computation ? 2 : -1;
}

static int trr(void *s, struct ir_verifier *v, const struct ir_term *const *a, const struct ir_sequent *p, struct ir_conclusion *r)
{ (void)v; (void)a; return field(s, p, r, IR_TRR); }
static int trl(void *s, struct ir_verifier *v, const struct ir_term *const *a, const struct ir_sequent *p, struct ir_conclusion *r)
{ (void)v; (void)a; return field(s, p, r, IR_TRL); }
static int liftr(void *s, struct ir_verifier *v, const struct ir_term *const *a, const struct ir_sequent *p, struct ir_conclusion *r)
{ (void)v; (void)a; return field(s, p, r, IR_LIFTR); }
static int liftl(void *s, struct ir_verifier *v, const struct ir_term *const *a, const struct ir_sequent *p, struct ir_conclusion *r)
{ (void)v; (void)a; return field(s, p, r, IR_LIFTL); }

static int formation(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)arguments;
	struct ir_cbpv_hott *rules = state;
	struct ir_hott_verifier *hott = rules->boundaries->hott;
	struct ir_hott_boundary_view boundary;
	const struct ir_term *source[3], *bound; enum ir_judgement phase;
	if (premises[0].kind != IR_COMPUTATION_TYPE || !ir_cbpv_total_f(rules->cbpv->cbpv, premises[0].subject, source) ||
		!ir_hott_boundary_match(rules->boundaries, premises[0].context, &premises[1], &boundary) ||
		!ir_same_context(&premises[1], &premises[2]) ||
		!ir_hott_family_view(hott, &premises[2], &phase, NULL, NULL, &bound) || phase != IR_VALUE_TYPE ||
		ir_alpha_equal(bound, premises[0].classifier) != 1) return 0;
	const struct ir_term *endpoints[2];
	for (size_t i = 0; i < 2; ++i) {
		endpoints[i] = ir_context_map_substitute(rules->boundaries->maps, &boundary.maps[i], premises[0].context, premises[0].subject);
		if (!endpoints[i]) return -1;
	}
	const struct ir_term *descriptor = hott->computation_family;
	for (size_t i = 0; descriptor && i < 3; ++i)
		descriptor = ir_application(verifier->language->graph, descriptor, i < 2 ? endpoints[i] : bound);
	const struct ir_term *acted = ir_hott_boundary_action(rules->boundaries, &boundary, premises[0].context, premises[0].subject);
	if (!descriptor || !acted) return -1;
	const struct ir_sequent result = {IR_LOCAL, premises[1].context, acted, descriptor};
	conclusion->computation = ir_hott_boundary_guard_family(rules->boundaries, &boundary, premises[0].context, source[2], &premises[2], IR_VALUE_TYPE,
		ir_sequent_term(verifier, &result));
	return conclusion->computation ? 2 : -1;
}

static int return_action(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)arguments;
	struct ir_cbpv_hott *rules = state;
	struct ir_hott_verifier *hott = rules->boundaries->hott;
	struct ir_hott_boundary_view boundary;
	const struct ir_term *source[3], *value[1];
	enum ir_judgement phase;
	if (premises[0].kind != IR_COMPUTATION || !ir_cbpv_total_f(rules->cbpv->cbpv, premises[0].classifier, source) ||
		!ir_cbpv_view(rules->cbpv->cbpv, IR_CBPV_RETURN, premises[0].subject, value) ||
		!ir_hott_boundary_match(rules->boundaries, premises[0].context, &premises[1], &boundary) ||
		!ir_same_context(&premises[1], &premises[2]) || !ir_same_context(&premises[1], &premises[3]) ||
		!ir_hott_family_view(hott, &premises[2], &phase, NULL, NULL, NULL) || phase != IR_COMPUTATION_TYPE ||
		!ir_value_judgement(&premises[3])) return 0;
	const struct ir_term *ends[2], *values[2];
	for (size_t i = 0; i < 2; ++i) {
		ends[i] = ir_context_map_substitute(rules->boundaries->maps, &boundary.maps[i], premises[0].context, premises[0].subject);
		values[i] = ir_context_map_substitute(rules->boundaries->maps, &boundary.maps[i], premises[0].context, value[0]);
		if (!ends[i] || !values[i]) return -1;
	}
	const struct ir_term *acted = ir_hott_boundary_action(rules->boundaries, &boundary, premises[0].context, premises[0].subject);
	const struct ir_term *type = ir_hott_instance(hott->hott, premises[2].subject, ends[0], ends[1]);
	const struct ir_term *acted_value = ir_hott_boundary_action(rules->boundaries, &boundary, premises[0].context, value[0]);
	const struct ir_term *acted_type = ir_hott_boundary_action(rules->boundaries, &boundary, premises[0].context, source[2]);
	const struct ir_term *value_type = acted_type ? ir_hott_instance(hott->hott, acted_type, values[0], values[1]) : NULL;
	if (!acted || !type || !acted_value || !value_type) return -1;
	const struct ir_sequent result = {IR_COMPUTATION, premises[1].context, acted, type};
	const struct ir_term *request = ir_hott_boundary_guard_family(rules->boundaries, &boundary, premises[0].context, premises[0].classifier, &premises[2], IR_COMPUTATION_TYPE,
		ir_sequent_term(verifier, &result));
	request = ir_conversion_guard(hott->conversion, request, premises[3].subject, acted_value);
	conclusion->computation = ir_conversion_guard(hott->conversion, request, premises[3].classifier, value_type);
	return conclusion->computation ? 2 : -1;
}

static int u_action(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)arguments;
	struct ir_cbpv_hott *rules = state;
	struct ir_hott_verifier *hott = rules->boundaries->hott;
	struct ir_hott_boundary_view boundary;
	const struct ir_term *computation, *source[3];
	if (premises[0].kind != IR_VALUE_TYPE || !ir_cbpv_view(rules->cbpv->cbpv, IR_CBPV_U, premises[0].subject, &computation) ||
		!ir_cbpv_total_f(rules->cbpv->cbpv, computation, source) ||
		!ir_hott_boundary_match(rules->boundaries, premises[0].context, &premises[1], &boundary) ||
		!ir_same_context(&premises[1], &premises[2]) || !ir_same_context(&premises[1], &premises[3])) return 0;
	const struct ir_term *subject = ir_hott_boundary_action(rules->boundaries, &boundary, premises[0].context, premises[0].subject);
	if (!subject) return -1;
	int result = quoted_form(rules, &premises[3], &premises[2], subject, conclusion);
	if (result != 2) return result;
	const struct ir_term *bound;
	if (!ir_hott_family_view(hott, &conclusion->sequent, NULL, NULL, NULL, &bound) || ir_alpha_equal(bound, premises[0].classifier) != 1) return 0;
	const struct ir_term *request = ir_hott_boundary_guard_family(rules->boundaries, &boundary, premises[0].context, source[2], &premises[2], IR_VALUE_TYPE, conclusion->computation);
	conclusion->computation = ir_hott_boundary_guard_family(rules->boundaries, &boundary, premises[0].context, computation, &premises[3], IR_COMPUTATION_TYPE, request);
	(void)verifier; return conclusion->computation ? 2 : -1;
}

static int thunk_action(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)arguments;
	struct ir_cbpv_hott *rules = state;
	struct ir_cbpv *cbpv = rules->cbpv->cbpv;
	struct ir_hott_verifier *hott = rules->boundaries->hott;
	struct ir_hott_boundary_view boundary;
	const struct ir_term *type, *computation;
	enum ir_judgement phase;
	if (premises[0].kind != IR_VALUE || !ir_cbpv_view(cbpv, IR_CBPV_THUNK, premises[0].subject, &computation) ||
		!ir_cbpv_view(cbpv, IR_CBPV_U, premises[0].classifier, &type) || !ir_cbpv_total_f(cbpv, type, NULL) ||
		!ir_hott_boundary_match(rules->boundaries, premises[0].context, &premises[1], &boundary) ||
		!ir_hott_family_view(hott, &premises[2], &phase, NULL, NULL, NULL) || phase != IR_VALUE_TYPE ||
		premises[3].kind != IR_COMPUTATION || !ir_same_context(&premises[1], &premises[2]) || !ir_same_context(&premises[1], &premises[3])) return 0;
	const struct ir_term *ends[2], *quotes[2];
	for (size_t i = 0; i < 2; ++i) {
		ends[i] = ir_context_map_substitute(rules->boundaries->maps, &boundary.maps[i], premises[0].context, computation);
		quotes[i] = ir_cbpv_apply(cbpv, IR_CBPV_THUNK, 1, &ends[i]);
		if (!ends[i] || !quotes[i]) return -1;
	}
	const struct ir_term *subject = ir_hott_boundary_action(rules->boundaries, &boundary, premises[0].context, premises[0].subject);
	const struct ir_term *family = ir_hott_boundary_action(rules->boundaries, &boundary, premises[0].context, type);
	const struct ir_term *acted = ir_hott_boundary_action(rules->boundaries, &boundary, premises[0].context, computation);
	const struct ir_term *classifier = ir_hott_instance(hott->hott, premises[2].subject, quotes[0], quotes[1]);
	const struct ir_term *witness_type = family ? ir_hott_instance(hott->hott, family, ends[0], ends[1]) : NULL;
	if (!subject || !acted || !classifier || !witness_type) return -1;
	conclusion->sequent = (struct ir_sequent){IR_VALUE, premises[1].context, subject, classifier};
	const struct ir_term *request = ir_hott_boundary_guard_family(rules->boundaries, &boundary, premises[0].context, premises[0].classifier, &premises[2], IR_VALUE_TYPE,
		ir_sequent_term(verifier, &conclusion->sequent));
	request = ir_conversion_guard(rules->cbpv->conversion, request, premises[3].subject, acted);
	conclusion->computation = ir_conversion_guard(rules->cbpv->conversion, request, premises[3].classifier, witness_type);
	return conclusion->computation ? 2 : -1;
}

int ir_cbpv_hott_init(struct ir_cbpv_hott *rules, struct ir_cbpv_verifier *cbpv, struct ir_hott_boundaries *boundaries)
{
	struct ir_verifier *verifier = boundaries->hott->verifier;
	if (verifier->active || cbpv->conversion != boundaries->hott->conversion || cbpv->cbpv != boundaries->hott->cbpv) return 0;
	*rules = (struct ir_cbpv_hott){.cbpv = cbpv, .boundaries = boundaries};
	rules->f = ir_verifier_register(verifier, "proof_scoped_f_v1", &proof_owner, 3, 3, rules, formation);
	rules->return_ = ir_verifier_register(verifier, "proof_scoped_return_v1", &proof_owner, 4, 4, rules, return_action);
	rules->returning = ir_verifier_register(verifier, "proof_returning_family_v1", &proof_owner, 1, 1, rules, returning);
	rules->quoted = ir_verifier_register(verifier, "proof_quoted_family_v1", &proof_owner, 2, 2, rules, quoted);
	rules->u = ir_verifier_register(verifier, "proof_scoped_u_v1", &proof_owner, 4, 4, rules, u_action);
	rules->thunk = ir_verifier_register(verifier, "proof_scoped_thunk_v1", &proof_owner, 4, 4, rules, thunk_action);
	int (*callbacks[])(void *, struct ir_verifier *, const struct ir_term *const *, const struct ir_sequent *, struct ir_conclusion *) = {trr, trl, liftr, liftl};
	const char *names[] = {"proof_returning_trr_v1", "proof_returning_trl_v1", "proof_returning_liftr_v1", "proof_returning_liftl_v1"};
	for (size_t i = 0; i < 4; ++i) {
		rules->fields[i] = ir_verifier_register(verifier, names[i], &proof_owner, 3, 3, rules, callbacks[i]);
		if (!rules->fields[i]) return 0;
	}
	return rules->f && rules->return_ && rules->returning && rules->quoted && rules->u && rules->thunk;
}
