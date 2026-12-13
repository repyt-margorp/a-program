#include "artifact.h"
#include "compile.h"
#include "elaborator.h"

#include <inttypes.h>
#include <stdio.h>

struct checkpoint_roots {
	const struct ir_source_view *source;
	struct ir_checkpoint_view checkpoint;
};

static int visit_inputs(void *state, int (*visit)(void *, const struct ir_term *), void *work)
{
	const struct checkpoint_roots *roots = state;
	return visit(work, roots->checkpoint.registry) && visit(work, roots->checkpoint.strategy) &&
		visit(work, roots->checkpoint.certificate) && ir_source_view_roots(roots->source, visit, work);
}

int main(int argc, char **argv)
{
	if (argc != 2) {
		fprintf(stderr, "usage: %s checkpoint.a\n", argv[0]);
		return 1;
	}
	struct ir_runtime runtime = {0};
	struct ir_elaborator elaborator = {0};
	struct ir_compiler compiler = {0};
	struct ir_artifact artifact = {0};
	struct ir_root_scope scope = {0};
	struct ir_diagnostic diagnostic = {0};
	int status = 1;
	if (!ir_runtime_init(&runtime) || !ir_elaborator_init(&elaborator, &runtime) ||
		!ir_compiler_init(&compiler, &elaborator.core, &runtime.scalars, 0, NULL) ||
		!ir_compiler_profile(&compiler, &runtime.checkpoints)) goto done;
	ir_artifact_init(&artifact, &runtime.pi);
	if (!ir_artifact_load(&artifact, argv[1], 0, NULL, &diagnostic)) goto done;
	const struct ir_module *module = ir_artifact_root(&artifact);
	if (!module || !module->artifact || module->count != 1 || module->dependency_count ||
		!module->source.present || module->statements[0].kind != IR_DEFINITION) {
		diagnostic.message = "expected a source compilation checkpoint";
		goto done;
	}
	const struct ir_term *request = module->statements[0].term;
	struct checkpoint_roots roots = {.source = &module->source};
	if (!ir_checkpoint_view(&runtime.checkpoints, request, &roots.checkpoint) ||
		!ir_graph_roots_begin(runtime.graph, &scope, &roots, visit_inputs) ||
		!ir_graph_collect(runtime.graph, 1, &request)) goto done;
	size_t with_request = ir_graph_term_count(runtime.graph);
	if (!ir_graph_collect(runtime.graph, 0, NULL)) goto done;
	size_t with_inputs = ir_graph_term_count(runtime.graph);
	printf("{\"prefix\":%" PRIu64 ",\"terms_with_checkpoint\":%zu,"
		"\"terms_with_inputs_only\":%zu,\"checkpoint_only_terms\":%zu}\n",
		roots.checkpoint.prefix, with_request, with_inputs, with_request - with_inputs);
	status = 0;
done:
	if (status) fprintf(stderr, "%s\n", diagnostic.message ? diagnostic.message : "checkpoint inspection failed");
	ir_graph_roots_end(&scope);
	ir_artifact_destroy(&artifact);
	ir_elaborator_destroy(&elaborator);
	ir_runtime_destroy(&runtime);
	return status;
}
