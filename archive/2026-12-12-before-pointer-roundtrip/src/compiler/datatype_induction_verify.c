#include "datatype_induction_verify.h"
#include "datatype_signature.h"
#include "store.h"

#include <stdlib.h>

static const char class_owner, proof_owner;
struct motive_index { const struct ir_term *key, *actual, *expected; };

static const struct ir_term *apply(struct ir_datatype_induction_verifier *rules,
	const struct ir_term *operation, size_t count, const struct ir_term *const *arguments)
{
	for (size_t i = 0; operation && i < count; ++i)
		operation = ir_application(rules->formation->data->language->graph, operation, arguments[i]);
	return operation;
}

static int universe(const struct ir_term *bound)
{
	return ir_universe_level(bound, NULL);
}

int ir_datatype_motive_view(const struct ir_datatype_induction_verifier *rules, const struct ir_sequent *sequent,
	const struct ir_term **family, const struct ir_term **motive, const struct ir_term **bound)
{
	const struct ir_term *head, *a[2], *level;
	if (sequent->kind != IR_LOCAL || !ir_spine(sequent->classifier, 1, &head, &level) ||
		head != rules->motive_class || !universe(level) ||
		!ir_spine(sequent->subject, 2, &head, a) || head != rules->formation->data->motive ||
		a[1]->kind != IR_LAMBDA) return 0;
	if (family) *family = a[0];
	if (motive) *motive = a[1];
	if (bound) *bound = level;
	return 1;
}

static int collection_view(const struct ir_term *class, const struct ir_sequent *sequent,
	const struct ir_term **frame, const struct ir_term **bound)
{
	const struct ir_term *head, *a[2];
	if (sequent->kind != IR_LOCAL || !ir_spine(sequent->classifier, 2, &head, a) ||
		head != class || !universe(a[1])) return 0;
	if (frame) *frame = a[0];
	if (bound) *bound = a[1];
	return 1;
}

int ir_datatype_branches_view(const struct ir_datatype_induction_verifier *rules, const struct ir_sequent *sequent,
	const struct ir_term **frame, const struct ir_term **bound)
{
	return collection_view(rules->branches_class, sequent, frame, bound);
}

static int motive(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	struct ir_datatype_induction_verifier *rules = state;
	if (premises[1].kind != IR_COMPUTATION_TYPE || !universe(premises[1].classifier) ||
		arguments[3]->kind != IR_REFERENCE || arguments[3]->as.reference->kind != IR_BINDER) return 0;
	const struct ir_term *bound, *family, *type;
	int formed = ir_datatype_family_code(rules->formation, &premises[0], arguments[2], &bound, &family, &type);
	if (formed != 1) return formed;
	const struct ir_object *z = arguments[3]->as.reference;
	const struct ir_term *signature, *cursor = premises[1].context, *z_type;
	const struct ir_object *actual;
	if (!ir_datatype_family_view(rules->formation->data, family, NULL, NULL, &signature, NULL) ||
		!ir_context_view(verifier, cursor, &cursor, &z_type, &actual) || actual != z) return 0;
	struct motive_index *keys = NULL;
	size_t count = 0, capacity = 0;
	int status = 0;
	const struct ir_term *tail = signature, *domain;
	while (tail != rules->formation->data->indices_empty) {
		if (!ir_datatype_indices_view(rules->formation->data, tail, NULL, NULL, NULL, &tail) ||
			!ir_context_view(verifier, cursor, &cursor, &domain, &actual)) goto done;
		if (!ir_reserve((void **)&keys, &capacity, count + 1, sizeof(*keys))) { status = -1; goto done; }
		keys[count] = (struct motive_index){.key = ir_reference(verifier->language->graph, actual), .actual = domain};
		if (!keys[count++].key) { status = -1; goto done; }
	}
	if (ir_alpha_equal(cursor, premises[0].context) != 1) goto done;
	const struct ir_term *indices = rules->formation->data->indices_empty;
	for (size_t i = 0; i < count; ++i) {
		indices = ir_datatype_arguments_push(rules->formation->data, keys[i].key, indices);
		if (!indices) { status = -1; goto done; }
	}
	for (size_t i = count; i; --i) {
		const struct ir_object *binder;
		if (!ir_datatype_indices_view(rules->formation->data, signature, &domain, NULL, &binder, &tail)) goto done;
		keys[i - 1].expected = domain;
		signature = ir_substitute(verifier->language->graph, tail, 1, &(struct ir_binding){binder, keys[i - 1].key});
		if (!signature) { status = -1; goto done; }
	}
	type = ir_datatype_type(rules->formation->data, family, indices);
	const struct ir_term *abstracted = ir_lambda(verifier->language->graph, z, premises[1].subject);
	for (size_t i = 0; abstracted && i < count; ++i)
		abstracted = ir_lambda(verifier->language->graph, keys[i].key->as.reference, abstracted);
	const struct ir_term *frame = abstracted ? apply(rules, rules->formation->data->motive, 2,
		(const struct ir_term *[]){family, abstracted}) : NULL;
	const struct ir_term *class = apply(rules, rules->motive_class, 1, &premises[1].classifier);
	const struct ir_term *result = frame && class ? ir_sequent_term(verifier,
		&(struct ir_sequent){IR_LOCAL, premises[0].context, frame, class}) : NULL;
	result = result && type ? ir_conversion_guard(rules->formation->conversion, result, z_type, type) : NULL;
	/* Compare only new domains; unrelated base-context computations are not
	 * demanded by indexed motive formation. */
	for (size_t i = 0; result && i < count; ++i)
		result = ir_conversion_guard(rules->formation->conversion, result, keys[i].actual, keys[i].expected);
	conclusion->computation = result;
	status = result ? 2 : -1;
done:
	free(keys); return status;
}

static int branch(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	struct ir_datatype_induction_verifier *rules = state;
	const struct ir_term *family, *motive, *bound, *schemas;
	if (!ir_datatype_motive_view(rules, &premises[0], &family, &motive, &bound) ||
		premises[1].kind != IR_COMPUTATION_TYPE || premises[2].kind != IR_COMPUTATION ||
		!ir_same_context(&premises[0], &premises[1]) || !ir_same_context(&premises[0], &premises[2]) ||
		!ir_datatype_family_view(rules->formation->data, family, NULL, NULL, NULL, &schemas) ||
		ir_datatype_schema_lookup(rules->formation->data, schemas, arguments[3], NULL, NULL) != 1) return 0;
	const struct ir_term *expected = ir_datatype_branch_type(rules->compute, family, arguments[3], motive);
	const struct ir_term *row = apply(rules, rules->formation->data->branch, 2,
		(const struct ir_term *[]){arguments[3], premises[2].subject});
	const struct ir_term *class = apply(rules, rules->branch_class, 2,
		(const struct ir_term *[]){premises[0].subject, bound});
	const struct ir_term *result = row && class ? ir_sequent_term(verifier,
		&(struct ir_sequent){IR_LOCAL, premises[0].context, row, class}) : NULL;
	struct ir_conversion *conversion = rules->formation->conversion;
	result = result && expected ? ir_conversion_guard(conversion, result, premises[1].subject, expected) : NULL;
	conclusion->computation = result ? ir_conversion_guard(conversion, result, premises[2].classifier, premises[1].subject) : NULL;
	return conclusion->computation ? 2 : -1;
}

static int empty(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)verifier; (void)arguments;
	struct ir_datatype_induction_verifier *rules = state;
	const struct ir_term *bound;
	if (!ir_datatype_motive_view(rules, &premises[0], NULL, NULL, &bound)) return 0;
	const struct ir_term *class = apply(rules, rules->branches_class, 2,
		(const struct ir_term *[]){premises[0].subject, bound});
	if (!class) return -1;
	conclusion->sequent = (struct ir_sequent){IR_LOCAL, premises[0].context, rules->formation->data->branches_empty, class}; return 1;
}

static int push(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)verifier; (void)arguments;
	struct ir_datatype_induction_verifier *rules = state;
	struct ir_datatypes *data = rules->formation->data;
	const struct ir_term *frame, *other, *bound, *other_bound, *head, *row[2];
	if (!collection_view(rules->branch_class, &premises[0], &frame, &bound) ||
		!ir_datatype_branches_view(rules, &premises[1], &other, &other_bound) ||
		bound != other_bound || !ir_same_context(&premises[0], &premises[1]) || ir_alpha_equal(frame, other) != 1 ||
		!ir_spine(premises[0].subject, 2, &head, row) || head != data->branch ||
		ir_datatype_branch_lookup(data, premises[1].subject, row[0], NULL) != 0) return 0;
	const struct ir_term *list = apply(rules, data->branches_push, 2,
		(const struct ir_term *[]){premises[0].subject, premises[1].subject});
	if (!list) return -1;
	conclusion->sequent = (struct ir_sequent){IR_LOCAL, premises[1].context, list, premises[1].classifier}; return 1;
}

static int coverage(struct ir_datatypes *data, const struct ir_term *family, const struct ir_term *branches)
{
	const struct ir_term *schemas;
	if (!ir_datatype_family_view(data, family, NULL, NULL, NULL, &schemas)) return 0;
	const struct ir_term *cursor = ir_datatype_schema_rows(data, schemas);
	size_t count = 0;
	while (cursor != data->schemas_empty) {
		const struct ir_term *row, *label;
		if (!ir_datatype_schemas_view(data, cursor, &row, &cursor) ||
			!ir_datatype_schema_view(data, row, &label, NULL, NULL) ||
			ir_datatype_branch_lookup(data, branches, label, NULL) != 1) return 0;
		++count;
	}
	while (branches != data->branches_empty) {
		const struct ir_term *head, *a[2], *row[2];
		if (!count || !ir_spine(branches, 2, &head, a) || head != data->branches_push ||
			!ir_spine(a[0], 2, &head, row) || head != data->branch ||
			ir_datatype_schema_lookup(data, schemas, row[0], NULL, NULL) != 1) return 0;
		--count; branches = a[1];
	}
	return !count;
}

struct motive_instance {
	const struct ir_term *family, *motive, *type, *bound;
};

/* Typed substitution into a checked motive preserves its universe. Fiber
 * formation checks the entire dependent index telescope; the caller retains
 * the conversion guard relating the checked value to that exact fiber. */
static int motive_instance(struct ir_datatype_induction_verifier *rules,
	const struct ir_sequent *frame, const struct ir_sequent *fiber,
	const struct ir_sequent *value, struct motive_instance *instance)
{
	struct ir_datatypes *data = rules->formation->data;
	const struct ir_term *family, *motive, *bound;
	if (!ir_datatype_motive_view(rules, frame, &family, &motive, &bound) ||
		fiber->kind != IR_VALUE_TYPE || value->kind != IR_VALUE ||
		!ir_same_context(frame, fiber) || !ir_same_context(frame, value)) return 0;
	const struct ir_term *type_family, *indices, *signature, *remaining, *fiber_bound;
	if (!ir_datatype_type_view(data, fiber->subject, &type_family, &indices) ||
		ir_alpha_equal(family, type_family) != 1 ||
		!ir_datatype_family_view(data, family, NULL, &fiber_bound, &signature, NULL) ||
		fiber->classifier != fiber_bound ||
		ir_datatype_signature_drop(data, signature, indices, &remaining) != 1 || remaining != data->indices_empty) return 0;
	const struct ir_term *type = ir_datatype_motive_instance(data, motive, indices, value->subject);
	*instance = (struct motive_instance){family, motive, type, bound};
	return type ? 1 : -1;
}

static int instance_type(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)arguments;
	struct ir_datatype_induction_verifier *rules = state;
	struct motive_instance instance;
	int status = motive_instance(rules, &premises[0], &premises[1], &premises[2], &instance);
	if (status != 1) return status;
	const struct ir_term *result = ir_sequent_term(verifier,
		&(struct ir_sequent){IR_COMPUTATION_TYPE, premises[0].context, instance.type, instance.bound});
	conclusion->computation = result ? ir_conversion_guard(rules->formation->conversion,
		result, premises[2].classifier, premises[1].subject) : NULL;
	return conclusion->computation ? 2 : -1;
}

static int induction(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)arguments;
	struct ir_datatype_induction_verifier *rules = state;
	struct ir_datatypes *data = rules->formation->data;
	struct motive_instance instance;
	int status = motive_instance(rules, &premises[0], &premises[2], &premises[3], &instance);
	if (status != 1) return status;
	const struct ir_term *frame, *list_bound;
	if (!ir_datatype_branches_view(rules, &premises[1], &frame, &list_bound) || instance.bound != list_bound ||
		ir_alpha_equal(frame, premises[0].subject) != 1 || premises[4].kind != IR_COMPUTATION_TYPE ||
		!coverage(data, instance.family, premises[1].subject)) return 0;
	for (size_t i = 1; i < 5; ++i) if (!ir_same_context(&premises[0], &premises[i])) return 0;
	const struct ir_term *term = ir_datatype_induction(data, instance.family,
		instance.motive, premises[1].subject, premises[3].subject);
	const struct ir_term *result = term ? ir_sequent_term(verifier,
		&(struct ir_sequent){IR_COMPUTATION, premises[0].context, term, premises[4].subject}) : NULL;
	struct ir_conversion *conversion = rules->formation->conversion;
	result = result ? ir_conversion_guard(conversion, result, premises[4].subject, instance.type) : NULL;
	conclusion->computation = result ? ir_conversion_guard(conversion, result, premises[3].classifier, premises[2].subject) : NULL;
	return conclusion->computation ? 2 : -1;
}

/* A checked zero-index motive already entails formation of its uniform D.
 * This base rule is admissible through the same general validation. */
static int uniform_induction(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	struct ir_datatype_induction_verifier *rules = state;
	struct ir_datatypes *data = rules->formation->data;
	const struct ir_term *family, *bound, *signature;
	if (!ir_datatype_motive_view(rules, &premises[0], &family, NULL, NULL) ||
		!ir_datatype_family_view(data, family, NULL, &bound, &signature, NULL) || signature != data->indices_empty) return 0;
	const struct ir_term *type = ir_datatype_type(data, family, data->indices_empty); if (!type) return -1;
	struct ir_sequent p[] = {premises[0], premises[1], {IR_VALUE_TYPE, premises[0].context, type, bound}, premises[2], premises[3]};
	return induction(state, verifier, arguments, p, conclusion);
}

int ir_datatype_induction_verifier_init(struct ir_datatype_induction_verifier *rules,
	struct ir_datatype_verifier *formation, struct ir_datatype_compute *compute)
{
	if (formation->data != compute->data || formation->pi != compute->pi || formation->cbpv != compute->cbpv ||
		formation->verifier->active) return 0;
	*rules = (struct ir_datatype_induction_verifier){.formation = formation, .compute = compute};
	struct ir_language *language = formation->data->language;
	struct ir_verifier *verifier = formation->verifier;
	rules->motive_class = ir_language_intrinsic(language, "data_motive_class_v1", &class_owner);
	rules->branch_class = ir_language_intrinsic(language, "data_branch_class_v1", &class_owner);
	rules->branches_class = ir_language_intrinsic(language, "data_branches_class_v1", &class_owner);
	if (!rules->motive_class || !rules->branch_class || !rules->branches_class) return 0;
	rules->motive = ir_verifier_register(verifier, "proof_data_motive_v1", &proof_owner, 4, 2, rules, motive);
	rules->branch = ir_verifier_register(verifier, "proof_data_branch_v1", &proof_owner, 4, 3, rules, branch);
	rules->empty = ir_verifier_register(verifier, "proof_data_branches_empty_v1", &proof_owner, 1, 1, rules, empty);
	rules->push = ir_verifier_register(verifier, "proof_data_branches_push_v1", &proof_owner, 2, 2, rules, push);
	rules->uniform_induction = ir_verifier_register(verifier, "proof_data_induction_v1", &proof_owner, 4, 4, rules, uniform_induction);
	rules->induction = ir_verifier_register(verifier, "proof_data_induction_v2", &proof_owner, 5, 5, rules, induction);
	rules->instance_type = ir_verifier_register(verifier, "proof_data_motive_instance_type_v1", &proof_owner, 3, 3, rules, instance_type);
	return rules->motive && rules->branch && rules->empty && rules->push && rules->uniform_induction && rules->induction && rules->instance_type;
}
