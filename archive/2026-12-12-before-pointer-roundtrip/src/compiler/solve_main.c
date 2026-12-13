#include "runtime.h"
#include "generate.h"
#include "artifact.h"
#include "store.h"

#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

static const struct ir_term *certificate(struct ir_runtime *runtime, const struct ir_term *term)
{
	return ir_inferred_view(&runtime->inferred, term, NULL, NULL) ? ir_inferred_claim(&runtime->inferred, term) : term;
}

static size_t definition(const struct ir_module *module, const char *name)
{
	for (size_t i = module->count; i; --i)
		if (module->statements[i - 1].kind == IR_DEFINITION && !strcmp(module->statements[i - 1].name, name)) return i - 1;
	return SIZE_MAX;
}

static char *unique_name(struct ir_runtime *runtime, const struct ir_module *module, const char *prefix)
{
	char label[64];
	for (size_t i = 0;; ++i) {
		int length = snprintf(label, sizeof(label), "%s%zu", prefix, i);
		if (length < 0 || (size_t)length >= sizeof(label)) return NULL;
		if (definition(module, label) == SIZE_MAX) break;
		if (i == SIZE_MAX) return NULL;
	}
	char *owned = ir_graph_allocate(runtime->graph, strlen(label) + 1);
	if (owned) memcpy(owned, label, strlen(label) + 1);
	return owned;
}

static const struct ir_term *guarded(struct ir_runtime *runtime, const struct ir_module *module,
	const struct ir_term *selected, size_t checkpoint)
{
	const struct ir_term *root = certificate(runtime, selected);
	struct ir_module_statement *statements = NULL; size_t count = 0; struct ir_diagnostic d;
	if (!ir_module_statements(module, &count, &statements, &d)) return NULL;
	for (size_t i = 0; root && i < count; ++i) {
		const struct ir_statement *statement = statements[i].statement;
		if (checkpoint != SIZE_MAX && statement == &module->statements[checkpoint]) continue;
		root = ir_inferred_require(&runtime->inferred, statement, root);
	}
	free(statements); return root;
}

static int assure(struct ir_runtime *runtime, struct ir_module *module, const char *name, struct ir_sequent sequent)
{
	size_t selected = definition(module, name);
	if (selected == SIZE_MAX) return 0;
	struct ir_statement *root = &module->statements[selected];
	if (!ir_inferred_view(&runtime->inferred, root->term, NULL, NULL)) {
		root->term = ir_inferred_term(&runtime->inferred, root->term, &sequent);
		if (!root->term) return 0;
	}
	struct ir_table assurances = {0}; int result = 0;
	size_t original_count = module->count;
	for (size_t i = 0; i < original_count; ++i) {
		const struct ir_statement *statement = &module->statements[i];
		if (statement->kind == IR_ASSURANCE && !ir_table_put(&assurances, statement->term, statement->type, 0, statement->term)) goto done;
	}
	for (size_t i = 0; i < original_count; ++i) {
		const struct ir_statement statement = module->statements[i];
		const struct ir_term *type = statement.type;
		if (statement.kind == IR_DEFINITION || statement.kind == IR_REQUIRED) {
			struct ir_sequent metadata;
			if (!ir_inferred_view(&runtime->inferred, statement.term, NULL, &metadata)) continue;
			type = metadata.classifier;
		}
		if (!ir_module_emit(module, &assurances, IR_ASSURANCE, NULL, statement.term, type)) goto done;
	}
	result = 1;
done:
	free(assurances.entries); return result;
}

static int publish_rewrite(struct ir_runtime *runtime, struct ir_module *module, const char *name, const struct ir_sequent *result)
{
	const struct ir_term *original, *reduced, *confirmation;
	struct ir_sequent before, after;
	if (!ir_rewrite_view(&runtime->rewriter, result, &original, &reduced, &confirmation) ||
		!ir_inferred_view(&runtime->inferred, original, NULL, &before) || !ir_inferred_view(&runtime->inferred, reduced, NULL, &after)) return 0;
	int same = ir_alpha_equal(before.subject, after.subject);
	if (same < 0) return 0;
	if (!same) {
		size_t index = definition(module, name);
		if (index == SIZE_MAX) return 0;
		module->statements[index].term = reduced;
		const char *label = unique_name(runtime, module, "_reduction");
		const struct ir_term *evidence = ir_rewrite_evidence(&runtime->rewriter, result);
		if (!label || !evidence || !ir_module_emit(module, NULL, IR_DEFINITION, label, confirmation, NULL) ||
			!ir_module_emit(module, NULL, IR_REQUIRED, NULL, evidence, NULL)) return 0;
	}
	return assure(runtime, module, name, same ? before : after);
}

int main(int argc, char **argv)
{
	int fresh = 0, position = 1;
	const char *type_name = NULL, *confirmation_name = NULL;
	while (position < argc) {
		if (!fresh && !strcmp(argv[position], "--fresh")) { fresh = 1; ++position; }
		else if (!type_name && !strcmp(argv[position], "--reduce") && position + 1 < argc) { type_name = argv[position + 1]; position += 2; }
		else if (!confirmation_name && !strcmp(argv[position], "--confirm") && position + 1 < argc) { confirmation_name = argv[position + 1]; position += 2; }
		else break;
	}
	uint64_t validation, work;
	if ((confirmation_name && !type_name) || argc - position != 5 || !ir_u64_parse(argv[position + 3], strlen(argv[position + 3]), &validation) ||
		!ir_u64_parse(argv[position + 4], strlen(argv[position + 4]), &work)) {
		fprintf(stderr, "usage: %s [--fresh] [--reduce type-root [--confirm witness-root]] input.a root output.a validation-fuel work-fuel\n", argv[0]); return 1;
	}
	int result = 1;
	struct ir_runtime runtime;
	struct ir_generator generator = {0};
	struct ir_artifact artifact = {0}; struct ir_module *module = NULL; struct ir_resume *resume = NULL;
	struct ir_root_scope roots = {0};
	if (!ir_runtime_init(&runtime) || !ir_generator_init(&generator, &runtime)) goto done;
	ir_artifact_init(&artifact, &runtime.pi);
	struct ir_diagnostic diagnostic;
	if (!ir_artifact_load(&artifact, argv[position], 0, NULL, &diagnostic)) {
		fprintf(stderr, "%s:%zu:%zu: %s\n", argv[position], diagnostic.line, diagnostic.column, diagnostic.message); goto done;
	}
	module = ir_artifact_root(&artifact);
	if (!module->artifact) { fprintf(stderr, "Solve input must be an .a artifact\n"); goto done; }
	if (!ir_graph_roots_begin(runtime.graph, &roots, &artifact, ir_artifact_visit_roots)) goto done;
	ir_graph_collect_after(runtime.graph, 2000000);
	size_t checkpoint = SIZE_MAX;
	for (size_t i = 0; i < module->count; ++i) {
		const struct ir_statement *statement = &module->statements[i];
		const struct ir_term *head = statement->term;
		while (head->kind == IR_APPLICATION) head = head->as.application.function;
		if (statement->kind != IR_DEFINITION || head != runtime.checkpoints.request) continue;
		if (checkpoint != SIZE_MAX) { fprintf(stderr, "multiple verification checkpoints require separate workspaces\n"); goto done; }
		checkpoint = i;
	}
	const char *name = argv[position + 1];
	const struct ir_term *selected = ir_module_export(module, name, strlen(name));
	if (!selected || (checkpoint != SIZE_MAX && !strcmp(module->statements[checkpoint].name, name))) {
		fprintf(stderr, "missing native program root: %s\n", name); goto done;
	}
	const struct ir_term *request = selected;
	if (type_name) {
		const struct ir_term *type = ir_module_export(module, type_name, strlen(type_name));
		if (!type || (checkpoint != SIZE_MAX && !strcmp(module->statements[checkpoint].name, type_name))) {
			fprintf(stderr, "missing native type root: %s\n", type_name); goto done;
		}
		const struct ir_term *type_proof = certificate(&runtime, type);
		struct ir_sequent metadata;
		if (ir_inferred_view(&runtime.inferred, type, NULL, &metadata) && metadata.kind == IR_VALUE)
			type_proof = ir_proof(&runtime.verifier, runtime.pi_rules.value_type, 1, &type_proof);
		const struct ir_term *witness = confirmation_name ? ir_module_export(module, confirmation_name, strlen(confirmation_name)) : NULL;
		if (confirmation_name && (!witness || (checkpoint != SIZE_MAX && !strcmp(module->statements[checkpoint].name, confirmation_name)))) {
			fprintf(stderr, "missing native confirmation root: %s\n", confirmation_name); goto done;
		}
		request = witness ? ir_rewrite_request(&runtime.rewriter, certificate(&runtime, selected), type_proof,
			certificate(&runtime, witness), name, type_name) : ir_generate_rewrite(&generator, certificate(&runtime, selected), type_proof, name, type_name);
	}
	const struct ir_term *guard = request ? guarded(&runtime, module, request, checkpoint) : NULL;
	if (!guard) { fprintf(stderr, "native statements require descriptors and evidence\n"); goto done; }
	const struct ir_term *candidate = checkpoint == SIZE_MAX || fresh
		? ir_checkpoint_new(&runtime.checkpoints, guard) : module->statements[checkpoint].term;
	resume = candidate ? ir_resume_start_bound(&runtime.checkpoints, candidate, guard) : NULL;
	if (!resume) goto done;
	enum ir_resume_status status = ir_resume_advance(resume, validation, work);
	if (status == IR_RESUME_FAULT) { fprintf(stderr, "verification operational failure: %s\n", ir_resume_diagnostic(resume)); goto done; }
	if (status == IR_RESUME_REJECTED) { fprintf(stderr, "checkpoint rejected: %s\n", ir_resume_diagnostic(resume)); goto done; }
	if (status == IR_RESUME_SUCCEEDED) {
		struct ir_sequent sequent;
		if (!ir_resume_result(resume, &sequent)) goto done;
		if (type_name && !confirmation_name && !ir_generated_rewrite_view(&generator, &sequent, &sequent)) goto done;
		if (checkpoint != SIZE_MAX) {
			memmove(module->statements + checkpoint, module->statements + checkpoint + 1, (module->count - checkpoint - 1)*sizeof(*module->statements));
			--module->count;
		}
		if (!(type_name ? publish_rewrite(&runtime, module, name, &sequent) : assure(&runtime, module, name, sequent))) goto done;
	} else {
		const struct ir_term *saved = ir_resume_snapshot(resume);
		if (!saved) goto done;
		if (checkpoint != SIZE_MAX) module->statements[checkpoint].term = saved;
		else {
			char *owned = unique_name(&runtime, module, "_verification");
			if (!owned) goto done;
			if (!ir_module_emit(module, NULL, IR_DEFINITION, owned, saved, NULL)) goto done;
		}
	}
	if (!ir_artifact_save(argv[position + 2], module, &diagnostic)) {
		fprintf(stderr, "%s: %s\n", argv[position + 2], diagnostic.message); goto done;
	}
	const char *state = status == IR_RESUME_SUCCEEDED ? (type_name ? "reduced" : "verified") : status == IR_RESUME_FAILED ? "failed" : status == IR_RESUME_BLOCKED ? "blocked"
		: status == IR_RESUME_VALIDATING ? "validating" : "pending";
	printf("%s: validation=%" PRIu64 " work=%" PRIu64 "; artifact saved\n", state, ir_resume_validation_steps(resume), ir_resume_work_steps(resume));
	result = status == IR_RESUME_FAILED ? 2 : 0;
done:
	ir_graph_roots_end(&roots);
	ir_resume_destroy(resume); ir_artifact_destroy(&artifact); ir_generator_destroy(&generator); ir_runtime_destroy(&runtime); return result;
}
