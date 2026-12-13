#include "runtime.h"
#include "artifact.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>

int ir_test_entry(int, char **);
int __real_ir_runtime_init(struct ir_runtime *);
int __real_ir_compute_step(struct ir_graph *, const struct ir_rule *, size_t,
	const struct ir_term *, enum ir_compute_mode, const struct ir_term **);

static struct ir_runtime *active;
static uint64_t requests;

int __wrap_ir_runtime_init(struct ir_runtime *runtime)
{
	int result = __real_ir_runtime_init(runtime);
	if (result) active = runtime;
	return result;
}

/* Diagnostic only: stop at the first strong-normalization request containing
 * an inferred descriptor. Save syntax before reduction, never an assurance or
 * a completed compiler checkpoint. This binary cannot publish a result after
 * the diagnostic trigger, and is outside all accepted builds. */
int __wrap_ir_compute_step(struct ir_graph *graph, const struct ir_rule *rules, size_t count,
	const struct ir_term *term, enum ir_compute_mode mode, const struct ir_term **out)
{
	if (mode == IR_NORMAL_FORM && active && graph == active->graph) {
		++requests;
		struct ir_binding tags[] = {{active->inferred.constructor->as.reference, NULL},
			{active->inferred.detailed->as.reference, NULL}, {active->verifier.proof_claim->as.reference, NULL}};
		unsigned char found[3] = {0};
		if (ir_free_closure(1, &term, 3, tags, found) != 1) _Exit(87);
		if (found[0] || found[1] || found[2]) {
			const char *path = getenv("IR_NORMALIZATION_INPUT");
			struct ir_module output;
			ir_module_init(&output, &active->pi);
			struct ir_diagnostic diagnostic = {0};
			int saved = path && ir_module_emit(&output, NULL, IR_DEFINITION, "normalization_input", term, NULL) &&
				ir_artifact_save(path, &output, &diagnostic);
			fprintf(stderr, "untrusted normalization input: request=%" PRIu64 " caller=%p basic=%d detailed=%d claim=%d saved=%d graph=%zu\n",
				requests, __builtin_return_address(0), found[0], found[1], found[2], saved, ir_graph_term_count(active->graph));
			fflush(stderr);
			ir_module_destroy(&output);
			_Exit(saved ? 86 : 87);
		}
	}
	return __real_ir_compute_step(graph, rules, count, term, mode, out);
}

int main(int argc, char **argv)
{
	return ir_test_entry(argc, argv);
}
