#include "pi_family.h"

static const char family_owner, proof_owner;

static const struct ir_term *apply(struct ir_graph *graph, const struct ir_term *term,
	size_t count, const struct ir_term *const *arguments)
{
	for (size_t i = 0; term && i < count; ++i) term = ir_application(graph, term, arguments[i]);
	return term;
}

struct family_frame {
	const struct ir_term *context, *types[3];
	const struct ir_object *binders[3];
};

static int frame_view(struct ir_verifier *verifier, const struct ir_term *context, struct family_frame *frame)
{
	for (size_t i = 3; i; --i)
		if (!ir_context_view(verifier, context, &context, &frame->types[i - 1], &frame->binders[i - 1])) return 0;
	frame->context = context; return 1;
}

static int form(struct ir_pi_families *rules, const struct ir_sequent *domain_family,
	const struct ir_sequent *codomain_family, const struct ir_term *subject, struct ir_conclusion *conclusion)
{
	struct ir_verifier *verifier = rules->hott->verifier;
	enum ir_judgement phase;
	const struct ir_term *domain[2], *codomain[2], *bounds[2];
	if (!ir_hott_family_view(rules->hott, domain_family, &phase, &domain[0], &domain[1], &bounds[0]) || phase != IR_VALUE_TYPE ||
		!ir_hott_family_view(rules->hott, codomain_family, &phase, &codomain[0], &codomain[1], &bounds[1]) || phase != IR_COMPUTATION_TYPE) return 0;
	struct family_frame frame;
	if (!frame_view(verifier, codomain_family->context, &frame) || ir_alpha_equal(frame.context, domain_family->context) != 1 ||
		ir_free_occurs(codomain[0], frame.binders[1]) != 0 || ir_free_occurs(codomain[0], frame.binders[2]) != 0 ||
		ir_free_occurs(codomain[1], frame.binders[0]) != 0 || ir_free_occurs(codomain[1], frame.binders[2]) != 0) return 0;
	struct ir_graph *graph = verifier->language->graph;
	if (!subject) {
		const struct ir_term *abstract = codomain_family->subject;
		for (size_t i = 3; abstract && i; --i) abstract = ir_lambda(graph, frame.binders[i - 1], abstract);
		subject = abstract ? apply(graph, rules->family, 4, (const struct ir_term *[]){domain[0], domain[1], domain_family->subject, abstract}) : NULL;
	}
	const struct ir_term *endpoints[2];
	for (size_t i = 0; i < 2; ++i) endpoints[i] = ir_pi_type(rules->pi, domain[i], frame.binders[i], codomain[i]);
	const struct ir_term *bound = ir_universe_max(rules->pi, bounds[0], bounds[1]);
	const struct ir_term *descriptor = apply(graph, rules->hott->computation_family, 3, (const struct ir_term *[]){endpoints[0], endpoints[1], bound});
	const struct ir_term *relation = ir_hott_instance(rules->hott->hott, domain_family->subject,
		ir_reference(graph, frame.binders[0]), ir_reference(graph, frame.binders[1]));
	if (!subject || !endpoints[0] || !endpoints[1] || !bound || !descriptor || !relation) return -1;
	conclusion->sequent = (struct ir_sequent){IR_LOCAL, frame.context, subject, descriptor};
	const struct ir_term *request = ir_conversion_equal(rules->hott->conversion, &conclusion->sequent, frame.types[2], relation);
	for (size_t i = 0; request && i < 2; ++i)
		request = ir_conversion_guard(rules->hott->conversion, request, frame.types[i], domain[i]);
	conclusion->computation = request; return request ? 2 : -1;
}

static int formation(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)verifier; (void)arguments;
	return form(state, &premises[0], &premises[1], NULL, conclusion);
}

static int boundary_frame(struct ir_pi_families *rules, const struct ir_sequent *source,
	const struct ir_term *domain, const struct ir_object *binder, const struct ir_sequent *boundary,
	const struct ir_sequent *extended, const struct ir_term *destination,
	struct ir_hott_boundary_view *base, struct ir_hott_boundary_view *child, struct family_frame *frame)
{
	struct ir_verifier *verifier = rules->hott->verifier;
	const struct ir_term *context = ir_context_extend(verifier, source->context, domain, binder);
	return context && frame_view(verifier, destination, frame) && ir_alpha_equal(frame->context, boundary->context) == 1 &&
		ir_alpha_equal(extended->context, destination) == 1 &&
		ir_hott_boundary_match(rules->boundaries, source->context, boundary, base) &&
		ir_hott_boundary_match(rules->boundaries, context, extended, child);
}

static const struct ir_term *guard_frame(struct ir_pi_families *rules, const struct ir_term *context,
	const struct ir_term *domain, const struct ir_hott_boundary_view *base, const struct ir_hott_boundary_view *child,
	const struct family_frame *frame, const struct ir_term *request)
{
	struct ir_graph *graph = rules->hott->verifier->language->graph;
	const struct ir_term *values[3];
	for (size_t i = 0; i < 3; ++i) {
		values[i] = ir_reference(graph, frame->binders[i]);
		if (!values[i]) return NULL;
	}
	const struct ir_term *environment = ir_hott_boundary(rules->hott->hott, base->environment, values[0], values[1], values[2]);
	const struct ir_term *acted = ir_hott_boundary_action(rules->boundaries, base, context, domain);
	const struct ir_term *relation = acted ? ir_hott_instance(rules->hott->hott, acted, values[0], values[1]) : NULL;
	if (!environment || !relation) return NULL;
	struct ir_conversion *conversion = rules->hott->conversion;
	request = ir_conversion_guard(conversion, request, child->environment, environment);
	request = ir_conversion_guard(conversion, request, frame->types[2], relation);
	for (size_t i = 0; request && i < 2; ++i) {
		const struct ir_term *expected = ir_context_map_substitute(rules->boundaries->maps, &base->maps[i], context, domain);
		if (!expected) return NULL;
		request = ir_conversion_guard(conversion, request, frame->types[i], expected);
	}
	return request;
}

static int scoped(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)arguments;
	struct ir_pi_families *rules = state;
	const struct ir_term *domain, *codomain; const struct ir_object *binder;
	struct ir_hott_boundary_view base, child; struct family_frame frame;
	if (premises[0].kind != IR_COMPUTATION_TYPE || !ir_pi_view(rules->pi, premises[0].subject, &domain, &binder, &codomain) ||
		!ir_same_context(&premises[1], &premises[2]) ||
		!boundary_frame(rules, &premises[0], domain, binder, &premises[1], &premises[3], premises[4].context, &base, &child, &frame)) return 0;
	const struct ir_term *acted = ir_hott_boundary_action(rules->boundaries, &base, premises[0].context, premises[0].subject);
	if (!acted) return -1;
	int result = form(rules, &premises[2], &premises[4], acted, conclusion);
	if (result != 2) return result;
	const struct ir_term *bound;
	if (!ir_hott_family_view(rules->hott, &conclusion->sequent, NULL, NULL, NULL, &bound)) return 0;
	const struct ir_term *context = ir_context_extend(verifier, premises[0].context, domain, binder);
	if (!context) return -1;
	const struct ir_term *request = ir_conversion_guard(rules->hott->conversion, conclusion->computation, bound, premises[0].classifier);
	request = ir_hott_boundary_guard_family(rules->boundaries, &base, premises[0].context, domain, &premises[2], IR_VALUE_TYPE, request);
	request = ir_hott_boundary_guard_family(rules->boundaries, &child, context, codomain, &premises[4], IR_COMPUTATION_TYPE, request);
	request = ir_hott_boundary_guard_family(rules->boundaries, &base, premises[0].context, premises[0].subject, &conclusion->sequent, IR_COMPUTATION_TYPE, request);
	conclusion->computation = guard_frame(rules, premises[0].context, domain, &base, &child, &frame, request);
	return conclusion->computation ? 2 : -1;
}

static int lambda(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)arguments;
	struct ir_pi_families *rules = state;
	const struct ir_term *domain, *body, *codomain; const struct ir_object *binder, *type_binder;
	struct ir_hott_boundary_view base, child; struct family_frame frame;
	if (premises[0].kind != IR_COMPUTATION || !ir_typed_lambda_view(rules->pi, premises[0].subject, &domain, &binder, &body) ||
		!ir_pi_view(rules->pi, premises[0].classifier, NULL, &type_binder, &codomain) ||
		!ir_same_context(&premises[1], &premises[2]) || premises[4].kind != IR_COMPUTATION ||
		!boundary_frame(rules, &premises[0], domain, binder, &premises[1], &premises[3], premises[4].context, &base, &child, &frame)) return 0;
	codomain = ir_substitute(verifier->language->graph, codomain, 1, &(struct ir_binding){type_binder, ir_reference(verifier->language->graph, binder)});
	const struct ir_term *context = ir_context_extend(verifier, premises[0].context, domain, binder);
	if (!context || !codomain) return -1;
	const struct ir_term *acted_body = ir_hott_boundary_action(rules->boundaries, &child, context, body);
	const struct ir_term *acted_type = codomain ? ir_hott_boundary_action(rules->boundaries, &child, context, codomain) : NULL;
	const struct ir_term *endpoints[2], *ends[2];
	for (size_t i = 0; i < 2; ++i) {
		endpoints[i] = ir_context_map_substitute(rules->boundaries->maps, &child.maps[i], context, body);
		ends[i] = ir_context_map_substitute(rules->boundaries->maps, &base.maps[i], premises[0].context, premises[0].subject);
		if (!endpoints[i] || !ends[i]) return -1;
	}
	const struct ir_term *body_type = acted_type ? ir_hott_instance(rules->hott->hott, acted_type, endpoints[0], endpoints[1]) : NULL;
	const struct ir_term *subject = ir_hott_boundary_action(rules->boundaries, &base, premises[0].context, premises[0].subject);
	const struct ir_term *type = ir_hott_instance(rules->hott->hott, premises[2].subject, ends[0], ends[1]);
	if (!codomain || !acted_body || !body_type || !subject || !type) return -1;
	conclusion->sequent = (struct ir_sequent){IR_COMPUTATION, premises[1].context, subject, type};
	const struct ir_term *request = ir_sequent_term(verifier, &conclusion->sequent);
	request = ir_hott_boundary_guard_family(rules->boundaries, &base, premises[0].context, premises[0].classifier, &premises[2], IR_COMPUTATION_TYPE, request);
	request = ir_conversion_guard(rules->hott->conversion, request, premises[4].subject, acted_body);
	request = ir_conversion_guard(rules->hott->conversion, request, premises[4].classifier, body_type);
	conclusion->computation = guard_frame(rules, premises[0].context, domain, &base, &child, &frame, request);
	return conclusion->computation ? 2 : -1;
}


static int reduce(void *state, struct ir_graph *graph, const struct ir_term *term, struct ir_reduction *out)
{
	struct ir_pi_families *rules = state;
	const struct ir_term *head, *arguments[6];
	if (!ir_spine(term, 6, &head, arguments) || head != rules->family) return 0;
	const struct ir_term *closure = arguments[3];
	for (size_t i = 0; i < 3; ++i) {
		if (closure->kind != IR_LAMBDA) return 0;
		closure = closure->as.lambda.body;
	}
	const struct ir_object *binders[3]; const struct ir_term *values[3];
	for (size_t i = 0; i < 3; ++i) {
		binders[i] = ir_object_create(graph, IR_BINDER, NULL, NULL);
		values[i] = binders[i] ? ir_reference(graph, binders[i]) : NULL;
		if (!values[i]) return -1;
	}
	const struct ir_term *relation = apply(graph, arguments[2], 2, values);
	const struct ir_term *body = apply(graph, arguments[3], 3, values);
	body = apply(graph, body, 2, (const struct ir_term *[]){ir_application(graph, arguments[4], values[0]), ir_application(graph, arguments[5], values[1])});
	if (!relation || !body) return -1;
	out->term = ir_pi_telescope(rules->pi, 0, 3, (const struct ir_term *[]){arguments[0], arguments[1], relation}, binders, body);
	return out->term ? 1 : -1;
}

int ir_pi_families_init(struct ir_pi_families *rules, struct ir_pi *pi)
{
	*rules = (struct ir_pi_families){.pi = pi};
	const struct ir_object *object = ir_object_create(pi->language->graph, IR_SEMANTIC, &family_owner, NULL);
	rules->family = object ? ir_reference(pi->language->graph, object) : NULL;
	return rules->family && ir_language_register(pi->language, "pi_family_v1", rules->family);
}

int ir_pi_families_verify_init(struct ir_pi_families *rules, struct ir_hott_boundaries *boundaries)
{
	struct ir_hott_verifier *hott = boundaries->hott;
	if (rules->hott || hott->verifier->active || rules->pi != hott->pi) return 0;
	rules->hott = hott; rules->boundaries = boundaries;
	rules->proof = ir_verifier_register(hott->verifier, "proof_pi_family_v1", &proof_owner, 2, 2, rules, formation);
	rules->scoped = ir_verifier_register(hott->verifier, "proof_scoped_pi_v1", &proof_owner, 5, 5, rules, scoped);
	rules->lambda = ir_verifier_register(hott->verifier, "proof_scoped_lambda_v1", &proof_owner, 5, 5, rules, lambda);
	return rules->proof && rules->scoped && rules->lambda;
}

struct ir_rule ir_pi_family_rule(struct ir_pi_families *rules)
{
	return (struct ir_rule){&family_owner, rules, reduce};
}
