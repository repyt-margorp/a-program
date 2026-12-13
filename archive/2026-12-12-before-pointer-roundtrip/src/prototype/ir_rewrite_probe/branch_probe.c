#include "elaborator.h"
#include "compile.h"
#include "module_cli.h"

#include <inttypes.h>

/* A changed diagnostic branch is computed through the ordinary driver.
 * An inferred result remains a proposal until the independent Native checker
 * admits its complete certificate; it is never a source checkpoint. */
static int probe(void *state, const struct ir_module *input,
	struct ir_module *output, struct ir_diagnostic *diagnostic)
{
	struct ir_runtime *runtime = state;
	const struct ir_term *term = ir_module_export(input, "probe", 5);
	if (!term) { diagnostic->message = "missing probe root"; return 0; }
	struct ir_compute work;
	ir_compute_init(&work, runtime->graph, runtime->verifier.computations,
		runtime->verifier.computation_count, term, IR_WEAK_HEAD);
	ir_compute_advance(&work, UINT64_C(3000000));
	printf("diagnostic status=%d work=%" PRIu64 "\n", work.status, work.steps);
	int inferred = ir_inferred_view(&runtime->inferred, work.term, NULL, NULL);
	/* This flag identifies a certificate container, not proof admission. */
	output->artifact = inferred;
	int result = ir_module_emit(output, NULL, IR_DEFINITION, inferred ? "branch" : "residual", work.term, NULL);
	return result;
}

int main(int argc, char **argv)
{
	struct ir_runtime runtime = {0}; struct ir_elaborator elaborator = {0}; struct ir_compiler compiler = {0};
	if (!ir_runtime_init(&runtime)) return 1;
	int result = 1;
	if (ir_elaborator_init(&elaborator, &runtime) &&
		ir_compiler_init(&compiler, &elaborator.core, &runtime.scalars, 0, NULL) &&
		ir_compiler_profile(&compiler, &runtime.checkpoints))
		result = ir_module_command(argc, argv, &runtime.pi, "untrusted branch proposal", &runtime, probe, NULL);
	ir_elaborator_destroy(&elaborator); ir_runtime_destroy(&runtime); return result;
}
