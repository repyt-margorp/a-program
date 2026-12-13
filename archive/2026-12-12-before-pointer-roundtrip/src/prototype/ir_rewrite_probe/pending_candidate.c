#include "elaborator.h"
#include "compile.h"
#include "module_cli.h"

#include <stdio.h>

struct candidate_state { struct ir_runtime *runtime; struct ir_compiler *compiler; };

/* Descriptive extraction only. An admission frontier already holds a complete
 * candidate, but this function does not validate its proof or source relation.
 * The exported native root requires a fresh independent certificate check. */
static int export_candidate(void *state, const struct ir_module *input,
	struct ir_module *output, struct ir_diagnostic *diagnostic)
{
	struct candidate_state *context = state;
	struct ir_compiler *compiler = context->compiler;
	struct ir_checkpoint_view view;
	const struct ir_term *head, *fields[6], *pair[2], *row[6];
	if (input->count != 1 || !ir_checkpoint_view(&context->runtime->checkpoints, input->statements[0].term, &view)) {
		diagnostic->message = "expected one diagnostic checkpoint"; return 0;
	}
	const struct ir_term *cursor = view.residual;
	while (ir_spine(cursor, 5, &head, fields) && head == context->runtime->verifier.commit) cursor = fields[4];
	if (!ir_spine(cursor, 6, &head, fields) || head != compiler->admit ||
		!ir_spine(fields[1], 2, &head, pair) || head != compiler->entry ||
		!ir_spine(pair[0], 6, &head, row) || head != compiler->statement) {
		diagnostic->message = "expected a complete candidate at native admission"; return 0;
	}
	const struct ir_term *subject = row[3], *plan = fields[0];
	const char *name = ir_label_view(row[1], IR_LABEL_COMPILE);
	while (plan != fields[1]) {
		if (!ir_spine(plan, 2, &head, pair) || head != compiler->entry ||
			!ir_spine(pair[0], 6, &head, row) || head != compiler->statement) return 0;
		uint64_t kind;
		if (ir_u64_view(row[0], &kind) && kind == IR_DEFINITION && row[3] == subject)
			name = ir_label_view(row[1], IR_LABEL_COMPILE);
		plan = pair[1];
	}
	if (!ir_inferred_view(compiler->source->inferred, fields[4], NULL, NULL) ||
		ir_verifier_exportable(&context->runtime->verifier, fields[4]) != 1 ||
		!ir_module_emit(output, NULL, IR_DEFINITION, "candidate", fields[4], NULL)) {
		diagnostic->message = "candidate is not a complete native descriptor"; return 0;
	}
	output->artifact = 1;
	printf("untrusted candidate associated with %s; independent Native checking required\n", name ? name : "unnamed statement");
	return 1;
}

int main(int argc, char **argv)
{
	struct ir_runtime runtime = {0}; struct ir_elaborator elaborator = {0}; struct ir_compiler compiler = {0};
	if (!ir_runtime_init(&runtime)) return 1;
	struct candidate_state state = {&runtime, &compiler};
	int status = 1;
	if (ir_elaborator_init(&elaborator, &runtime) &&
		ir_compiler_init(&compiler, &elaborator.core, &runtime.scalars, 0, NULL))
		status = ir_module_command(argc, argv, &runtime.pi, "untrusted native candidate", &state, export_candidate, NULL);
	ir_elaborator_destroy(&elaborator); ir_runtime_destroy(&runtime); return status;
}
