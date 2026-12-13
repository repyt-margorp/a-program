#define _POSIX_C_SOURCE 200809L

#include "source_result.h"
#include "elaborator.h"
#include "compile.h"
#include "artifact.h"
#include "memory.h"
#include "store.h"

#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

struct fixture {
	struct ir_runtime runtime;
	struct ir_elaborator elaborator;
	struct ir_compiler compiler;
	struct ir_module source, native;
	struct ir_root_scope roots;
	const struct ir_term *original, *reduced, *confirmation, *record;
	size_t selected, required;
};

static int roots(void *state, int (*visit)(void *, const struct ir_term *), void *work)
{
	struct fixture *f = state;
	return ir_module_visit_roots(&f->source, visit, work) && ir_module_visit_roots(&f->native, visit, work);
}

static const struct ir_term *record(struct fixture *f, const char *name)
{
	struct ir_runtime *r = &f->runtime;
	const struct ir_term *type = ir_module_export(&f->native, "T", 1);
	const struct ir_term *type_proof = ir_inferred_claim(&r->inferred, type);
	struct ir_sequent metadata; assert(ir_inferred_view(&r->inferred, type, NULL, &metadata));
	if (metadata.kind == IR_VALUE) type_proof = ir_proof(&r->verifier, r->pi_rules.value_type, 1, &type_proof);
	const struct ir_term *proof = ir_rewrite_request(&r->rewriter,
		ir_inferred_claim(&r->inferred, f->original), type_proof, NULL, name, "T");
	struct ir_verification *v = proof ? ir_verification_start(&r->verifier, proof) : NULL;
	enum ir_compute_status status = v ? ir_verification_advance(v, UINT64_MAX) : IR_COMPUTE_FAULT;
	if (status != IR_COMPUTE_DONE) {
		const struct ir_term *failure = v ? ir_verification_failure(v) : NULL;
		while (failure && failure->kind == IR_APPLICATION) failure = failure->as.application.function;
		const char *operation = failure && failure->kind == IR_REFERENCE ? ir_language_name(&r->language, failure->as.reference) : NULL;
		fprintf(stderr, "source-result record status %d, type phase %d, failing operation %s\n", status, metadata.kind, operation ? operation : "unknown");
	}
	assert(status == IR_COMPUTE_DONE);
	struct ir_sequent result; assert(ir_verification_result(v, &result));
	assert(ir_rewrite_view(&r->rewriter, &result, NULL, &f->reduced, &f->confirmation));
	const struct ir_term *evidence = ir_rewrite_evidence(&r->rewriter, &result); assert(evidence);
	ir_verification_destroy(v); return evidence;
}

static void init(struct fixture *f, const char *text)
{
	*f = (struct fixture){0};
	struct ir_runtime *r = &f->runtime;
	assert(ir_runtime_init(r) && ir_elaborator_init(&f->elaborator, r) &&
		ir_compiler_init(&f->compiler, &f->elaborator.core, &r->scalars, 0, NULL));
	ir_module_init(&f->source, &r->pi); ir_module_init(&f->native, &r->pi);
	assert(ir_graph_roots_begin(r->graph, &f->roots, f, roots));
	struct ir_diagnostic d;
	assert(ir_module_read(&f->source, text, strlen(text), 0, NULL, &d) &&
		ir_compile_module(&f->compiler, &f->source, &f->native, &d));
	f->selected = SIZE_MAX;
	for (size_t i = 0; i < f->native.count; ++i)
		if (f->native.statements[i].kind == IR_DEFINITION && !strcmp(f->native.statements[i].name, "main")) f->selected = i;
	assert(f->selected != SIZE_MAX);
	f->original = f->native.statements[f->selected].term;
	f->record = record(f, "main");
	f->native.statements[f->selected].term = f->reduced;
	assert(ir_module_emit(&f->native, NULL, IR_DEFINITION, "_reduction0", f->confirmation, NULL));
	f->required = f->native.count;
	assert(ir_module_emit(&f->native, NULL, IR_REQUIRED, NULL, f->record, NULL));
}

static void destroy(struct fixture *f)
{
	ir_graph_roots_end(&f->roots); ir_module_destroy(&f->source); ir_module_destroy(&f->native);
	ir_elaborator_destroy(&f->elaborator); assert(ir_runtime_destroy(&f->runtime));
}

static const char program[] = "T:=#U2;main:=#EXTRACT ((\\A:#U2=>A) #U1);"
	"other:=#EXTRACT ((\\A:#U2=>A) (#U (#U1->#U1)));main::T;";

static void write_prior(const char *path)
{
	FILE *file = fopen(path, "wb"); assert(file);
	assert(fwrite("previous source\n", 1, 16, file) == 16 && !fclose(file));
}

static void prior_unchanged(const char *path)
{
	FILE *file = fopen(path, "rb"); assert(file);
	char bytes[32] = {0}; assert(fread(bytes, 1, sizeof(bytes), file) == 16 && !fclose(file));
	assert(!strcmp(bytes, "previous source\n"));
}

static size_t allocation_fault(size_t after)
{
	struct fixture f; init(&f, program);
	char directory[] = "/tmp/ir-source-result-fault-XXXXXX"; assert(mkdtemp(directory));
	char path[256]; int length = snprintf(path, sizeof(path), "%s/output.p", directory);
	assert(length > 0 && (size_t)length < sizeof(path)); write_prior(path);
	struct ir_source_token *tokens = f.native.source.tokens;
	const struct ir_term *original_anchor = f.native.source.items[1].result;
	ir_graph_collect_after(f.runtime.graph, 1);
	struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	struct ir_diagnostic d; int saved = ir_source_result_save(&f.runtime.rewriter, &f.native, path, &d);
	int failed = ir_memory_end(&memory);
	if (after == SIZE_MAX) assert(saved && !failed);
	else {
		assert(!saved && failed && d.message); prior_unchanged(path);
		assert(ir_source_result_save(&f.runtime.rewriter, &f.native, path, &d));
	}
	assert(f.native.source.tokens == tokens && f.native.source.items[1].result == original_anchor &&
		f.native.statements[f.selected].term == f.reduced);
	assert(ir_graph_collect(f.runtime.graph, 0, NULL));
	assert(ir_source_result_save(&f.runtime.rewriter, &f.native, path, &d));
	assert(!unlink(path) && !rmdir(directory));
	destroy(&f); return memory.attempts;
}

static void save_fixture(struct fixture *f, const char *directory, const char *name)
{
	char path[4096]; int length = snprintf(path, sizeof(path), "%s/%s.a", directory, name);
	struct ir_diagnostic d; assert(length > 0 && (size_t)length < sizeof(path));
	assert(ir_artifact_save(path, &f->native, &d));
}

static void fixtures(const char *directory)
{
	struct fixture f; init(&f, program);
	save_fixture(&f, directory, "good");
	assert(ir_module_emit(&f.native, NULL, IR_DEFINITION, "generated_unknown",
		ir_module_export(&f.native, "other", 5), NULL));
	save_fixture(&f, directory, "unknown-root"); --f.native.count;
	struct ir_statement assertion = {0};
	for (size_t i = 0; i < f.native.count; ++i)
		if (f.native.statements[i].kind == IR_EXPECTATION) assertion = f.native.statements[i];
	assert(assertion.term && ir_reserve((void **)&f.native.statements, &f.native.capacity,
		f.native.count + 1, sizeof(*f.native.statements)));
	memmove(f.native.statements + 1, f.native.statements, f.native.count * sizeof(*f.native.statements));
	f.native.statements[0] = assertion; ++f.native.count;
	save_fixture(&f, directory, "prefix-expectation");
	f.native.statements[0].type = ir_universe(&f.runtime.pi, "0");
	save_fixture(&f, directory, "false-prefix");
	memmove(f.native.statements, f.native.statements + 1, (--f.native.count) * sizeof(*f.native.statements));
	f.native.count = f.required; save_fixture(&f, directory, "missing-record"); ++f.native.count;
	const struct ir_term *other = ir_module_export(&f.native, "other", 5);
	struct ir_sequent a, b;
	assert(ir_inferred_view(&f.runtime.inferred, f.reduced, NULL, &a) &&
		ir_inferred_view(&f.runtime.inferred, other, NULL, &b));
	assert(a.kind == b.kind && a.context == b.context && a.classifier == b.classifier && a.subject != b.subject);
	f.native.statements[f.selected].term = other; save_fixture(&f, directory, "unrelated-value");
	f.native.statements[f.selected].term = f.reduced;
	const struct ir_term *wrong_selector = record(&f, "other");
	f.native.statements[f.required].term = wrong_selector; save_fixture(&f, directory, "wrong-selector");
	f.native.statements[f.required].term = f.record;
	/* A coordinated forged description can fool pointer correspondence;
	 * independent admission must still reject its unchanged certificate. */
	const struct ir_term *certificate, *before, *after, *confirmation;
	struct ir_sequent forged;
	assert(ir_inferred_view(&f.runtime.inferred, f.record, &certificate, &forged) &&
		ir_rewrite_view(&f.runtime.rewriter, &forged, &before, &after, &confirmation));
	forged.subject = ir_application(f.runtime.graph, ir_application(f.runtime.graph,
		ir_application(f.runtime.graph, f.runtime.rewriter.result, before), other), confirmation);
	f.native.statements[f.required].term = ir_inferred_term(&f.runtime.inferred, certificate, &forged);
	f.native.statements[f.selected].term = other; save_fixture(&f, directory, "forged-record");
	f.native.statements[f.required].term = f.record;
	const struct ir_term *empty = f.runtime.verifier.empty_context;
	struct ir_sequent context = {IR_CONTEXT, empty, empty, f.runtime.verifier.no_classifier};
	f.native.statements[f.selected].term = ir_inferred_term(&f.runtime.inferred,
		f.runtime.verifier.proof_empty_context, &context); save_fixture(&f, directory, "wrong-phase");
	destroy(&f);
	init(&f, "Nat:=@{zero:*;};Other:=@{zero:*;};T:=Nat;main:=#EXTRACT ((\\x:Nat=>x) Nat.zero);other:=#EXTRACT ((\\x:Other=>x) Other.zero);main::T;other::Other;");
	assert(ir_inferred_view(&f.runtime.inferred, f.reduced, NULL, &a) &&
		ir_inferred_view(&f.runtime.inferred, ir_module_export(&f.native, "other", 5), NULL, &b));
	assert(a.kind == b.kind && a.context == b.context && a.classifier != b.classifier);
	f.native.statements[f.selected].term = ir_module_export(&f.native, "other", 5);
	save_fixture(&f, directory, "foreign-nominal"); destroy(&f);
}

int main(int argc, char **argv)
{
	if (argc == 3 && !strcmp(argv[1], "--fixtures")) { fixtures(argv[2]); return 0; }
	assert(argc == 1);
	size_t faults = allocation_fault(SIZE_MAX); assert(faults);
	for (size_t i = 0; i < faults; ++i) allocation_fault(i);
	printf("source-result: native checked projection, unchanged source anchors/current roots, GC and %zu complete admission/source-publication allocation-fault retries passed\n", faults);
	return 0;
}
