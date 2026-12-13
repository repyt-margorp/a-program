#include "datatype_hott.h"
#include "datatype_relation.h"

static const char proof_owner;

static int fixed_family(const struct ir_action_scope *scope, const struct ir_term *family)
{
	for (size_t i = 0; i < scope->count; ++i) {
		int occurs = ir_free_occurs(family, scope->boundaries[i].binder);
		if (occurs) return occurs < 0 ? -1 : 0;
	}
	return 1;
}

/* Constructor application action is ordinary application action. Unfolding
 * the constructor itself delegates its dependent telescope to Pi/CBPV. */
static int action_shape(struct ir_datatypes *data, const struct ir_action_scope *scope)
{
	const struct ir_term *head, *a[4], *family;
	if (scope->left && ir_datatype_type_view(data, scope->body, &family, NULL)) {
		int fixed = fixed_family(scope, family);
		return fixed == 1 ? 6 : fixed < 0 ? -1 : 0;
	}
	if (ir_datatype_value_view(data, scope->body, &family, NULL, NULL)) {
		if (!scope->count || !ir_datatype_family_view(data, family, NULL, NULL, NULL, NULL)) return 0;
		return !scope->left ? fixed_family(scope, family) : 0;
	}
	if (ir_datatype_constructor_view(data, scope->body, &family, NULL) ||
		(ir_spine(scope->body, 4, &head, a) && head == data->constructor_build && (family = a[0]))) {
		if (!ir_datatype_family_view(data, family, NULL, NULL, NULL, NULL)) return 0;
		int fixed = fixed_family(scope, family);
		return fixed == 1 && !scope->left ? 5 : fixed < 0 ? -1 : 0;
	}
	head = scope->body;
	while (head->kind == IR_APPLICATION) {
		head = head->as.application.function;
		if (ir_datatype_constructor_view(data, head, &family, NULL)) {
			if (!ir_datatype_family_view(data, family, NULL, NULL, NULL, NULL)) return 0;
			int fixed = fixed_family(scope, family);
			return fixed == 1 ? 2 : fixed < 0 ? -1 : 0;
		}
	}
	return 0;
}

static int action(void *state, const struct ir_action_scope *scope, const struct ir_term **result)
{
	struct ir_datatype_compute *owner = state;
	struct ir_datatypes *data = owner->data;
	int shape = action_shape(data, scope);
	if (shape == 6) {
		const struct ir_term *family, *indices;
		if (!ir_datatype_type_view(data, scope->body, &family, &indices)) return -1;
		const struct ir_term *relation = ir_datatype_relation(owner, family);
		if (!relation) return 0;
		const struct ir_term *arguments = ir_datatype_relation_arguments(owner, scope, indices, scope->left, scope->right);
		*result = arguments ? ir_datatype_type(data, relation, arguments) : NULL;
		return *result ? 1 : -1;
	}
	if (shape == 5) {
		/* Lift one existing datatype head step under the protected telescope.
		 * Demanding its outer Lambda in weak-head mode cannot expose its body. */
		struct ir_reduction reduction = {0};
		struct ir_rule rule = ir_datatype_compute_rule(owner);
		int status = rule.reduce(rule.state, data->language->graph, scope->body, &reduction);
		if (status != 1) return status == 2 ? (scope->count ? 0 : 5) : status;
		*result = ir_hott_child(scope, reduction.term);
		return *result ? 1 : -1;
	}
	if (shape != 1) return shape;
	const struct ir_term *family, *label, *arguments;
	if (!ir_datatype_value_view(data, scope->body, &family, &label, &arguments)) return -1;
	const struct ir_term *reversed = data->arguments_empty, *triples = data->arguments_empty;
	while (arguments != data->arguments_empty) {
		const struct ir_term *value;
		if (!ir_datatype_arguments_view(data, arguments, &value, &arguments)) return -1;
		const struct ir_term *parts[] = {ir_hott_endpoint(scope, value, 0), ir_hott_endpoint(scope, value, 1), ir_hott_child(scope, value)};
		for (size_t i = 0; i < 3; ++i) {
			if (!parts[i]) return -1;
			reversed = ir_datatype_arguments_push(data, parts[i], reversed);
			if (!reversed) return -1;
		}
	}
	while (reversed != data->arguments_empty) {
		const struct ir_term *value;
		if (!ir_datatype_arguments_view(data, reversed, &value, &reversed)) return -1;
		triples = ir_datatype_arguments_push(data, value, triples);
		if (!triples) return -1;
	}
	*result = data->constructor_path;
	const struct ir_term *parts[] = {family, label, triples};
	for (size_t i = 0; *result && i < 3; ++i)
		*result = ir_application(data->language->graph, *result, parts[i]);
	return *result ? 1 : -1;
}

static int pure(void *state, const struct ir_action_scope *scope)
{
	struct ir_datatype_compute *owner = state;
	int shape = action_shape(owner->data, scope);
	return shape < 0 ? shape : shape != 0;
}

int ir_datatype_actions(struct ir_datatype_compute *owner, struct ir_hott *hott)
{
	struct ir_datatypes *data = owner->data;
	return data->language == hott->language && ir_hott_owner(hott, (struct ir_action_owner){
		.owner = data->type->as.reference->owner, .state = owner, .act = action, .pure = pure});
}

/* Declared constructor congruence is an admissible use of shared CF
 * reflexivity. Its Pi/CBPV telescope retains each selected fiber witness. */
static int constructor(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	struct ir_datatype_hott *rules = state;
	const struct ir_term *constructor_family;
	if (premises[0].kind != IR_COMPUTATION_TYPE || premises[1].kind != IR_COMPUTATION ||
		!ir_same_context(&premises[0], &premises[1]) ||
		!ir_datatype_constructor_view(rules->formation->data, premises[1].subject, &constructor_family, NULL) ||
		!ir_datatype_family_view(rules->formation->data, constructor_family, NULL, NULL, NULL, NULL)) return 0;
	const struct ir_term *proof = ir_proof(verifier, rules->boundaries->hott->reflexivity, 2, arguments);
	conclusion->computation = proof ? ir_application(verifier->language->graph, verifier->check, proof) : NULL;
	return conclusion->computation ? 2 : -1;
}

/* Every supplied triple was checked as an argument of this exact declared
 * action. This shape-restricted introduction admits the stored path itself,
 * including its typed reducible fields, without arbitrary beta expansion. */
static int path(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)verifier;
	struct ir_datatype_hott *rules = state;
	struct ir_datatypes *data = rules->formation->data;
	const struct ir_term *head, *a[3];
	if (premises[0].kind != IR_VALUE || !ir_spine(arguments[1], 3, &head, a) || head != data->constructor_path) return 0;
	const struct ir_term *cursor = a[2];
	while (cursor != data->arguments_empty)
		if (!ir_datatype_arguments_view(data, cursor, NULL, &cursor)) return 0;
	const struct ir_term *function = ir_datatype_constructor(data, a[0], a[1]);
	function = function ? ir_hott_act(rules->boundaries->hott->hott, function) : NULL;
	function = function ? ir_datatype_apply_arguments(data, function, a[2]) : NULL;
	const struct ir_term *expected = function ? ir_cbpv_apply(rules->formation->cbpv, IR_CBPV_EXTRACT, 1, &function) : NULL;
	if (!expected) return -1;
	if (ir_alpha_equal(expected, premises[0].subject) != 1) return 0;
	struct ir_sequent result = premises[0]; result.subject = arguments[1];
	conclusion->computation = ir_conversion_equal(rules->formation->conversion, &result, premises[0].subject, result.subject);
	return conclusion->computation ? 2 : -1;
}

static int relation_schemas(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)verifier;
	struct ir_datatype_hott *rules = state;
	struct ir_hott_boundary_view boundary;
	if (!ir_same_context(&premises[1], &premises[2]) ||
		!ir_hott_boundary_match(rules->boundaries, premises[0].context, &premises[1], &boundary)) return 0;
	const struct ir_term *template = ir_hott_boundary_action(rules->boundaries, &boundary, premises[0].context, arguments[3]);
	return template ? ir_datatype_relation_recipe(rules->formation, &premises[0], &premises[2], arguments[3], template, conclusion) : -1;
}

int ir_datatype_hott_init(struct ir_datatype_hott *rules, struct ir_datatype_verifier *formation,
	struct ir_hott_boundaries *boundaries)
{
	if (formation->verifier != boundaries->hott->verifier || formation->verifier->active) return 0;
	*rules = (struct ir_datatype_hott){.formation = formation, .boundaries = boundaries};
	rules->constructor = ir_verifier_register(formation->verifier, "proof_data_constructor_action_v1",
		&proof_owner, 2, 2, rules, constructor);
	rules->path = ir_verifier_register(formation->verifier, "proof_data_constructor_path_v1",
		&proof_owner, 2, 1, rules, path);
	rules->relation_schemas = ir_verifier_register(formation->verifier, "proof_data_scoped_relation_schemas_v1",
		&proof_owner, 4, 3, rules, relation_schemas);
	return rules->constructor && rules->path && rules->relation_schemas;
}
