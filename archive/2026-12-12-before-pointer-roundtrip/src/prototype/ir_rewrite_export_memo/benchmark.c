#include "runtime.h"

#include <assert.h>
#include <stdio.h>
#include <time.h>

static int program(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)state; (void)verifier; (void)arguments; (void)premises; (void)conclusion;
	assert(0); return 0;
}

int main(void)
{
	struct ir_runtime runtime; assert(ir_runtime_init(&runtime));
	const struct ir_term *op = ir_language_intrinsic(&runtime.language, "benchmark_program_v1", &runtime);
	assert(op && ir_verifier_program(&runtime.verifier, op, 0, 0, NULL, program));
	const struct ir_term *term = runtime.verifier.proof_empty_context;
	clock_t start = clock();
	for (size_t i = 0; i < 8192; ++i) {
		term = ir_application(runtime.graph, term, term); assert(term);
		assert(ir_verifier_exportable(&runtime.verifier, term) == 1);
	}
	double seconds = (double)(clock() - start)/CLOCKS_PER_SEC;
	printf("shared_dag_queries=8192 nodes=%zu cpu_seconds=%.6f\n", ir_graph_term_count(runtime.graph), seconds);
	assert(ir_runtime_destroy(&runtime)); return 0;
}
