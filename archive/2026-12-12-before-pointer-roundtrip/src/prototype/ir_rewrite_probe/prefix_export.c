#include "elaborator.h"
#include "compile.h"
#include "module_cli.h"
#include "store.h"

#include <stdio.h>
#include <stdlib.h>

struct prefix_state { struct ir_runtime *runtime; struct ir_compiler *compiler; };

/* Diagnostic extraction only. Reuse the ordinary row decoder for the stored
 * prefix, without treating the checkpoint's rows as admitted evidence. The
 * emitted container must undergo fresh independent native checking. */
static int export_prefix(void *state, const struct ir_module *input,
	struct ir_module *output, struct ir_diagnostic *diagnostic)
{
	struct prefix_state *context = state;
	struct ir_runtime *runtime = context->runtime;
	struct ir_compiler *compiler = context->compiler;
	struct ir_checkpoint_view view;
	if (input->count != 1 || !ir_checkpoint_view(&runtime->checkpoints, input->statements[0].term, &view)) {
		diagnostic->message = "expected one diagnostic checkpoint"; return 0;
	}
	const struct ir_term *cursor = view.residual, *head, *fields[6], *pair[2];
	while (ir_spine(cursor, 5, &head, fields) && head == runtime->verifier.commit) cursor = fields[4];
	if (!((ir_spine(cursor, 5, &head, fields) && head == compiler->synth) ||
		(ir_spine(cursor, 6, &head, fields) && head == compiler->admit))) {
		diagnostic->message = "expected a compiler synthesis/admission frontier"; return 0;
	}
	const struct ir_term *rows = fields[3], *planned = fields[0], *pending = fields[1];
	const struct ir_term **prefix = NULL;
	size_t count = 0, capacity = 0;
	int result = 0;
	while (planned != pending) {
		if (!ir_spine(planned, 2, &head, pair) || head != compiler->entry ||
			!ir_reserve((void **)&prefix, &capacity, count + 1, sizeof(*prefix))) goto done;
		prefix[count++] = pair[0]; planned = pair[1];
	}
	planned = compiler->source->empty;
	for (size_t i = count; planned && i; --i)
		planned = ir_elaboration_apply(compiler->source, compiler->entry, 2,
			(const struct ir_term *[]){prefix[i - 1], planned});
	const struct ir_term *classifier = planned ? ir_elaboration_apply(compiler->source, compiler->result, 1, &planned) : NULL;
	struct ir_sequent description = {IR_DATA, runtime->verifier.empty_context, rows, classifier};
	if (!classifier || !ir_compile_output(compiler, &description, NULL, output, diagnostic)) goto done;
	printf("untrusted stored prefix: %zu source rows; no compilation completion claimed\n", count);
	result = 1;
done:
	free(prefix); return result;
}

int main(int argc, char **argv)
{
	struct ir_runtime runtime = {0};
	struct ir_elaborator elaborator = {0};
	struct ir_compiler compiler = {0};
	if (!ir_runtime_init(&runtime)) return 1;
	struct prefix_state state = {&runtime, &compiler};
	int status = 1;
	if (ir_elaborator_init(&elaborator, &runtime) &&
		ir_compiler_init(&compiler, &elaborator.core, &runtime.scalars, 0, NULL) &&
		ir_compiler_profile(&compiler, &runtime.checkpoints))
		status = ir_module_command(argc, argv, &runtime.pi, "untrusted stored prefix", &state, export_prefix, NULL);
	ir_elaborator_destroy(&elaborator); ir_runtime_destroy(&runtime); return status;
}
