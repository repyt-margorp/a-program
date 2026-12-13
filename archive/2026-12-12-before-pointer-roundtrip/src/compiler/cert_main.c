#include "runtime.h"
#include "artifact.h"

#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

/* Source-free admission of certificates and compiled descriptors. Every saved
 * descriptor field and program check is revalidated, including siblings. */
static const struct ir_term *certificate(struct ir_inferred *inferred, const struct ir_term *term)
{
	return ir_inferred_view(inferred, term, NULL, NULL) ? ir_inferred_claim(inferred, term) : term;
}

int main(int argc, char **argv)
{
	if (argc != 3) { fprintf(stderr, "usage: %s input.a certificate-root\n", argv[0]); return 1; }
	int status = 1;
	struct ir_runtime runtime;
	struct ir_artifact artifact = {0};
	struct ir_module *module = NULL;
	struct ir_module_statement *statements = NULL; size_t count = 0;
	struct ir_root_scope roots = {0};
	struct ir_verification *verification = NULL;
	if (!ir_runtime_init(&runtime)) goto done;
	struct ir_verifier *verifier = &runtime.verifier;
	struct ir_inferred *inferred = &runtime.inferred;
	ir_artifact_init(&artifact, &runtime.pi);
	struct ir_diagnostic diagnostic;
	if (!ir_artifact_load(&artifact, argv[1], 0, NULL, &diagnostic)) {
		fprintf(stderr, "%s:%zu:%zu: %s\n", argv[1], diagnostic.line, diagnostic.column, diagnostic.message); goto done;
	}
	module = ir_artifact_root(&artifact);
	if (!module->artifact) { fprintf(stderr, "certificate input must be an .a artifact\n"); goto done; }
	if (!ir_graph_roots_begin(runtime.graph, &roots, &artifact, ir_artifact_visit_roots)) goto done;
	ir_graph_collect_after(runtime.graph, 2000000);
	const struct ir_term *selected = ir_module_export(module, argv[2], strlen(argv[2]));
	if (!selected) { fprintf(stderr, "missing certificate root: %s\n", argv[2]); goto done; }
	const struct ir_term *guarded = certificate(inferred, selected);
	if (!guarded) goto done;
	if (!ir_module_statements(module, &count, &statements, &diagnostic)) goto done;
	for (size_t i = 0; i < count; ++i) {
		const struct ir_statement *statement = statements[i].statement;
		guarded = ir_inferred_require(inferred, statement, guarded);
		if (!guarded) { fprintf(stderr, "native statements require descriptors and evidence\n"); goto done; }
	}
	verification = ir_verification_start(verifier, guarded);
	if (!verification) goto done;
	/* All required certificates share one verification DAG and result memo. */
	struct ir_sequent sequent;
	enum ir_compute_status checked = ir_verification_advance(verification, UINT64_MAX);
	if (checked == IR_COMPUTE_FAULT) { fprintf(stderr, "certificate checking operational failure\n"); goto done; }
	if (checked == IR_COMPUTE_BLOCKED) { fprintf(stderr, "certificate checking blocked\n"); goto done; }
	if (checked != IR_COMPUTE_DONE || !ir_verification_result(verification, &sequent)) {
		const struct ir_term *failure = ir_verification_failure(verification);
		const char *name = "required dependency";
		for (size_t i = 0; i < count; ++i)
			if (statements[i].statement->term == failure && statements[i].statement->name) name = statements[i].statement->name;
		fprintf(stderr, "certificate rejected: %s\n", name); goto done;
	}
	printf("verified certificate %s (%" PRIu64 " transitions; %s context; all certificate obligations checked)\n",
		argv[2], ir_verification_steps(verification), sequent.context == verifier->empty_context ? "empty" : "explicit");
	status = 0;
done:
	ir_graph_roots_end(&roots);
	ir_verification_destroy(verification); free(statements); ir_artifact_destroy(&artifact);
	ir_runtime_destroy(&runtime);
	return status;
}
