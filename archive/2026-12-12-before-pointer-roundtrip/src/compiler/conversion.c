#include "conversion.h"
#include "memory.h"

#include <stdlib.h>
#include <string.h>

static const char control_owner, data_owner, proof_owner;

static const struct ir_term *apply(struct ir_conversion *conversion, const struct ir_term *operation,
	size_t count, const struct ir_term *const *arguments)
{
	for (size_t i = 0; operation && i < count; ++i)
		operation = ir_application(conversion->verifier->language->graph, operation, arguments[i]);
	return operation;
}

const struct ir_term *ir_conversion_request(struct ir_conversion *conversion, const struct ir_term *term)
{
	return apply(conversion, conversion->normalize, 1, &term);
}

const struct ir_term *ir_conversion_head_request(struct ir_conversion *conversion, const struct ir_term *term)
{
	return apply(conversion, conversion->head, 1, &term);
}

int ir_conversion_head(const struct ir_conversion *conversion, const struct ir_term *term, const struct ir_term **value)
{
	const struct ir_term *head, *argument;
	if (!ir_spine(term, 1, &head, &argument) || head != conversion->head_form) return 0;
	if (value) *value = argument;
	return 1;
}

int ir_conversion_normal(const struct ir_conversion *conversion, const struct ir_term *term, const struct ir_term **normal)
{
	const struct ir_term *head, *arguments[1];
	if (!ir_spine(term, 1, &head, arguments) || head != conversion->normal_form) return 0;
	if (normal) *normal = arguments[0];
	return 1;
}

const struct ir_term *ir_conversion_equal(struct ir_conversion *conversion, const struct ir_sequent *sequent,
	const struct ir_term *left, const struct ir_term *right)
{
	return ir_conversion_guard(conversion, ir_sequent_term(conversion->verifier, sequent), left, right);
}

const struct ir_term *ir_conversion_guard(struct ir_conversion *conversion, const struct ir_term *result,
	const struct ir_term *left, const struct ir_term *right)
{
	int same = ir_alpha_equal(left, right);
	if (same < 0) return NULL;
	if (!result || same) return result;
	return apply(conversion, conversion->compare, 3, (const struct ir_term *[]){result, left, right});
}

static const struct ir_term *normal_comparison(struct ir_conversion *conversion,
	const struct ir_term *result, const struct ir_term *left, const struct ir_term *right)
{
	return apply(conversion, conversion->equal, 3, (const struct ir_term *[]){result,
		ir_conversion_request(conversion, left), ir_conversion_request(conversion, right)});
}

static int compare_step(struct ir_conversion *conversion, struct ir_graph *graph,
	const struct ir_term *head, const struct ir_term *const *a, struct ir_reduction *out)
{
	int same = ir_alpha_equal(a[1], a[2]);
	if (same < 0) return -1;
	if (same) { out->term = a[0]; return 1; }
	int left = head == conversion->compare;
	const struct ir_term *next = NULL;
	int status = ir_compute_step(graph, conversion->rules, conversion->rule_count, a[left ? 1 : 2], IR_WEAK_HEAD, &next);
	if (status < 0) return status;
	if (status == 1 || head == conversion->compare_after_step || left) {
		const struct ir_term *operation = left ? (status == 1 ? conversion->compare_after_step : conversion->compare_after_stop) : conversion->compare;
		out->term = apply(conversion, operation, 3, (const struct ir_term *[]){a[0],
			left && status == 1 ? next : a[1], !left && status == 1 ? next : a[2]});
		return out->term ? 1 : -1;
	}
	/* Both head attempts stopped. Congruence can establish equality without
	 * evaluating identical residual arguments. Failure retains full conversion. */
	const struct ir_term *candidate = NULL, *l = a[1], *r = a[2];
	if (l->kind == IR_APPLICATION && r->kind == IR_APPLICATION) {
		candidate = ir_conversion_guard(conversion, a[0], l->as.application.argument, r->as.application.argument);
		candidate = candidate ? ir_conversion_guard(conversion, candidate, l->as.application.function, r->as.application.function) : NULL;
		if (!candidate) return -1;
	} else if (l->kind == IR_LAMBDA && r->kind == IR_LAMBDA) {
		const struct ir_object *key = ir_object_create(graph, IR_BINDER, NULL, NULL);
		const struct ir_term *value = key ? ir_reference(graph, key) : NULL;
		const struct ir_term *lb = value ? ir_substitute(graph, l->as.lambda.body, 1, &(struct ir_binding){l->as.lambda.binder, value}) : NULL;
		const struct ir_term *rb = value ? ir_substitute(graph, r->as.lambda.body, 1, &(struct ir_binding){r->as.lambda.binder, value}) : NULL;
		candidate = lb && rb ? ir_conversion_guard(conversion, a[0], lb, rb) : NULL;
		if (!candidate) return -1;
	}
	const struct ir_term *fallback = normal_comparison(conversion, a[0], a[1], a[2]);
	out->term = fallback && candidate ? apply(conversion, conversion->alternative, 3,
		(const struct ir_term *[]){candidate, fallback, a[0]}) : fallback;
	return out->term ? 1 : -1;
}

static int convert(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)verifier; (void)arguments;
	struct ir_conversion *conversion = state;
	if ((premises[0].kind != IR_VALUE && premises[0].kind != IR_COMPUTATION) ||
		premises[1].kind != (premises[0].kind == IR_VALUE ? IR_VALUE_TYPE : IR_COMPUTATION_TYPE) ||
		!ir_same_context(&premises[0], &premises[1])) return 0;
	struct ir_sequent result = premises[0]; result.classifier = premises[1].subject;
	conclusion->computation = ir_conversion_equal(conversion, &result, premises[0].classifier, premises[1].subject);
	return conclusion->computation ? 2 : -1;
}

static int normalize(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)arguments;
	struct ir_conversion *conversion = state;
	if (premises[0].kind == IR_CONTEXT || premises[0].kind == IR_LOCAL || premises[0].kind == IR_DATA) { conclusion->sequent = premises[0]; return 1; }
	const struct ir_term *input = (premises[0].kind == IR_VALUE_TYPE || premises[0].kind == IR_COMPUTATION_TYPE)
		? premises[0].subject : premises[0].classifier;
	conclusion->computation = apply(conversion, conversion->normalize_sequent, 2, (const struct ir_term *[]){
		ir_sequent_term(verifier, &premises[0]), ir_conversion_request(conversion, input)});
	return conclusion->computation ? 2 : -1;
}

static int reduce_subject(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)arguments;
	struct ir_conversion *conversion = state;
	if (premises[0].kind != IR_VALUE && premises[0].kind != IR_COMPUTATION) return 0;
	conclusion->computation = apply(conversion, conversion->reduce_sequent, 2, (const struct ir_term *[]){
		ir_sequent_term(verifier, &premises[0]), ir_conversion_request(conversion, premises[0].subject)});
	return conclusion->computation ? 2 : -1;
}

static int head_subject(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)arguments;
	struct ir_conversion *conversion = state;
	if (premises[0].kind != IR_VALUE && premises[0].kind != IR_COMPUTATION) return 0;
	conclusion->computation = apply(conversion, conversion->head_sequent, 2, (const struct ir_term *[]){
		ir_sequent_term(verifier, &premises[0]), ir_conversion_head_request(conversion, premises[0].subject)});
	return conclusion->computation ? 2 : -1;
}

static int step_subject(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)arguments;
	struct ir_conversion *conversion = state;
	if (premises[0].kind != IR_VALUE && premises[0].kind != IR_COMPUTATION) return 0;
	const struct ir_term *sequent = ir_sequent_term(verifier, &premises[0]);
	conclusion->computation = sequent ? apply(conversion, conversion->step_sequent, 1, &sequent) : NULL;
	return conclusion->computation ? 2 : -1;
}

static int reduce(void *state, struct ir_graph *graph, const struct ir_term *term, struct ir_reduction *out)
{
	struct ir_conversion *conversion = state;
	struct ir_verifier *verifier = conversion->verifier;
	const struct ir_term *head, *arguments[3], *left, *right;
	if (ir_spine(term, 3, &head, arguments) && (head == conversion->compare ||
		head == conversion->compare_after_step || head == conversion->compare_after_stop))
		return compare_step(conversion, graph, head, arguments, out);
	if (ir_spine(term, 3, &head, arguments) && head == conversion->alternative) {
		if (arguments[0] == arguments[2]) { out->term = arguments[2]; return 1; }
		out->argument = 0; out->invalid = arguments[1]; return 2;
	}
	if (ir_spine(term, 1, &head, arguments) && head == conversion->step_sequent) {
		struct ir_sequent sequent;
		if (!ir_sequent_view(verifier, arguments[0], &sequent) ||
			(sequent.kind != IR_VALUE && sequent.kind != IR_COMPUTATION)) return -1;
		const struct ir_term *next = NULL;
		int status = ir_compute_step(graph, conversion->rules, conversion->rule_count, sequent.subject, IR_WEAK_HEAD, &next);
		if (status == 2) return 3;
		if (status != 1) return status < 0 ? status : -1;
		sequent.subject = next;
		out->term = ir_sequent_term(verifier, &sequent); return out->term ? 1 : -1;
	}
	if (ir_spine(term, 1, &head, arguments) && (head == conversion->normalize || head == conversion->head)) {
		int weak = head == conversion->head;
		const struct ir_term *next = NULL;
		/* One common-engine contraction, never an unbounded nested evaluator.
		 * The pure registry cannot dispatch checking or normalization controls. */
		int action = ir_compute_step(graph, conversion->rules, conversion->rule_count, arguments[0],
			weak ? IR_WEAK_HEAD : IR_NORMAL_FORM, &next);
		if (action < 0) return action;
		if (action == 2) return 3;
		out->term = action ? (weak ? ir_conversion_head_request(conversion, next) : ir_conversion_request(conversion, next))
			: apply(conversion, weak ? conversion->head_form : conversion->normal_form, 1, arguments);
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 3, &head, arguments) && head == conversion->equal) {
		if (!ir_conversion_normal(conversion, arguments[1], &left)) { out->argument = 1; return 2; }
		if (!ir_conversion_normal(conversion, arguments[2], &right)) { out->argument = 2; return 2; }
		if (ir_alpha_equal(left, right) != 1) return -1;
		out->term = arguments[0]; return 1;
	}
	if (ir_spine(term, 2, &head, arguments) && (head == conversion->normalize_sequent ||
		head == conversion->reduce_sequent || head == conversion->head_sequent)) {
		int ready = head == conversion->head_sequent ? ir_conversion_head(conversion, arguments[1], &left)
			: ir_conversion_normal(conversion, arguments[1], &left);
		if (!ready) { out->argument = 1; return 2; }
		struct ir_sequent sequent;
		if (!ir_sequent_view(verifier, arguments[0], &sequent) ||
			sequent.kind == IR_CONTEXT || sequent.kind == IR_LOCAL || sequent.kind == IR_DATA) return -1;
		if (head == conversion->reduce_sequent || head == conversion->head_sequent) {
			if (sequent.kind != IR_VALUE && sequent.kind != IR_COMPUTATION) return -1;
			sequent.subject = left;
		} else if (sequent.kind == IR_VALUE_TYPE || sequent.kind == IR_COMPUTATION_TYPE) sequent.subject = left;
		else sequent.classifier = left;
		out->term = ir_sequent_term(verifier, &sequent); return out->term ? 1 : -1;
	}
	return 0;
}

static const struct ir_term *intrinsic(struct ir_conversion *conversion, const char *name, const void *owner)
{
	struct ir_language *language = conversion->verifier->language;
	const struct ir_object *object = ir_object_create(language->graph, IR_SEMANTIC, owner, NULL);
	const struct ir_term *term = object ? ir_reference(language->graph, object) : NULL;
	return term && ir_language_register(language, name, term) ? term : NULL;
}

int ir_conversion_init(struct ir_conversion *conversion, struct ir_verifier *verifier, size_t count, const struct ir_rule *rules)
{
	if (!conversion || !verifier || verifier->active || (count && !rules) || count > SIZE_MAX/sizeof(*rules)) return 0;
	*conversion = (struct ir_conversion){.verifier = verifier};
	for (size_t i = 0; i < count; ++i) {
		if (!rules[i].owner || !rules[i].reduce || rules[i].owner == &control_owner) return 0;
		for (size_t j = 0; j < i; ++j) if (rules[j].owner == rules[i].owner) return 0;
		for (size_t j = 0; j < verifier->computation_count; ++j)
			if (rules[i].owner == verifier->computations[j].owner) return 0;
	}
	conversion->rules = count ? ir_malloc(count*sizeof(*rules)) : NULL;
	if (count && !conversion->rules) return 0;
	if (count) memcpy(conversion->rules, rules, count*sizeof(*rules));
	conversion->rule_count = count;
	conversion->normalize = intrinsic(conversion, "normalize_v1", &control_owner);
	conversion->normal_form = intrinsic(conversion, "normal_form_v1", &data_owner);
	conversion->equal = intrinsic(conversion, "fixed_equal_v1", &control_owner);
	conversion->normalize_sequent = intrinsic(conversion, "normalize_sequent_v1", &control_owner);
	conversion->reduce_sequent = intrinsic(conversion, "reduce_sequent_v1", &control_owner);
	conversion->head = intrinsic(conversion, "head_v1", &control_owner);
	conversion->head_form = intrinsic(conversion, "head_form_v1", &data_owner);
	conversion->head_sequent = intrinsic(conversion, "head_sequent_v1", &control_owner);
	conversion->step_sequent = intrinsic(conversion, "step_sequent_v1", &control_owner);
	conversion->compare = intrinsic(conversion, "compare_left_v1", &control_owner);
	conversion->compare_after_step = intrinsic(conversion, "compare_right_after_step_v1", &control_owner);
	conversion->compare_after_stop = intrinsic(conversion, "compare_right_after_stop_v1", &control_owner);
	conversion->alternative = intrinsic(conversion, "compare_alternative_v1", &control_owner);
	conversion->proof_convert = ir_verifier_register(verifier, "proof_convert_v1", &proof_owner, 2, 2, conversion, convert);
	conversion->proof_normalize = ir_verifier_register(verifier, "proof_normalize_v1", &proof_owner, 1, 1, conversion, normalize);
	conversion->proof_reduce = ir_verifier_register(verifier, "proof_reduce_v1", &proof_owner, 1, 1, conversion, reduce_subject);
	conversion->proof_head = ir_verifier_register(verifier, "proof_head_v1", &proof_owner, 1, 1, conversion, head_subject);
	conversion->proof_step = ir_verifier_register(verifier, "proof_step_v1", &proof_owner, 1, 1, conversion, step_subject);
	return conversion->normalize && conversion->normal_form && conversion->equal && conversion->normalize_sequent &&
		conversion->reduce_sequent && conversion->head && conversion->head_form && conversion->head_sequent &&
		conversion->proof_convert && conversion->proof_normalize && conversion->proof_reduce && conversion->proof_head &&
		conversion->step_sequent && conversion->proof_step &&
		conversion->compare && conversion->compare_after_step && conversion->compare_after_stop && conversion->alternative &&
		ir_verifier_compute(verifier, ir_conversion_rule(conversion));
}

int ir_conversion_destroy(struct ir_conversion *conversion)
{
	if (conversion->verifier && conversion->verifier->active) return 0;
	free(conversion->rules); *conversion = (struct ir_conversion){0}; return 1;
}

struct ir_rule ir_conversion_rule(struct ir_conversion *conversion) { return (struct ir_rule){&control_owner, conversion, reduce}; }
