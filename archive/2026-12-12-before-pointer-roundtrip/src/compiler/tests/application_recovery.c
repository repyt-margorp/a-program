#include "elaborator.h"
#include "module.h"
#include "memory.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static size_t trial(size_t after)
{
	struct ir_runtime r; struct ir_elaborator e;
	assert(ir_runtime_init(&r) && ir_elaborator_init(&e, &r));
	struct ir_module module; ir_module_init(&module, &r.pi);
	const char *source = "main := (\\A:#U2 => \\x:A => x) @;";
	assert(ir_module_read(&module, source, strlen(source), 0, NULL, NULL));
	const struct ir_term *input = ir_module_export(&module, "main", 4); assert(input);
	struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	const struct ir_term *request = ir_elaboration_request(&e.core, r.verifier.proof_empty_context, e.core.empty, input);
	enum ir_compute_status status = IR_COMPUTE_FAULT;
	struct ir_compute work;
	if (request) {
		ir_compute_init(&work, r.graph, r.verifier.computations, r.verifier.computation_count, request, IR_WEAK_HEAD);
		status = ir_compute_advance(&work, 1000000);
	}
	int failed = ir_memory_end(&memory); size_t count = memory.attempts;
	if (after == SIZE_MAX) {
		assert(!failed && status == IR_COMPUTE_DONE);
		const struct ir_term *certificate = ir_inferred_claim(&r.inferred, work.term); assert(certificate);
		struct ir_verification *v = ir_verification_start(&r.verifier, certificate); assert(v);
		struct ir_sequent result;
		assert(ir_verification_advance(v, 1000000) == IR_COMPUTE_DONE && ir_verification_result(v, &result));
		assert(result.kind == IR_COMPUTATION);
		const struct ir_term *parts[3];
		assert(ir_cbpv_total_f(&r.cbpv, result.classifier, parts) && parts[2] == ir_universe(&r.pi, "1"));
		ir_verification_destroy(v);
	} else {
		if (!failed || status != IR_COMPUTE_FAULT) fprintf(stderr, "recovery failure %zu/%zu: failed=%d status=%d\n", after, count, failed, status);
		assert(failed && status == IR_COMPUTE_FAULT);
	}
	ir_module_destroy(&module); ir_elaborator_destroy(&e); assert(ir_runtime_destroy(&r)); return count;
}

int main(void)
{
	size_t count = trial(SIZE_MAX); assert(count);
	for (size_t i = 0; i < count; ++i) trial(i);
	printf("application-recovery: native checked prefix, exact universes and %zu shared-driver allocation failures without logical fallback passed\n", count);
	return 0;
}
