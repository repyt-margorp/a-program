#include "elaborator.h"
#include "stage_symbols.h"
#include "memory.h"
#include "module.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static enum ir_compute_status evaluate(struct ir_runtime *r, const struct ir_term *request, const struct ir_term **result)
{
	assert(request);
	struct ir_compute work;
	ir_compute_init(&work, r->graph, r->verifier.computations, r->verifier.computation_count, request, IR_WEAK_HEAD);
	enum ir_compute_status status = ir_compute_advance(&work, 100000);
	if (result) *result = work.term;
	return status;
}

static struct ir_sequent checked(struct ir_runtime *r, const struct ir_term *descriptor)
{
	const struct ir_term *certificate = ir_inferred_claim(&r->inferred, descriptor); assert(certificate);
	assert(ir_verifier_exportable(&r->verifier, certificate) == 1);
	struct ir_verification *v = ir_verification_start(&r->verifier, certificate); assert(v);
	struct ir_sequent result;
	assert(ir_verification_advance(v, 100000) == IR_COMPUTE_DONE && ir_verification_result(v, &result));
	ir_verification_destroy(v); return result;
}

static int program(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)arguments; (void)premises;
	++*(int *)state;
	conclusion->sequent = (struct ir_sequent){IR_DATA, verifier->empty_context, verifier->empty_context, verifier->no_classifier};
	return 1;
}

struct namespace_premise { size_t calls; const struct ir_term *wait; };
static const char namespace_owner;

static int namespace_premise(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)verifier; (void)arguments; (void)premises;
	struct namespace_premise *probe = state;
	++probe->calls;
	if (!probe->wait) return 0;
	conclusion->computation = probe->wait; return 2;
}

static int namespace_wait(void *state, struct ir_graph *graph, const struct ir_term *term, struct ir_reduction *out)
{
	(void)graph; (void)out;
	return term == state ? 3 : 0;
}

static void namespace_head_proposal(int blocked)
{
	struct ir_runtime r; struct ir_elaborator e; assert(ir_runtime_init(&r) && ir_elaborator_init(&e, &r));
	struct ir_module module; ir_module_init(&module, &r.pi);
	const char *text = "D := @{one:*;};";
	assert(ir_module_read(&module, text, strlen(text), 0, NULL, NULL));
	const struct ir_term *term = ir_module_export(&module, "D", 1), *descriptor, *context;
	assert(term);
	const struct ir_term *request = ir_elaboration_native(&e.core, r.verifier.proof_empty_context, 0, NULL);
	assert(evaluate(&r, request, &context) == IR_COMPUTE_DONE);
	request = ir_elaboration_request(&e.core, r.verifier.proof_empty_context, e.core.empty, term);
	assert(evaluate(&r, request, &descriptor) == IR_COMPUTE_DONE);
	struct ir_sequent type = checked(&r, descriptor);
	assert(ir_value_judgement(&type));
	type.kind = IR_VALUE;
	const struct ir_object *x = ir_object_create(r.graph, IR_BINDER, NULL, NULL);
	type.subject = ir_application(r.graph, ir_lambda(r.graph, x, type.subject), ir_universe(&r.pi, "0"));
	assert(type.subject);
	struct namespace_premise probe = {0};
	if (blocked) {
		probe.wait = ir_language_intrinsic(&r.language, "test_namespace_wait_v1", &namespace_owner);
		assert(probe.wait && ir_verifier_compute(&r.verifier,
			(struct ir_rule){&namespace_owner, (void *)probe.wait, namespace_wait}));
	}
	const struct ir_term *proof = ir_verifier_register(&r.verifier, "test_namespace_premise_v1",
		&namespace_owner, 0, 0, &probe, namespace_premise);
	const struct ir_term *forged = ir_inferred_term(&r.inferred, proof, &type);
	const struct ir_term *label = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "one", 3);
	assert(proof && forged && label);
	request = ir_elaboration_apply(&e.core, e.declaration.member, 4,
		(const struct ir_term *[]){context, e.core.empty, label, forged});
	/* Conditional head observation must not execute an untrusted producer. */
	assert(evaluate(&r, request, &descriptor) == IR_COMPUTE_DONE && probe.calls == 0);
	const struct ir_term *claim = ir_inferred_claim(&r.inferred, descriptor); assert(claim);
	struct ir_verification *verification = ir_verification_start(&r.verifier, claim); assert(verification);
	enum ir_compute_status status = ir_verification_advance(verification, 100000);
	if (status != (blocked ? IR_COMPUTE_BLOCKED : IR_COMPUTE_ERROR))
		fprintf(stderr, "namespace-head: blocked=%d status=%d premise_calls=%zu\n", blocked, status, probe.calls);
	assert(status == (blocked ? IR_COMPUTE_BLOCKED : IR_COMPUTE_ERROR));
	assert(probe.calls == 1 && !ir_verification_result(verification, NULL));
	ir_verification_destroy(verification);
	ir_module_destroy(&module); ir_elaborator_destroy(&e); assert(ir_runtime_destroy(&r));
}

static size_t allocation_trial(size_t after)
{
	struct ir_runtime r; struct ir_elaborator e; assert(ir_runtime_init(&r) && ir_elaborator_init(&e, &r));
	const struct ir_term *u0 = ir_universe(&r.pi, "0");
	const struct ir_term *context = ir_elaboration_native(&e.core, r.verifier.proof_empty_context, 0, NULL); assert(context);
	struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	const struct ir_term *request = ir_elaboration_native(&e.core, r.pi_rules.universe, 2,
		(const struct ir_term *[]){context, u0});
	enum ir_compute_status status = request ? evaluate(&r, request, NULL) : IR_COMPUTE_FAULT;
	int failed = ir_memory_end(&memory);
	if (after == SIZE_MAX) assert(!failed && status == IR_COMPUTE_DONE);
	else assert(failed && status == IR_COMPUTE_FAULT);
	size_t count = memory.attempts;
	ir_elaborator_destroy(&e); assert(ir_runtime_destroy(&r)); return count;
}

static void export_analysis(struct ir_runtime *r, const struct ir_term *safe, const struct ir_term *program_operation)
{
	const struct ir_term *shared = safe;
	for (size_t i = 0; i < 4096; ++i) {
		shared = ir_application(r->graph, shared, shared); assert(shared);
		assert(ir_verifier_exportable(&r->verifier, shared) == 1);
	}
	/* A repeated query of the complete shared DAG does no allocation, even
	 * under an immediate allocation fault. This tests reuse, not just timing. */
	struct ir_memory_scope memory; ir_memory_begin(&memory, 0);
	assert(ir_verifier_exportable(&r->verifier, shared) == 1);
	assert(!ir_memory_end(&memory) && !memory.attempts);
	const struct ir_term *hidden = ir_application(r->graph, shared, program_operation); assert(hidden);
	assert(ir_verifier_exportable(&r->verifier, hidden) == 0);
	ir_memory_begin(&memory, 0);
	assert(ir_verifier_exportable(&r->verifier, hidden) == 0);
	assert(!ir_memory_end(&memory) && !memory.attempts);
	/* Stack storage may be reused for a different borrowed term on the next
	 * call. Retaining its address as an owned cache key would miss the change. */
	struct ir_term foreign = *shared;
	assert(!ir_graph_owns(r->graph, &foreign));
	assert(ir_verifier_exportable(&r->verifier, &foreign) == 1);
	foreign = *hidden;
	assert(ir_verifier_exportable(&r->verifier, &foreign) == 0);
	foreign = *shared;
	assert(ir_verifier_exportable(&r->verifier, &foreign) == 1);
	const struct ir_term *late = ir_language_intrinsic(&r->language, "test_shared_late_program_v1", r);
	const struct ir_term *parent = ir_application(r->graph, shared, late); assert(parent);
	assert(ir_verifier_exportable(&r->verifier, parent) == 1);
	int calls = 0;
	assert(ir_verifier_program(&r->verifier, late, 0, 0, &calls, program));
	assert(ir_verifier_exportable(&r->verifier, parent) == 0 && !calls);
}

static size_t export_fault(size_t after, int foreign)
{
	struct ir_runtime r; assert(ir_runtime_init(&r));
	int calls = 0;
	const struct ir_term *op = ir_language_intrinsic(&r.language, "test_export_fault_program_v1", &calls);
	assert(op && ir_verifier_program(&r.verifier, op, 0, 0, &calls, program));
	const struct ir_term *term = r.verifier.proof_empty_context;
	/* A deep cold DAG exercises stack growth and completed-child publication. */
	for (size_t i = 0; i < 256; ++i) term = ir_application(r.graph, term, term);
	assert(term);
	struct ir_term borrowed = *term;
	if (foreign) term = &borrowed;
	struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	int result = ir_verifier_exportable(&r.verifier, term);
	int failed = ir_memory_end(&memory);
	if (after == SIZE_MAX) assert(!failed && result == 1);
	else assert(failed && result == -1);
	assert(ir_verifier_exportable(&r.verifier, term) == 1);
	assert(ir_verifier_exportable(&r.verifier, op) == 0 && !calls);
	size_t attempts = memory.attempts;
	assert(ir_runtime_destroy(&r)); return attempts;
}

int main(void)
{
	namespace_head_proposal(0); namespace_head_proposal(1);
	struct ir_runtime r; struct ir_elaborator e; assert(ir_runtime_init(&r) && ir_elaborator_init(&e, &r));
	const struct ir_term *context = ir_elaboration_native(&e.core, r.verifier.proof_empty_context, 0, NULL);
	const struct ir_term *u0 = ir_universe(&r.pi, "0"), *u1 = ir_universe(&r.pi, "1"), *descriptor;
	assert(evaluate(&r, context, &descriptor) == IR_COMPUTE_DONE);
	assert(checked(&r, descriptor).kind == IR_CONTEXT);
	const struct ir_term *universe = ir_elaboration_native(&e.core, r.pi_rules.universe, 2,
		(const struct ir_term *[]){context, u0});
	assert(evaluate(&r, universe, &descriptor) == IR_COMPUTE_DONE);
	struct ir_sequent formed = checked(&r, descriptor);
	assert(formed.kind == IR_VALUE_TYPE && formed.subject == u0 && formed.classifier == u1);
	const struct ir_term *f = ir_elaboration_native(&e.core, r.cbpv_rules.f, 3,
		(const struct ir_term *[]){universe, r.cbpv.total, r.cbpv.empty_effects});
	assert(evaluate(&r, f, &descriptor) == IR_COMPUTE_DONE && checked(&r, descriptor).kind == IR_COMPUTATION_TYPE);
	const struct ir_term *family = ir_elaboration_native(&e.core, r.hott_rules.diagonal, 1, &universe);
	assert(evaluate(&r, family, &descriptor) == IR_COMPUTE_DONE && checked(&r, descriptor).kind == IR_LOCAL);
	/* The source descriptor's displayed kind cannot replace its native proof. */
	const struct ir_term *forged = ir_inferred_term(&r.inferred, r.verifier.proof_empty_context,
		&(struct ir_sequent){IR_VALUE_TYPE, r.verifier.empty_context, u0, u1});
	const struct ir_term *bad = ir_elaboration_native(&e.core, r.pi_rules.type_value, 1, &forged);
	assert(evaluate(&r, bad, &descriptor) == IR_COMPUTE_DONE);
	/* Proposals are data. Even a subsequent locally applicable rule must keep
	 * the false premise claim so independent admission rejects the full proof. */
	bad = ir_elaboration_native(&e.core, r.cbpv_rules.return_, 1, &descriptor);
	assert(evaluate(&r, bad, &descriptor) == IR_COMPUTE_DONE);
	const struct ir_term *claim = ir_inferred_claim(&r.inferred, descriptor); assert(claim);
	struct ir_verification *rejected = ir_verification_start(&r.verifier, claim); assert(rejected);
	assert(ir_verification_advance(rejected, 100000) == IR_COMPUTE_ERROR && !ir_verification_result(rejected, NULL));
	ir_verification_destroy(rejected);
	assert(!ir_elaboration_native(&e.core, r.pi_rules.universe, 0, NULL));
	bad = ir_elaboration_apply(&e.core, e.core.native, 1, &r.pi_rules.universe);
	assert(evaluate(&r, bad, NULL) == IR_COMPUTE_ERROR);
	assert(!ir_elaboration_native(&e.core, r.hott.act, 0, NULL));
	/* The generic join must not call a certificate program, even at arity zero. */
	int calls = 0;
	const struct ir_term *op = ir_stage_symbol(&r.language, IR_STAGE_GENERATE_REWRITE);
	assert(ir_verifier_program(&r.verifier, op, 0, 0, &calls, program));
	assert(ir_verifier_exportable(&r.verifier, u0) == 1);
	assert(ir_verifier_exportable(&r.verifier, op) == 0);
	const struct ir_object *x = ir_object_create(r.graph, IR_BINDER, NULL, NULL);
	assert(!ir_language_register(&r.language, "test_bound_program", ir_reference(r.graph, x)));
	const struct ir_term *hidden = ir_lambda(r.graph, x, op);
	assert(ir_verifier_exportable(&r.verifier, hidden) == 0);
	hidden = ir_cbpv_apply(&r.cbpv, IR_CBPV_THUNK, 1, &hidden);
	assert(ir_verifier_exportable(&r.verifier, hidden) == 0);
	hidden = ir_typed_lambda(&r.pi, op, x, ir_reference(r.graph, x));
	assert(ir_verifier_exportable(&r.verifier, hidden) == 0);
	const struct ir_term *described = ir_inferred_term(&r.inferred, op, &formed);
	bad = ir_elaboration_native(&e.core, r.pi_rules.type_value, 1, &described);
	assert(evaluate(&r, bad, NULL) == IR_COMPUTE_ERROR && !calls);
	const struct ir_term *late = ir_language_intrinsic(&r.language, "test_exportable_late_v1", &calls);
	assert(late && ir_verifier_exportable(&r.verifier, late) == 1);
	assert(ir_verifier_program(&r.verifier, late, 0, 0, &calls, program));
	assert(ir_verifier_exportable(&r.verifier, late) == 0 && !calls);
	assert(!ir_elaboration_native(&e.core, op, 0, NULL));
	bad = ir_elaboration_apply(&e.core, e.core.native, 1, &op);
	assert(evaluate(&r, bad, NULL) == IR_COMPUTE_ERROR && !calls);
	export_analysis(&r, u0, op);
	ir_elaborator_destroy(&e); assert(ir_runtime_destroy(&r));
	size_t count = allocation_trial(SIZE_MAX); assert(count);
	for (size_t i = 0; i < count; ++i) allocation_trial(i);
	size_t export_count = 0;
	for (int foreign = 0; foreign < 2; ++foreign) {
		size_t attempts = export_fault(SIZE_MAX, foreign);
		for (size_t i = 0; i < attempts; ++i) export_fault(i, foreign);
		export_count += attempts;
	}
	printf("elaboration-native: independent native evidence, rejected displayed/program authority, shared/borrowed/late structural analysis and %zu/%zu allocation faults passed\n", count, export_count);
	return 0;
}
