#include "elaborator.h"
#include "declaration.h"
#include "memory.h"

#include <assert.h>
#include <stdio.h>

static const char blocked_owner, proof_owner;

static enum ir_compute_status evaluate(struct ir_runtime *r, const struct ir_term *request,
	const struct ir_term **result)
{
	assert(request);
	struct ir_compute work;
	ir_compute_init(&work, r->graph, r->verifier.computations, r->verifier.computation_count, request, IR_WEAK_HEAD);
	enum ir_compute_status status = ir_compute_advance(&work, 100000);
	if (result) *result = work.term;
	return status;
}

static const struct ir_term *infer(struct ir_runtime *r, struct ir_elaborator *e,
	const struct ir_term *context, const struct ir_term *term)
{
	const struct ir_term *result;
	assert(evaluate(r, ir_elaboration_request(&e->core, context, e->core.empty, term), &result) == IR_COMPUTE_DONE);
	return result;
}

static struct ir_sequent check(struct ir_runtime *r, const struct ir_term *descriptor)
{
	const struct ir_term *certificate = ir_inferred_claim(&r->inferred, descriptor);
	assert(certificate && ir_verifier_exportable(&r->verifier, certificate) == 1);
	struct ir_verification *verification = ir_verification_start(&r->verifier, certificate); assert(verification);
	struct ir_sequent result;
	assert(ir_verification_advance(verification, 100000) == IR_COMPUTE_DONE);
	assert(ir_verification_result(verification, &result));
	ir_verification_destroy(verification); return result;
}

static int block(void *state, struct ir_graph *graph, const struct ir_term *term, struct ir_reduction *out)
{
	(void)graph; (void)out;
	return term == state ? 3 : 0;
}

static int waiting(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)verifier; (void)arguments; (void)premises;
	conclusion->computation = state; return 2;
}

static size_t trial(size_t after, int mode)
{
	struct ir_runtime r; struct ir_elaborator e;
	assert(ir_runtime_init(&r) && ir_elaborator_init(&e, &r));
	int contextual = mode >= 5 && mode < 10;
	const struct ir_term *self = ir_reference(r.graph, ir_object_create(r.graph, IR_BINDER, NULL, NULL));
	const struct ir_term *key = ir_reference(r.graph, ir_object_create(r.graph, IR_BINDER, NULL, NULL));
	const struct ir_term *label = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "one", 3);
	const struct ir_term *body = ir_cbpv_apply(&r.cbpv, IR_CBPV_F, 3,
		(const struct ir_term *[]){r.cbpv.total, r.cbpv.empty_effects, self});
	const struct ir_term *row = ir_datatype_schema(&r.datatypes, label, self->as.reference, body);
	const struct ir_term *rows = ir_datatype_schemas_push(&r.datatypes, row, r.datatypes.schemas_empty);
	const struct ir_term *seal = ir_declaration(&r.language), *u0 = ir_universe(&r.pi, "0");
	const struct ir_term *plain_rows = rows;
	if (mode == 8) {
		const struct ir_term *captures = ir_datatype_captures_push(&r.datatypes, u0, r.datatypes.captures_empty);
		rows = ir_datatype_captured_schemas(&r.datatypes, captures, rows);
	}
	const struct ir_term *family = ir_datatype_family(&r.datatypes, seal, u0, r.datatypes.indices_empty, rows);
	const struct ir_term *type = ir_datatype_type(&r.datatypes, family, r.datatypes.indices_empty);
	const struct ir_term *producer_context = r.verifier.proof_empty_context;
	if (mode == 4) {
		const struct ir_term *other = ir_reference(r.graph, ir_object_create(r.graph, IR_BINDER, NULL, NULL));
		const struct ir_term *universe = ir_proof(&r.verifier, r.pi_rules.universe, 2,
			(const struct ir_term *[]){producer_context, u0});
		producer_context = ir_proof(&r.verifier, r.verifier.proof_context_extend, 3,
			(const struct ir_term *[]){producer_context, universe, other});
	}
	const struct ir_term *descriptor = infer(&r, &e, producer_context, type);
	struct ir_sequent original = check(&r, descriptor);
	assert(ir_datatype_type_view(&r.datatypes, original.subject, &family, NULL));
	type = original.subject;
	const struct ir_term *context_proof = r.verifier.proof_empty_context, *context, *result = NULL;
	if (contextual) {
		/* A field's type formation is retained in Gamma even when the
		 * source environment has no entry for the instantiated family. */
		context_proof = ir_proof(&r.verifier, r.verifier.proof_context_extend, 3,
			(const struct ir_term *[]){context_proof, ir_inferred_claim(&r.inferred, descriptor), key});
	}
	if (mode == 1 || mode == 4) {
		const struct ir_term *universe = ir_proof(&r.verifier, r.pi_rules.universe, 2,
			(const struct ir_term *[]){context_proof, u0});
		context_proof = ir_proof(&r.verifier, r.verifier.proof_context_extend, 3,
			(const struct ir_term *[]){context_proof, universe, key});
	}
	assert(evaluate(&r, ir_elaboration_prove(&e.core, context_proof), &context) == IR_COMPUTE_DONE);
	if (mode == 8) {
		/* The seal is unchanged, but different captures require different
		 * rows. The ordinary checked fallback may form this second family. */
		const struct ir_term *captures = ir_datatype_captures_push(&r.datatypes,
			ir_universe(&r.pi, "1"), r.datatypes.captures_empty);
		rows = ir_datatype_captured_schemas(&r.datatypes, captures, plain_rows);
		family = ir_datatype_family(&r.datatypes, seal, u0, r.datatypes.indices_empty, rows);
	}
	if (mode == 9) {
		struct ir_sequent displayed;
		assert(ir_inferred_view(&r.inferred, context, NULL, &displayed));
		context = ir_inferred_term(&r.inferred, r.verifier.proof_empty_context, &displayed);
	}
	if (mode == 2 || mode == 6) {
		/* A forged descriptor retains the real declaration seal but requests
		 * duplicate rows. Neither discovery nor fallback may authorize them. */
		rows = ir_datatype_schemas_push(&r.datatypes, row, rows);
		family = ir_datatype_family(&r.datatypes, seal, u0, r.datatypes.indices_empty, rows);
		type = ir_datatype_type(&r.datatypes, family, r.datatypes.indices_empty);
		original.subject = type;
		descriptor = ir_inferred_term(&r.inferred, ir_inferred_claim(&r.inferred, descriptor), &original);
	}
	if (mode == 3 || mode == 7) {
		const struct ir_term *blocked = ir_language_intrinsic(&r.language, "test_schema_wait_v1", &blocked_owner);
		assert(blocked && ir_verifier_compute(&r.verifier, (struct ir_rule){&blocked_owner, (void *)blocked, block}));
		const struct ir_term *op = ir_verifier_register(&r.verifier, "test_schema_wait_proof_v1",
			&proof_owner, 0, 0, (void *)blocked, waiting);
		struct ir_sequent displayed = original;
		const struct ir_term *dependency = descriptor;
		if (mode == 7) {
			dependency = context;
			assert(ir_inferred_view(&r.inferred, context, NULL, &displayed));
		}
		const struct ir_term *proof = ir_proof(&r.verifier, r.verifier.proof_require, 2,
			(const struct ir_term *[]){op, ir_inferred_claim(&r.inferred, dependency)});
		dependency = ir_inferred_term(&r.inferred, proof, &displayed);
		if (mode == 7) context = dependency;
		else descriptor = dependency;
	}
	if (mode == 10) {
		const struct ir_term *proof = ir_proof(&r.verifier, r.verifier.proof_require, 2,
			(const struct ir_term *[]){u0, ir_inferred_claim(&r.inferred, descriptor)});
		descriptor = ir_inferred_term(&r.inferred, proof, &original);
	}
	const struct ir_term *producer = ir_inferred_claim(&r.inferred, contextual ? context : descriptor);
	const struct ir_term *environment = contextual ? e.core.empty :
		ir_elaboration_binding(&e.core, e.core.empty, type, descriptor);
	struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	const struct ir_term *request = ir_elaboration_datatype_schemas_request(&e.data, context, environment, family);
	enum ir_compute_status status = request ? evaluate(&r, request, &result) : IR_COMPUTE_FAULT;
	int failed = ir_memory_end(&memory); size_t count = memory.attempts;
	if (after != SIZE_MAX) assert(failed && status == IR_COMPUTE_FAULT);
	else if (mode == 3 || mode == 7 || mode == 9 || mode == 10) {
		/* Planning metadata is conditional. Admission retains each false
		 * or blocked producer even when the proposed schema itself is valid. */
		assert(!failed && status == IR_COMPUTE_DONE);
		const struct ir_term *certificate = ir_inferred_claim(&r.inferred, result);
		struct ir_verification *verification = ir_verification_start(&r.verifier, certificate);
		assert(verification && ir_verification_advance(verification, 100000) ==
			((mode == 3 || mode == 7) ? IR_COMPUTE_BLOCKED : IR_COMPUTE_ERROR));
		ir_verification_destroy(verification);
	}
	else if (mode == 2 || mode == 6) assert(!failed && status == IR_COMPUTE_ERROR);
	else {
		assert(!failed && status == IR_COMPUTE_DONE);
		const struct ir_term *head, *arguments[2], *certificate;
		assert(ir_inferred_view(&r.inferred, result, &certificate, NULL));
		if (ir_spine(certificate, 1, &head, arguments) && head == r.conversion.proof_normalize)
			certificate = arguments[0];
		if (mode == 4 || mode == 8) {
			/* The closed family is valid in both contexts, but its proposed
			 * premise cannot be weakened between unrelated contexts. */
			assert(!ir_spine(certificate, 2, &head, arguments) || head != r.verifier.proof_require);
		} else {
			assert(ir_spine(certificate, 2, &head, arguments) && head == r.verifier.proof_require);
			assert(ir_alpha_equal(arguments[0], producer) == 1);
		}
		struct ir_sequent judgement = check(&r, result), gamma;
		assert(ir_inferred_view(&r.inferred, context, NULL, &gamma));
		assert(judgement.kind == IR_LOCAL && ir_alpha_equal(judgement.context, gamma.subject) == 1);
		assert(ir_datatype_schemas_type_view(&r.data_rules, &judgement, NULL));
		if (mode == 8) assert(ir_alpha_equal(judgement.subject, rows) == 1);
	}
	ir_elaborator_destroy(&e); assert(ir_runtime_destroy(&r)); return count;
}

struct rows_query { const struct ir_term *operation, *rows; };

static int rows_premise(void *state, const struct ir_proof_rule *rule,
	const struct ir_term *const *arguments)
{
	struct rows_query *query = state;
	if (rule->operation != query->operation) return 0;
	query->rows = arguments[0]; return 1;
}

static size_t specialize(size_t after, int mode)
{
	struct ir_runtime r; struct ir_elaborator e;
	assert(ir_runtime_init(&r) && ir_elaborator_init(&e, &r));
	const struct ir_term *u0 = ir_universe(&r.pi, "0");
	const struct ir_term *universe = ir_proof(&r.verifier, r.pi_rules.universe, 2,
		(const struct ir_term *[]){r.verifier.proof_empty_context, u0});
	const struct ir_object *formal = ir_object_create(r.graph, IR_BINDER, NULL, NULL);
	const struct ir_object *actual = ir_object_create(r.graph, IR_BINDER, NULL, NULL);
	const struct ir_term *x = ir_reference(r.graph, formal), *y = ir_reference(r.graph, actual);
	const struct ir_term *left = ir_proof(&r.verifier, r.verifier.proof_context_extend, 3,
		(const struct ir_term *[]){r.verifier.proof_empty_context, universe, x});
	const struct ir_term *right = ir_proof(&r.verifier, r.verifier.proof_context_extend, 3,
		(const struct ir_term *[]){r.verifier.proof_empty_context, universe, y});
	const struct ir_object *self = ir_object_create(r.graph, IR_BINDER, NULL, NULL);
	const struct ir_object *field = ir_object_create(r.graph, IR_BINDER, NULL, NULL);
	const struct ir_term *body = ir_cbpv_apply(&r.cbpv, IR_CBPV_F, 3,
		(const struct ir_term *[]){r.cbpv.total, r.cbpv.empty_effects, ir_reference(r.graph, self)});
	body = ir_pi_type(&r.pi, x, field, body);
	const struct ir_term *label = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "item", 4);
	const struct ir_term *row = ir_datatype_schema(&r.datatypes, label, self, body);
	const struct ir_term *rows = ir_datatype_schemas_push(&r.datatypes, row, r.datatypes.schemas_empty);
	const struct ir_term *captures = ir_datatype_captures_push(&r.datatypes, x, r.datatypes.captures_empty);
	rows = ir_datatype_captured_schemas(&r.datatypes, captures, rows);
	const struct ir_term *family = ir_datatype_family(&r.datatypes, ir_declaration(&r.language), u0,
		r.datatypes.indices_empty, rows);
	const struct ir_term *descriptor = infer(&r, &e, left,
		ir_datatype_type(&r.datatypes, family, r.datatypes.indices_empty));
	struct ir_sequent formed = check(&r, descriptor);
	assert(ir_datatype_type_view(&r.datatypes, formed.subject, &family, NULL));
	const struct ir_term *producer = ir_inferred_claim(&r.inferred, descriptor), *selected;
	struct rows_query query = {.operation = r.data_rules.type};
	assert(ir_proof_find(&r.verifier, producer, rows_premise, &query, &selected) == 1);
	const struct ir_term *original;
	assert(evaluate(&r, ir_elaboration_prove_exact(&e.core, query.rows), &original) == IR_COMPUTE_DONE);
	const struct ir_term *gamma;
	assert(evaluate(&r, ir_elaboration_prove(&e.core, right), &gamma) == IR_COMPUTE_DONE);
	if (mode >= 2) {
		const struct ir_term *dependency = u0;
		if (mode == 3) {
			const struct ir_term *wait = ir_language_intrinsic(&r.language, "test_specialize_wait_v1", &blocked_owner);
			assert(wait && ir_verifier_compute(&r.verifier, (struct ir_rule){&blocked_owner, (void *)wait, block}));
			dependency = ir_verifier_register(&r.verifier, "test_specialize_wait_proof_v1",
				&proof_owner, 0, 0, (void *)wait, waiting);
		}
		producer = ir_proof(&r.verifier, r.verifier.proof_require, 2,
			(const struct ir_term *[]){dependency, producer});
		descriptor = ir_inferred_term(&r.inferred, producer, &formed);
		assert(descriptor);
	}
	const struct ir_term *argument = mode == 1 ? ir_universe(&r.pi, "1") : y;
	family = ir_substitute(r.graph, family, 1, &(struct ir_binding){formal, argument});
	const struct ir_term *request = ir_elaboration_apply(&e.core, e.data.specialize, 5,
		(const struct ir_term *[]){gamma, e.core.empty, family, descriptor, original});
	struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	struct ir_reduction output = {0};
	int status = ir_elaboration_datatype_specialize_reduce(&e.data, r.graph, request, &output);
	int failed = ir_memory_end(&memory); size_t attempts = memory.attempts;
	if (after != SIZE_MAX) assert(failed && status == -2);
	else {
		assert(!failed && status == 1);
		const struct ir_term *result;
		enum ir_compute_status outcome = evaluate(&r, output.term, &result);
		if (mode == 1) assert(outcome == IR_COMPUTE_ERROR);
		else if (mode >= 2) {
			/* Metadata may construct the candidate, but its exact producer
			 * remains mandatory at fresh native admission. */
			assert(outcome == IR_COMPUTE_DONE);
			const struct ir_term *claim = ir_inferred_claim(&r.inferred, result); assert(claim);
			struct ir_verification *verification = ir_verification_start(&r.verifier, claim); assert(verification);
			assert(ir_verification_advance(verification, 100000) ==
				(mode == 3 ? IR_COMPUTE_BLOCKED : IR_COMPUTE_ERROR));
			ir_verification_destroy(verification);
		}
		else {
			assert(outcome == IR_COMPUTE_DONE);
			struct ir_sequent judgement = check(&r, result), destination;
			const struct ir_term *expected;
			assert(ir_inferred_view(&r.inferred, gamma, NULL, &destination));
			assert(ir_datatype_family_view(&r.datatypes, family, NULL, NULL, NULL, &expected));
			assert(judgement.kind == IR_LOCAL && ir_alpha_equal(judgement.context, destination.subject) == 1);
			assert(ir_alpha_equal(judgement.subject, expected) == 1);
		}
	}
	ir_elaborator_destroy(&e); assert(ir_runtime_destroy(&r)); return attempts;
}

static void claim_views(void)
{
	struct ir_runtime r; assert(ir_runtime_init(&r));
	const struct ir_term *u0 = ir_universe(&r.pi, "0"), *u1 = ir_universe(&r.pi, "1");
	const struct ir_term *universe = ir_proof(&r.verifier, r.pi_rules.universe, 2,
		(const struct ir_term *[]){r.verifier.proof_empty_context, u0});
	const struct ir_term *wait = ir_language_intrinsic(&r.language, "test_claim_wait_v1", &blocked_owner);
	assert(wait && ir_verifier_compute(&r.verifier, (struct ir_rule){&blocked_owner, (void *)wait, block}));
	const struct ir_term *blocked = ir_verifier_register(&r.verifier, "test_claim_wait_proof_v1",
		&proof_owner, 0, 0, (void *)wait, waiting);
	assert(blocked && !ir_inferred_claim_view(&r.inferred, universe, NULL));
	for (int mode = 0; mode < 4; ++mode) {
		const struct ir_term *producer = universe;
		if (mode == 1 || mode == 3) producer = ir_proof(&r.verifier, r.verifier.proof_require, 2,
			(const struct ir_term *[]){mode == 3 ? blocked : u0, universe});
		const struct ir_term *claim = ir_proof(&r.verifier, r.verifier.proof_claim, 5,
			(const struct ir_term *[]){producer, r.verifier.sorts[IR_VALUE_TYPE], r.verifier.empty_context,
				u0, mode == 2 ? u0 : u1});
		struct ir_sequent described;
		assert(ir_inferred_claim_view(&r.inferred, claim, &described));
		const struct ir_term *descriptor = ir_inferred_term(&r.inferred, claim, &described);
		const struct ir_term *retained = ir_inferred_claim(&r.inferred, descriptor);
		struct ir_verification *verification = ir_verification_start(&r.verifier, retained); assert(verification);
		assert(ir_verification_advance(verification, 10000) ==
			(mode == 3 ? IR_COMPUTE_BLOCKED : mode ? IR_COMPUTE_ERROR : IR_COMPUTE_DONE));
		ir_verification_destroy(verification);
	}
	const struct ir_term *unknown = ir_proof(&r.verifier, r.verifier.proof_claim, 5,
		(const struct ir_term *[]){universe, u0, r.verifier.empty_context, u0, u1});
	assert(!ir_inferred_claim_view(&r.inferred, unknown, NULL));
	assert(ir_runtime_destroy(&r));
}

int main(void)
{
	claim_views();
	size_t specialization = specialize(SIZE_MAX, 0);
	for (size_t i = 0; i < specialization; ++i) specialize(i, 0);
	specialize(SIZE_MAX, 1);
	specialize(SIZE_MAX, 2); specialize(SIZE_MAX, 3);
	size_t count = trial(SIZE_MAX, 0); assert(count);
	trial(SIZE_MAX, 1); trial(SIZE_MAX, 2);
	trial(SIZE_MAX, 10);
	size_t blocked = trial(SIZE_MAX, 3), fallback = trial(SIZE_MAX, 4);
	for (size_t i = 0; i < count; ++i) trial(i, 0);
	for (size_t i = 0; i < blocked; ++i) trial(i, 3);
	for (size_t i = 0; i < fallback; ++i) trial(i, 4);
	size_t context_faults = 0;
	for (int mode = 5; mode < 10; ++mode) {
		size_t allocations = trial(SIZE_MAX, mode); assert(allocations);
		for (size_t i = 0; i < allocations; ++i) trial(i, mode);
		context_faults += allocations;
	}
	printf("schema-dependency: conditional claim views, native contextual specialization and wrong-universe rejection, retained producer, exact schemas/context, blocked propagation and %zu specialization/%zu reuse/%zu blocked/%zu fallback/%zu context allocation faults passed\n", specialization, count, blocked, fallback, context_faults);
	return 0;
}
