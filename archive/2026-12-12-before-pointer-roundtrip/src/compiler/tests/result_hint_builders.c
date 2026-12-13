#include "elaborator.h"
#include "memory.h"

#include <assert.h>
#include <stdio.h>

/* A free placeholder prevents complete synthesis. The Pi owner can still
 * propose the independently formed result of a known application. The outer
 * Lambda exercises exact native probe-context recovery as well. */
static size_t trial(size_t failure_after, int scenario)
{
	struct ir_runtime r; struct ir_elaborator e;
	assert(ir_runtime_init(&r) && ir_elaborator_init(&e, &r));
	const struct ir_term *universe = ir_universe(&r.pi, "0");
	const struct ir_object *argument = ir_object_create(r.graph, IR_BINDER, NULL, NULL);
	const struct ir_object *outer = ir_object_create(r.graph, IR_BINDER, NULL, NULL);
	const struct ir_object *missing = ir_object_create(r.graph, IR_BINDER, NULL, NULL);
	const struct ir_term *identity = ir_typed_lambda(&r.pi, universe, argument, ir_reference(r.graph, argument));
	const struct ir_term *body = ir_application(r.graph, identity, ir_reference(r.graph, missing));
	const struct ir_term *term = ir_typed_lambda(&r.pi, universe, outer, body);
	if (scenario) {
		const struct ir_term *local = ir_reference(r.graph, outer);
		const struct ir_term *domain = scenario == 2 ? local : universe;
		const struct ir_term *constant = ir_typed_lambda(&r.pi, domain, argument, universe);
		const struct ir_term *call = ir_application(r.graph, constant, ir_reference(r.graph, missing));
		if (scenario == 2) call = ir_typed_lambda(&r.pi, local, argument, call);
		const struct ir_term *left = scenario == 2 ? universe : ir_reference(r.graph, missing);
		if (scenario == 3) {
			const struct ir_term *continuation = ir_typed_lambda(&r.pi, universe, outer, call);
			term = ir_cbpv_apply(&r.cbpv, IR_CBPV_BIND, 2, (const struct ir_term *[]){left, continuation});
		} else {
			const struct ir_term *continuation = ir_lambda(r.graph, outer, call);
			term = ir_elaboration_apply(&e.core, e.cbpv.source_let, 2, (const struct ir_term *[]){left, continuation});
		}
	}
	const struct ir_term *context = ir_elaboration_native(&e.core, r.verifier.proof_empty_context, 0, NULL);
	assert(term && context);
	struct ir_memory_scope memory; ir_memory_begin(&memory, failure_after);
	const struct ir_term *request = ir_elaboration_result_hint(&e.core, context, e.core.empty, term);
	struct ir_compute work;
	enum ir_compute_status status = IR_COMPUTE_FAULT;
	if (request) {
		ir_compute_init(&work, r.graph, r.verifier.computations, r.verifier.computation_count, request, IR_WEAK_HEAD);
		status = ir_compute_advance(&work, 100000);
	}
	int failed = ir_memory_end(&memory);
	if (failure_after == SIZE_MAX) {
		assert(!failed && status == IR_COMPUTE_DONE);
		struct ir_sequent result;
		assert(ir_inferred_view(&r.inferred, work.term, NULL, &result) && result.kind == IR_COMPUTATION_TYPE);
		const struct ir_term *claim = ir_inferred_claim(&r.inferred, work.term);
		struct ir_verification *v = ir_verification_start(&r.verifier, claim); assert(v);
		assert(ir_verification_advance(v, 100000) == IR_COMPUTE_DONE);
		ir_verification_destroy(v);
		const struct ir_term *actual = ir_elaboration_context(&e.core, context, e.core.empty, term);
		actual = ir_elaboration_apply(&e.core, e.core.as_computation, 1, &actual);
		ir_compute_init(&work, r.graph, r.verifier.computations, r.verifier.computation_count, actual, IR_WEAK_HEAD);
		assert(ir_compute_advance(&work, 100000) == IR_COMPUTE_ERROR);
	} else assert(failed && status == IR_COMPUTE_FAULT);
	size_t count = memory.attempts;
	ir_elaborator_destroy(&e); assert(ir_runtime_destroy(&r));
	return count;
}

int main(void)
{
	size_t total = 0;
	for (int scenario = 0; scenario < 4; ++scenario) {
		size_t count = trial(SIZE_MAX, scenario); assert(count);
		for (size_t i = 0; i < count; ++i) trial(i, scenario);
		total += count;
	}
	printf("result-hint-builders: native CF formation without a body proof, closed/dependent local and BIND discovery, and %zu isolated allocation failures propagate without logical fallback\n", total);
	return 0;
}
