#include "lower.h"
#include "artifact.h"
#include "datatype_induction.h"
#include "declaration.h"
#include "store.h"
#include "memory.h"

#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

static int lower(struct ir_runtime *r, const struct ir_sequent *entry, const char *output, int reference, int argc, char **argv)
{
	struct nc_program program = {0}; int status = 0;
	size_t before = ir_graph_term_count(r->graph);
	struct ir_diagnostic diagnostic = {0};
	if (!nc_program_init(&program, r) || !nc_program_build(&program, entry->subject)) goto done;
	if ((output || reference) && !nc_program_list_abi(&program, entry)) {
		if (!program.error) program.error = "entry type does not support the nominal List Nat ABI";
		goto done;
	}
	if (ir_graph_term_count(r->graph) != before) { program.error = "analysis changed input graph"; goto done; }
	status = reference ? nc_program_reference(&program, argc, argv, stdout) :
		output ? nc_program_save(&program, output, &diagnostic) : nc_program_inventory(&program, stdout);
	if (reference && ir_graph_term_count(r->graph) != before) {
		program.error = "reference execution allocated in the input graph"; status = 0;
	}
	if (status && output) fprintf(stderr, "emitted %zu native expression functions, %zu induction branches, %zu pointwise fields\n",
		program.count, program.branch_count, program.pointwise_fields);
done:
	if (!status) fprintf(stderr, "native C: %s\n", diagnostic.message ? diagnostic.message :
		(program.error ? program.error : "lowering failure"));
	nc_program_destroy(&program); return status;
}

int main(int argc, char **argv)
{
	int batch = argc > 1 && !strcmp(argv[1], "--native-batch");
	int reference = batch || (argc > 1 && !strcmp(argv[1], "--native"));
	if (reference) { --argc; ++argv; }
	if ((reference && argc < 3) || (!reference && argc != 3 && argc != 4)) {
		fprintf(stderr, "usage: native-c-inspect input.a export [output.c] | --native input.a export [numbers...] | --native-batch input.a export [numbers... -- numbers...]\n"); return 1;
	}
	struct ir_runtime r;
	if (!ir_runtime_init(&r)) { ir_runtime_destroy(&r); return 2; }
	int status = 1;
	struct ir_artifact artifact; ir_artifact_init(&artifact, &r.pi);
	struct ir_module_statement *statements = NULL; size_t count = 0;
	struct ir_verification *verification = NULL;
	struct ir_root_scope roots = {0};
	struct ir_diagnostic diagnostic = {0};
	if (!ir_artifact_load(&artifact, argv[1], 0, NULL, &diagnostic)) {
		fprintf(stderr, "cannot load artifact: %s\n", diagnostic.message); goto done;
	}
	struct ir_module *module = ir_artifact_root(&artifact);
	if (!module || !module->artifact || !ir_graph_roots_begin(r.graph, &roots, &artifact, ir_artifact_visit_roots)) goto done;
	const struct ir_term *selected = ir_module_export(module, argv[2], strlen(argv[2]));
	const struct ir_term *guarded = selected ? ir_inferred_claim(&r.inferred, selected) : NULL;
	if (!guarded || !ir_module_statements(module, &count, &statements, &diagnostic)) goto done;
	for (size_t i = 0; i < count; ++i) {
		guarded = ir_inferred_require(&r.inferred, statements[i].statement, guarded);
		if (!guarded) goto done;
	}
	verification = ir_verification_start(&r.verifier, guarded);
	struct ir_sequent conclusion;
	if (!verification || ir_verification_advance(verification, UINT64_MAX) != IR_COMPUTE_DONE ||
		!ir_verification_result(verification, &conclusion) || conclusion.context != r.verifier.empty_context ||
		(conclusion.kind != IR_VALUE && conclusion.kind != IR_COMPUTATION)) goto done;
	fprintf(stderr, "native admission: %" PRIu64 " transitions; every module obligation checked\n", ir_verification_steps(verification));
	ir_verification_destroy(verification); verification = NULL;
	if (batch) {
		status = 0; int start = 3;
		for (int i = 3; i <= argc; ++i) if (i == argc || !strcmp(argv[i], "--")) {
			if (!lower(&r, &conclusion, NULL, 1, i - start, argv + start)) { status = 2; break; }
			start = i + 1;
		}
	} else status = lower(&r, &conclusion, !reference && argc == 4 ? argv[3] : NULL, reference, argc - 3, argv + 3) ? 0 : 2;
done:
	ir_verification_destroy(verification); free(statements); ir_graph_roots_end(&roots);
	ir_artifact_destroy(&artifact);
	if (!ir_runtime_destroy(&r)) return 2;
	return status;
}
