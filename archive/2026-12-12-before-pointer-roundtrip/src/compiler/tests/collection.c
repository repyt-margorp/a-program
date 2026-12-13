#include "runtime.h"
#include "module.h"
#include "memory.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

static const char program_owner, emit_owner;
struct operations { struct ir_runtime *runtime; const struct ir_term *emit; };

static int begin(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)verifier;
	struct operations *operations = state;
	if (premises[0].kind != IR_CONTEXT) return 0;
	conclusion->computation = ir_application(operations->runtime->graph, operations->emit, arguments[1]);
	return conclusion->computation ? 2 : -1;
}

static int emit(void *state, struct ir_graph *graph, const struct ir_term *term, struct ir_reduction *out)
{
	(void)graph;
	struct operations *operations = state;
	struct ir_verifier *v = &operations->runtime->verifier;
	const struct ir_term *head, *argument;
	if (!ir_spine(term, 1, &head, &argument) || head != operations->emit) return 0;
	if (argument->kind != IR_LAMBDA) { out->argument = 0; return 2; }
	out->term = ir_sequent_term(v, &(struct ir_sequent){IR_DATA, v->empty_context, argument, v->no_classifier});
	return out->term ? 1 : -1;
}

static char *contents(FILE *file)
{
	long size = ftell(file); assert(size >= 0 && !fseek(file, 0, SEEK_SET));
	char *text = malloc((size_t)size + 1); assert(text);
	assert(fread(text, 1, (size_t)size, file) == (size_t)size);
	text[size] = 0; return text;
}

static char *save(struct ir_runtime *runtime, const struct ir_term *term)
{
	struct ir_statement statement = {IR_DEFINITION, "job", term, NULL};
	struct ir_module module = {.pi = &runtime->pi, .artifact = 1, .statements = &statement, .count = 1};
	FILE *file = tmpfile(); assert(file && ir_module_write(file, &module, NULL));
	char *text = contents(file); assert(!fclose(file)); return text;
}

static void boundary(struct ir_runtime *runtime, int mode)
{
	if (mode == 1) ir_graph_collect_after(runtime->graph, 1);
}

static char *run(int mode)
{
	struct ir_runtime r; assert(ir_runtime_init(&r));
	struct operations operations = {.runtime = &r};
	operations.emit = ir_language_intrinsic(&r.language, "collection_emit_v1", &emit_owner);
	assert(operations.emit && ir_verifier_compute(&r.verifier, (struct ir_rule){&emit_owner, &operations, emit}));
	const struct ir_term *op = ir_language_intrinsic(&r.language, "collection_program_v1", &program_owner);
	assert(op && ir_verifier_program(&r.verifier, op, 2, 1, &operations, begin));
	r.checkpoints.freshness = &r.freshness;
	const struct ir_object *x = ir_object_create(r.graph, IR_BINDER, NULL, NULL);
	const struct ir_object *y = ir_object_create(r.graph, IR_BINDER, NULL, NULL);
	const struct ir_term *vx = ir_reference(r.graph, x), *vy = ir_reference(r.graph, y);
	const struct ir_term *code = ir_application(r.graph, ir_lambda(r.graph, x, ir_lambda(r.graph, y, vx)), vy);
	const struct ir_term *u = ir_proof(&r.verifier, r.pi_rules.universe, 2,
		(const struct ir_term *[]){r.verifier.proof_empty_context, ir_universe(&r.pi, "0")});
	const struct ir_term *program = ir_proof(&r.verifier, op, 2, (const struct ir_term *[]){r.verifier.proof_empty_context, code});
	const struct ir_term *proof = ir_proof(&r.verifier, r.verifier.proof_require, 2, (const struct ir_term *[]){u, program});
	proof = ir_proof(&r.verifier, r.verifier.proof_require, 2, (const struct ir_term *[]){u, proof});
	const struct ir_term *initial = ir_checkpoint_new(&r.checkpoints, proof); assert(initial);
	const struct ir_term *bad = ir_proof(&r.verifier, r.pi_rules.universe, 2,
		(const struct ir_term *[]){r.verifier.proof_empty_context, ir_u64(&r.scalars, 0)});
	const struct ir_term *blocked = ir_proof(&r.verifier, op, 2, (const struct ir_term *[]){r.verifier.proof_empty_context, vy});
	struct ir_module input, decoded, provider;
	ir_module_init(&input, &r.pi); ir_module_init(&decoded, &r.pi); ir_module_init(&provider, &r.pi);
	const struct ir_term *spare = ir_reference(r.graph, ir_object_create(r.graph, IR_BINDER, NULL, NULL));
	assert(spare && ir_namespace_add(&provider.identities, r.graph, "spare", 5, spare));
	input.dependencies = malloc(sizeof(*input.dependencies)); assert(input.dependencies);
	input.dependencies[0] = &provider; input.dependency_count = input.dependency_capacity = 1;
	input.artifact = 1;
	assert(ir_module_emit(&input, NULL, IR_DEFINITION, "initial", initial, NULL));
	assert(ir_module_emit(&input, NULL, IR_DEFINITION, "bad", bad, NULL));
	assert(ir_module_emit(&input, NULL, IR_DEFINITION, "blocked", blocked, NULL));
	struct ir_root_scope input_roots = {0}, decoded_roots = {0};
	assert(ir_graph_roots_begin(r.graph, &input_roots, &input, ir_module_visit_roots));
	assert(ir_graph_roots_begin(r.graph, &decoded_roots, &decoded, ir_module_visit_roots));
	struct ir_resume *resume = ir_resume_start(&r.checkpoints, initial); assert(resume);
	struct ir_verification *other = ir_verification_start(&r.verifier, u); assert(other);
	if (mode) ir_graph_collect_after(r.graph, 1);
	FILE *trace = tmpfile(); assert(trace);
	enum ir_resume_status status = IR_RESUME_PENDING;
	for (size_t i = 0; status == IR_RESUME_PENDING || status == IR_RESUME_VALIDATING; ++i) {
		assert(i < 1000); boundary(&r, mode);
		status = ir_resume_advance(resume, 1000, 1);
		assert(status == IR_RESUME_PENDING || status == IR_RESUME_SUCCEEDED);
		char *text = save(&r, ir_resume_snapshot(resume)); assert(fputs(text, trace) >= 0);
		if (i == 3) {
			assert(ir_module_read(&decoded, text, strlen(text), 0, NULL, NULL));
			ir_resume_destroy(resume);
			resume = ir_resume_start(&r.checkpoints, ir_module_export(&decoded, "job", 3)); assert(resume);
		}
		free(text); boundary(&r, mode);
		enum ir_compute_status b = ir_verification_advance(other, 1);
		assert(b == IR_COMPUTE_PENDING || b == IR_COMPUTE_DONE);
	}
	struct ir_sequent result; assert(status == IR_RESUME_SUCCEEDED && ir_resume_result(resume, &result));
	assert(result.kind == IR_DATA && result.subject->kind == IR_LAMBDA);
	const struct ir_term *body = result.subject->as.lambda.body;
	assert(body->kind == IR_REFERENCE && body->as.reference != result.subject->as.lambda.binder);
	assert(ir_free_occurs(result.subject, body->as.reference) == 1);
	boundary(&r, mode); assert(ir_verification_advance(other, 1000) == IR_COMPUTE_DONE);
	assert(ir_verification_result(other, &result) && result.kind == IR_VALUE_TYPE);
	ir_verification_destroy(other); ir_resume_destroy(resume);
	const struct ir_term *negative[] = {bad, blocked};
	for (size_t i = 0; i < 2; ++i) {
		struct ir_verification *v = ir_verification_start(&r.verifier, negative[i]); assert(v);
		enum ir_compute_status checked = IR_COMPUTE_PENDING;
		while (checked == IR_COMPUTE_PENDING) { boundary(&r, mode); checked = ir_verification_advance(v, 1); }
		assert(checked == (i ? IR_COMPUTE_BLOCKED : IR_COMPUTE_ERROR) && !ir_verification_result(v, NULL));
		ir_verification_destroy(v);
	}
	/* A recycled weak key cannot retain the old node's exportability answer. */
	assert(ir_graph_collect(r.graph, 0, NULL));
	const struct ir_term *unsafe = ir_application(r.graph, op, op); assert(unsafe);
	assert(ir_verifier_exportable(&r.verifier, unsafe) == 0);
	assert(ir_graph_collect(r.graph, 0, NULL));
	const struct ir_term *safe = ir_application(r.graph, r.verifier.empty_context, r.verifier.empty_context);
	assert(safe == unsafe && ir_verifier_exportable(&r.verifier, safe) == 1);
	assert(ir_namespace_find(&provider.identities, "spare", 5) == spare && ir_graph_owns(r.graph, spare));
	char *text = contents(trace); assert(!fclose(trace));
	ir_graph_roots_end(&input_roots); ir_graph_roots_end(&decoded_roots);
	ir_module_destroy(&input); ir_module_destroy(&decoded); ir_module_destroy(&provider); assert(ir_runtime_destroy(&r));
	return text;
}

static void boundary_fault(void)
{
	struct ir_runtime r; assert(ir_runtime_init(&r));
	struct ir_verification *v = ir_verification_start(&r.verifier, r.verifier.proof_empty_context); assert(v);
	const struct ir_term *before = ir_verification_residual(v);
	ir_graph_collect_after(r.graph, 1);
	struct ir_memory_scope memory; ir_memory_begin(&memory, 0);
	assert(ir_verification_advance(v, 0) == IR_COMPUTE_PENDING && !memory.attempts);
	assert(ir_verification_advance(v, 1) == IR_COMPUTE_FAULT);
	assert(ir_memory_end(&memory) && !ir_verification_steps(v) && !ir_graph_epoch(r.graph));
	assert(ir_verification_residual(v) == before && !ir_verification_result(v, NULL));
	ir_verification_destroy(v);
	v = ir_verification_start(&r.verifier, r.verifier.proof_empty_context); assert(v);
	assert(ir_verification_advance(v, 1000) == IR_COMPUTE_DONE && ir_graph_epoch(r.graph));
	ir_verification_destroy(v); assert(ir_runtime_destroy(&r));
}

int main(void)
{
	boundary_fault();
	char *ordinary = run(0), *forced = run(1), *automatic = run(2);
	assert(!strcmp(ordinary, forced) && !strcmp(ordinary, automatic));
	free(ordinary); free(forced); free(automatic);
	puts("collection: exact artifact/binder traces, replay, interleaved handles, false/blocked claims and recycled weak keys passed");
	return 0;
}
