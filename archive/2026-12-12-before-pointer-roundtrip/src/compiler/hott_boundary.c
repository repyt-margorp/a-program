#include "hott_boundary.h"

static const char data_owner, proof_owner;

static const struct ir_term *apply(struct ir_hott_boundaries *rules, const struct ir_term *operation,
	size_t count, const struct ir_term *const *arguments)
{
	for (size_t i = 0; operation && i < count; ++i)
		operation = ir_application(rules->hott->verifier->language->graph, operation, arguments[i]);
	return operation;
}

static const struct ir_term *body(const struct ir_term *abstraction)
{
	while (abstraction->kind == IR_LAMBDA) abstraction = abstraction->as.lambda.body;
	return abstraction;
}

static int map_pop(struct ir_context_maps *maps, const struct ir_term *term, const struct ir_term **previous, const struct ir_term **value)
{
	const struct ir_term *head, *arguments[2];
	if (!ir_spine(term, 2, &head, arguments) || head != maps->push) return 0;
	*previous = arguments[0]; *value = arguments[1]; return 1;
}

static int boundary_pop(struct ir_hott *hott, const struct ir_term *term, const struct ir_term **arguments)
{
	const struct ir_term *head;
	return ir_spine(term, 4, &head, arguments) && head == hott->boundary;
}

int ir_hott_boundary_view(struct ir_hott_boundaries *rules, const struct ir_sequent *sequent, struct ir_hott_boundary_view *output)
{
	const struct ir_term *head, *arguments[3];
	if (sequent->kind != IR_LOCAL || !ir_spine(sequent->classifier, 3, &head, arguments) || head != rules->classifier) return 0;
	const struct ir_term *description = apply(rules, rules->maps->classifier, 1, arguments);
	if (!description) return 0;
	struct ir_hott_boundary_view view = {.source = arguments[0], .environment = sequent->subject,
		.maps = {{IR_LOCAL, sequent->context, arguments[1], description}, {IR_LOCAL, sequent->context, arguments[2], description}}};
	if (!ir_context_map_view(rules->maps, &view.maps[0], NULL)) return 0;
	const struct ir_term *context = body(view.source), *environment = view.environment;
	const struct ir_term *values[] = {arguments[1], arguments[2]};
	while (context != rules->maps->verifier->empty_context) {
		const struct ir_term *parent, *entry[4], *mapped[2];
		if (!ir_context_view(rules->maps->verifier, context, &parent, NULL, NULL) || !boundary_pop(rules->hott->hott, environment, entry)) return 0;
		for (size_t i = 0; i < 2; ++i)
			if (!map_pop(rules->maps, values[i], &values[i], &mapped[i]) || ir_alpha_equal(entry[i + 1], mapped[i]) != 1) return 0;
		context = parent; environment = entry[0];
	}
	if (environment != rules->hott->hott->empty || values[0] != rules->maps->empty || values[1] != rules->maps->empty) return 0;
	if (output) *output = view;
	return 1;
}

int ir_hott_boundary_match(struct ir_hott_boundaries *rules, const struct ir_term *context,
	const struct ir_sequent *boundary, struct ir_hott_boundary_view *output)
{
	struct ir_hott_boundary_view view;
	if (!ir_hott_boundary_view(rules, boundary, &view)) return 0;
	const struct ir_term *source = ir_context_abstract(rules->maps->verifier, context);
	if (!source || ir_alpha_equal(source, view.source) != 1) return 0;
	if (output) *output = view;
	return 1;
}

const struct ir_term *ir_hott_boundary_action(struct ir_hott_boundaries *rules, const struct ir_hott_boundary_view *view,
	const struct ir_term *context, const struct ir_term *term)
{
	const struct ir_term *abstraction = ir_context_abstract_term(rules->maps->verifier, context, term);
	return abstraction ? ir_hott_scoped(rules->hott->hott, view->environment, abstraction) : NULL;
}

const struct ir_term *ir_hott_boundary_guard_family(struct ir_hott_boundaries *rules, const struct ir_hott_boundary_view *boundary,
	const struct ir_term *context, const struct ir_term *type, const struct ir_sequent *family,
	enum ir_judgement phase, const struct ir_term *request)
{
	const struct ir_term *endpoints[2]; enum ir_judgement actual;
	if (!ir_hott_family_view(rules->hott, family, &actual, &endpoints[0], &endpoints[1], NULL) || actual != phase) return NULL;
	const struct ir_term *prescribed = ir_hott_boundary_action(rules, boundary, context, type);
	if (!prescribed) return NULL;
	request = ir_conversion_guard(rules->hott->conversion, request, family->subject, prescribed);
	for (size_t i = 0; request && i < 2; ++i) {
		const struct ir_term *expected = ir_context_map_substitute(rules->maps, &boundary->maps[i], context, type);
		if (!expected) return NULL;
		request = ir_conversion_guard(rules->hott->conversion, request, endpoints[i], expected);
	}
	return request;
}

static int independent(struct ir_verifier *verifier, const struct ir_term *context, const struct ir_term *term)
{
	while (context != verifier->empty_context) {
		const struct ir_term *parent; const struct ir_object *binder;
		if (!ir_context_view(verifier, context, &parent, NULL, &binder) || ir_free_occurs(term, binder) != 0) return 0;
		context = parent;
	}
	return 1;
}

static const struct ir_term *center(struct ir_hott_boundaries *rules, const struct ir_term *context,
	const struct ir_term *environment, const struct ir_object *variable)
{
	while (context != rules->maps->verifier->empty_context) {
		const struct ir_term *parent, *entry[4]; const struct ir_object *binder;
		if (!ir_context_view(rules->maps->verifier, context, &parent, NULL, &binder) ||
			!boundary_pop(rules->hott->hott, environment, entry)) return NULL;
		if (binder == variable) return entry[3];
		context = parent; environment = entry[0];
	}
	return NULL;
}

static int empty(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)arguments;
	struct ir_hott_boundaries *rules = state;
	if (premises[0].kind != IR_CONTEXT) return 0;
	const struct ir_term *description = apply(rules, rules->classifier, 3,
		(const struct ir_term *[]){verifier->empty_context, rules->maps->empty, rules->maps->empty});
	if (!description) return -1;
	conclusion->sequent = (struct ir_sequent){IR_LOCAL, premises[0].subject, rules->hott->hott->empty, description}; return 1;
}

static int project(struct ir_hott_boundaries *rules, const struct ir_sequent *premises, struct ir_conclusion *conclusion, size_t side)
{
	struct ir_hott_boundary_view view;
	if (!ir_hott_boundary_view(rules, &premises[0], &view)) return 0;
	conclusion->sequent = view.maps[side]; return 1;
}

static int left(void *s, struct ir_verifier *v, const struct ir_term *const *a, const struct ir_sequent *p, struct ir_conclusion *r)
{ (void)v; (void)a; return project(s, p, r, 0); }
static int right(void *s, struct ir_verifier *v, const struct ir_term *const *a, const struct ir_sequent *p, struct ir_conclusion *r)
{ (void)v; (void)a; return project(s, p, r, 1); }

static int extend(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)arguments;
	struct ir_hott_boundaries *rules = state;
	struct ir_hott_boundary_view prefix;
	const struct ir_term *domains[2], *previous[2], *values[2];
	if (!ir_hott_boundary_view(rules, &premises[0], &prefix)) return 0;
	for (size_t i = 0; i < 2; ++i)
		if (!ir_context_map_view(rules->maps, &premises[i + 1], &domains[i]) || !ir_same_context(&premises[0], &premises[i + 1]) ||
			!map_pop(rules->maps, premises[i + 1].subject, &previous[i], &values[i]) || ir_alpha_equal(previous[i], prefix.maps[i].subject) != 1) return 0;
	if (ir_alpha_equal(domains[0], domains[1]) != 1) return 0;
	const struct ir_term *parent, *type;
	if (!ir_context_view(verifier, body(domains[0]), &parent, &type, NULL)) return 0;
	const struct ir_term *parent_telescope = ir_context_abstract(verifier, parent);
	if (!parent_telescope || ir_alpha_equal(parent_telescope, prefix.source) != 1) return 0;
	enum ir_judgement phase;
	if (!ir_hott_family_view(rules->hott, &premises[3], &phase, NULL, NULL, NULL) || phase != IR_VALUE_TYPE ||
		!ir_same_context(&premises[0], &premises[3]) || !ir_value_judgement(&premises[4]) || !ir_same_context(&premises[0], &premises[4])) return 0;
	const struct ir_term *environment = ir_hott_boundary(rules->hott->hott, prefix.environment, values[0], values[1], premises[4].subject);
	const struct ir_term *description = apply(rules, rules->classifier, 3, (const struct ir_term *[]){domains[0], premises[1].subject, premises[2].subject});
	if (!environment || !description) return -1;
	const struct ir_sequent result = {IR_LOCAL, premises[0].context, environment, description};
	struct ir_conversion *conversion = rules->hott->conversion;
	const struct ir_term *instance = ir_hott_instance(rules->hott->hott, premises[3].subject, values[0], values[1]);
	const struct ir_term *request = instance ? ir_conversion_equal(conversion, &result, premises[4].classifier, instance) : NULL;
	request = ir_hott_boundary_guard_family(rules, &prefix, parent, type, &premises[3], IR_VALUE_TYPE, request);
	conclusion->computation = request; return request ? 2 : -1;
}

static int scope(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)arguments;
	struct ir_hott_boundaries *rules = state;
	struct ir_hott_boundary_view view;
	if (!ir_hott_boundary_match(rules, premises[0].context, &premises[1], &view)) return 0;
	const struct ir_term *term = premises[0].subject, *context = premises[0].context;
	int variable = term->kind == IR_REFERENCE && term->as.reference->kind == IR_BINDER && center(rules, context, view.environment, term->as.reference);
	int constant = independent(verifier, context, term);
	if (!variable && !constant) return 0;
	const struct ir_term *acted = ir_hott_boundary_action(rules, &view, context, term);
	if (!acted) return -1;
	if (premises[0].kind == IR_VALUE_TYPE || premises[0].kind == IR_COMPUTATION_TYPE) {
		if ((!constant && premises[0].kind != IR_VALUE_TYPE) || !ir_universe_level(premises[0].classifier, NULL)) return 0;
		const struct ir_term *left = ir_context_map_substitute(rules->maps, &view.maps[0], context, term);
		const struct ir_term *right = ir_context_map_substitute(rules->maps, &view.maps[1], context, term);
		const struct ir_term *descriptor = apply(rules, premises[0].kind == IR_VALUE_TYPE ? rules->hott->value_family : rules->hott->computation_family,
			3, (const struct ir_term *[]){left, right, premises[0].classifier});
		if (!left || !right || !descriptor) return -1;
		conclusion->sequent = (struct ir_sequent){IR_LOCAL, premises[1].context, acted, descriptor}; return 1;
	}
	if (premises[0].kind != IR_VALUE || (constant && !independent(verifier, context, premises[0].classifier))) return 0;
	const struct ir_term *type = ir_hott_boundary_action(rules, &view, context, premises[0].classifier);
	const struct ir_term *left = ir_context_map_substitute(rules->maps, &view.maps[0], context, term);
	const struct ir_term *right = ir_context_map_substitute(rules->maps, &view.maps[1], context, term);
	const struct ir_term *instance = type && left && right ? ir_hott_instance(rules->hott->hott, type, left, right) : NULL;
	if (!instance) return -1;
	conclusion->sequent = (struct ir_sequent){IR_VALUE, premises[1].context, acted, instance}; return 1;
}

/* A candidate derivation supplies the witness; this rule checks only its
 * prescribed scoped subject/classifier, without another application checker. */
static int witness(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)arguments;
	struct ir_hott_boundaries *rules = state;
	struct ir_hott_boundary_view boundary;
	if ((premises[0].kind != IR_VALUE && premises[0].kind != IR_COMPUTATION) || premises[3].kind != premises[0].kind ||
		!ir_same_context(&premises[1], &premises[2]) || !ir_same_context(&premises[1], &premises[3]) ||
		!ir_hott_boundary_match(rules, premises[0].context, &premises[1], &boundary)) return 0;
	const struct ir_term *subject = ir_hott_boundary_action(rules, &boundary, premises[0].context, premises[0].subject);
	const struct ir_term *ends[2];
	for (size_t i = 0; i < 2; ++i) ends[i] = ir_context_map_substitute(rules->maps, &boundary.maps[i], premises[0].context, premises[0].subject);
	const struct ir_term *type = ends[0] && ends[1] ? ir_hott_instance(rules->hott->hott, premises[2].subject, ends[0], ends[1]) : NULL;
	if (!subject || !type) return -1;
	conclusion->sequent = (struct ir_sequent){premises[0].kind, premises[1].context, subject, type};
	const struct ir_term *request = ir_sequent_term(verifier, &conclusion->sequent);
	request = ir_hott_boundary_guard_family(rules, &boundary, premises[0].context, premises[0].classifier, &premises[2],
		premises[0].kind == IR_VALUE ? IR_VALUE_TYPE : IR_COMPUTATION_TYPE, request);
	request = ir_conversion_guard(rules->hott->conversion, request, premises[3].subject, subject);
	conclusion->computation = ir_conversion_guard(rules->hott->conversion, request, premises[3].classifier, type);
	return conclusion->computation ? 2 : -1;
}

int ir_hott_boundaries_init(struct ir_hott_boundaries *rules, struct ir_hott_verifier *hott, struct ir_context_maps *maps)
{
	struct ir_verifier *verifier = hott->verifier;
	if (verifier->active || maps->verifier != verifier) return 0;
	*rules = (struct ir_hott_boundaries){.hott = hott, .maps = maps};
	const struct ir_object *object = ir_object_create(verifier->language->graph, IR_SEMANTIC, &data_owner, NULL);
	rules->classifier = object ? ir_reference(verifier->language->graph, object) : NULL;
	if (!rules->classifier || !ir_language_register(verifier->language, "boundary_context_v1", rules->classifier)) return 0;
	rules->proof_empty = ir_verifier_register(verifier, "proof_boundary_empty_v1", &proof_owner, 1, 1, rules, empty);
	rules->proof_extend = ir_verifier_register(verifier, "proof_boundary_extend_v1", &proof_owner, 5, 5, rules, extend);
	rules->proof_left = ir_verifier_register(verifier, "proof_boundary_left_v1", &proof_owner, 1, 1, rules, left);
	rules->proof_right = ir_verifier_register(verifier, "proof_boundary_right_v1", &proof_owner, 1, 1, rules, right);
	rules->proof_scope = ir_verifier_register(verifier, "proof_scoped_action_v1", &proof_owner, 2, 2, rules, scope);
	rules->proof_witness = ir_verifier_register(verifier, "proof_scoped_witness_v1", &proof_owner, 4, 4, rules, witness);
	return rules->proof_empty && rules->proof_extend && rules->proof_left && rules->proof_right && rules->proof_scope && rules->proof_witness;
}
