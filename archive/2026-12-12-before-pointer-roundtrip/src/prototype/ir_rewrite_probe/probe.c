#include "runtime.h"
#include "elaborator.h"
#include "compile.h"
#include "module_cli.h"

#include <inttypes.h>

/* Diagnostic reduction only. The selected workspace and output descriptor
 * are untrusted; use the ordinary native checker for any resulting claim. */
static int probe(void *state, const struct ir_module *input,
	struct ir_module *output, struct ir_diagnostic *diagnostic)
{
	struct ir_runtime *runtime = state;
	const struct ir_term *term = ir_module_export(input, "probe", 5);
	if (!term) { diagnostic->message = "missing probe root"; return 0; }
	struct ir_compute work;
	ir_compute_init(&work, runtime->graph, runtime->verifier.computations,
		runtime->verifier.computation_count, term, IR_WEAK_HEAD);
	ir_compute_advance(&work, 500000);
	printf("proposal status=%d work=%" PRIu64 "\n", work.status, work.steps);
	return ir_module_emit(output, NULL, IR_DEFINITION, "probe", work.term, NULL);
}

int main(int argc, char **argv)
{
	struct ir_runtime runtime;
	struct ir_elaborator elaborator = {0};
	struct ir_compiler compiler = {0};
	if (!ir_runtime_init(&runtime)) return 1;
	int status = 1;
	if (ir_elaborator_init(&elaborator, &runtime) &&
		ir_compiler_init(&compiler, &elaborator.core, &runtime.scalars, 0, NULL) &&
		ir_compiler_profile(&compiler, &runtime.checkpoints))
		status = ir_module_command(argc, argv, &runtime.pi, "diagnostic proposal",
			&runtime, probe);
	ir_elaborator_destroy(&elaborator); ir_runtime_destroy(&runtime);
	return status;
}
