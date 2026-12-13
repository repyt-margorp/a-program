#include "freshness.h"
#include "declaration.h"
#include "module.h"
#include "compute.h"
#include "memory.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char owner;
static const char token_owner;
static const char token_payload[] = "token";
struct fixture {
	struct ir_graph *graph;
	struct ir_language language;
	struct ir_pi pi;
	struct ir_freshness freshness;
	struct ir_root_scope roots;
	const struct ir_term *operation, *payload_operation, *input;
};

static int encode(void *state, const struct ir_object *object, char **literal)
{
	(void)state;
	if (object->kind != IR_SEMANTIC || object->owner != &token_owner || !object->payload) return 0;
	size_t size = strlen(object->payload) + 1;
	*literal = ir_malloc(size);
	if (!*literal) return 0;
	memcpy(*literal, object->payload, size); return 1;
}

static int decode(void *state, struct ir_graph *graph, const char *literal,
	size_t length, const void **payload)
{
	(void)state;
	char *copy = ir_graph_allocate(graph, length + 1);
	if (!copy) return 0;
	memcpy(copy, literal, length); copy[length] = 0; *payload = copy; return 1;
}

static int roots(void *state, int (*visit)(void *, const struct ir_term *), void *work)
{
	struct fixture *f = state;
	for (size_t i = 0; i < f->language.intrinsics.count; ++i)
		if (!visit(work, f->language.intrinsics.items[i].term)) return 0;
	return 1;
}

static void init(struct fixture *f)
{
	*f = (struct fixture){.graph = ir_graph_create()}; assert(f->graph);
	ir_language_init(&f->language, f->graph);
	assert(ir_declarations_init(&f->language) && ir_pi_init(&f->pi, &f->language) &&
		ir_freshness_init(&f->freshness, &f->language));
	assert(ir_language_codec(&f->language, (struct ir_codec){
		"test_token_v1", &token_owner, IR_SEMANTIC, NULL, encode, decode}));
	f->operation = ir_language_intrinsic(&f->language, "test_nominal_step_v1", &owner);
	f->payload_operation = ir_language_intrinsic(&f->language, "test_payload_step_v1", &owner);
	const struct ir_term *input = ir_declaration(&f->language);
	f->input = ir_application(f->graph, f->operation, input); assert(f->input);
	assert(ir_graph_roots_begin(f->graph, &f->roots, f, roots));
}

static void destroy(struct fixture *f)
{
	ir_graph_roots_end(&f->roots);
	ir_language_destroy(&f->language); ir_graph_destroy(f->graph);
}

static int generate(void *state, struct ir_graph *graph, const struct ir_term *term,
	struct ir_reduction *out)
{
	struct fixture *f = state;
	const struct ir_term *head, *input;
	if (!ir_spine(term, 1, &head, &input)) return 0;
	if (head == f->payload_operation) {
		const struct ir_object *object = ir_object_generate(graph, IR_SEMANTIC, &token_owner, token_payload);
		out->term = object ? ir_reference(graph, object) : NULL;
		return out->term ? 1 : -1;
	}
	if (head != f->operation) return 0;
	/* Canonical atoms and inert object decoding must consume no fresh event. */
	if (!ir_universe(&f->pi, "123") ||
		!ir_language_object(&f->language, "declaration_v1", 14, "v1", 2)) return -1;
	const struct ir_term *declaration = ir_declaration(&f->language);
	const struct ir_object *binder = declaration ? ir_object_create(graph, IR_BINDER, NULL, NULL) : NULL;
	const struct ir_term *reference = binder ? ir_reference(graph, binder) : NULL;
	const struct ir_term *lambda = reference ? ir_lambda(graph, binder, reference) : NULL;
	if (lambda && ir_free_occurs(lambda, binder) != 0) return -2;
	out->term = lambda ? ir_application(graph, declaration, lambda) : NULL;
	return out->term ? 1 : -1;
}

static int step(struct fixture *f, struct ir_fresh_run *run, const struct ir_term **out)
{
	const struct ir_rule rule = {&owner, f, generate};
	const struct ir_identity_source *old = ir_graph_identity_source(f->graph, ir_fresh_source(run));
	int result = ir_compute_step(f->graph, &rule, 1, f->input, IR_WEAK_HEAD, out);
	ir_graph_identity_source(f->graph, old); return result;
}

static struct ir_fresh_run *start(struct fixture *f)
{
	struct ir_fresh_run *run = ir_fresh_start(&f->freshness, f->input, ir_fresh_strategy(&f->freshness));
	assert(run && ir_fresh_ready(run)); return run;
}

static const struct ir_term *entry(struct fixture *f, const struct ir_term *object, const struct ir_term *tail)
{
	const struct ir_term *term = ir_application(f->graph, f->freshness.entry, object);
	return ir_application(f->graph, term, tail);
}

static const struct ir_term *strategy(struct fixture *f, const struct ir_term *log)
{
	return ir_application(f->graph, f->freshness.strategy, log);
}

static char *write_module(struct ir_module *module, size_t *length)
{
	FILE *file = tmpfile(); assert(file);
	struct ir_diagnostic diagnostic = {0}; assert(ir_module_write(file, module, &diagnostic));
	assert(!fflush(file) && !fseek(file, 0, SEEK_END));
	long count = ftell(file); assert(count >= 0); *length = (size_t)count;
	char *text = malloc(*length + 1); assert(text && !fseek(file, 0, SEEK_SET));
	assert(fread(text, 1, *length, file) == *length && !fclose(file));
	text[*length] = 0; return text;
}

static void round_trip(void)
{
	struct fixture f; init(&f);
	struct ir_fresh_run *run = start(&f), *other = start(&f);
	const struct ir_term *result = NULL, *different = NULL;
	/* Switching independent handles must neither merge nor consume identities. */
	assert(step(&f, run, &result) == 1 && step(&f, other, &different) == 1 && result != different);
	assert(result->as.application.function != different->as.application.function);
	const struct ir_term *snapshot = ir_fresh_snapshot(run), *head, *log, *fields[2];
	assert(ir_spine(snapshot, 1, &head, &log) && head == f.freshness.strategy);
	assert(ir_spine(log, 2, &head, fields) && head == f.freshness.entry);
	assert(ir_declaration_view(fields[0]) && fields[0] == result->as.application.function);
	assert(ir_spine(fields[1], 2, &head, fields) && head == f.freshness.entry);
	assert(fields[0]->as.reference->kind == IR_BINDER && fields[1] == f.freshness.empty);
	ir_fresh_destroy(run); ir_fresh_destroy(other);
	struct ir_module module; ir_module_init(&module, &f.pi); module.artifact = 1;
	assert(ir_module_emit(&module, NULL, IR_DEFINITION, "input", f.input, NULL) &&
		ir_module_emit(&module, NULL, IR_DEFINITION, "strategy", snapshot, NULL) &&
		ir_module_emit(&module, NULL, IR_DEFINITION, "expected", result, NULL));
	size_t length; char *text = write_module(&module, &length);
	ir_module_destroy(&module); destroy(&f);
	/* The producer graph is gone; decoding must preserve identities by records. */
	init(&f); ir_module_init(&module, &f.pi);
	struct ir_diagnostic diagnostic = {0};
	assert(ir_module_read(&module, text, length, 0, NULL, &diagnostic)); free(text);
	f.input = ir_module_export(&module, "input", 5);
	snapshot = ir_module_export(&module, "strategy", 8);
	result = ir_module_export(&module, "expected", 8);
	assert(f.input && snapshot && result);
	const struct ir_term *roots[] = {f.input, snapshot, result};
	assert(ir_graph_collect(f.graph, 3, roots));
	run = ir_fresh_start(&f.freshness, f.input, snapshot); assert(run && !ir_fresh_ready(run));
	const struct ir_rule rule = {&owner, &f, generate};
	struct ir_compute work; ir_compute_init(&work, f.graph, &rule, 1, f.input, IR_WEAK_HEAD);
	const struct ir_identity_source *old = ir_graph_identity_source(f.graph, ir_fresh_source(run));
	assert(ir_compute_advance(&work, 0) == IR_COMPUTE_PENDING && work.term == f.input && !work.steps);
	ir_graph_identity_source(f.graph, old);
	assert(!ir_fresh_ready(run));
	const struct ir_term *actual = NULL;
	assert(step(&f, run, &actual) == 1 && actual == result && ir_fresh_ready(run));
	assert(ir_fresh_snapshot(run) == snapshot && !ir_fresh_invalid(run));
	ir_fresh_destroy(run); ir_module_destroy(&module); destroy(&f);
}

static void altered_events(void)
{
	struct fixture f; init(&f);
	const struct ir_term *input = f.input->as.application.argument;
	assert(!ir_fresh_start(&f.freshness, f.input, strategy(&f, entry(&f, input, f.freshness.empty))));
	const struct ir_term *declaration = ir_declaration(&f.language);
	const struct ir_term *twice = entry(&f, declaration, entry(&f, declaration, f.freshness.empty));
	assert(!ir_fresh_start(&f.freshness, f.input, strategy(&f, twice)));
	/* Equal payload and owner with the wrong object kind must still reject. */
	const struct ir_object *wrong_kind = ir_object_create(f.graph, IR_BINDER, declaration->as.reference->owner, NULL);
	const struct ir_term *foreign = ir_language_intrinsic(&f.language, "test_other_owner_v1", &f);
	const struct ir_term *wrong[] = {ir_reference(f.graph, wrong_kind), foreign, declaration};
	for (size_t i = 0; i < sizeof(wrong) / sizeof(*wrong); ++i) {
		struct ir_fresh_run *run = ir_fresh_start(&f.freshness, f.input,
			strategy(&f, entry(&f, wrong[i], f.freshness.empty))); assert(run);
		const struct ir_term *unchanged = input;
		assert(step(&f, run, &unchanged) < 0 && unchanged == input && ir_fresh_invalid(run));
		assert(!ir_fresh_ready(run) && !ir_fresh_snapshot(run)); ir_fresh_destroy(run);
	}
	destroy(&f);
}

static int no_commit(void *state, struct ir_graph *graph, const struct ir_term *term,
	struct ir_reduction *out)
{
	(void)term; (void)out;
	struct fixture *f = state; assert(graph == f->graph);
	return ir_declaration(&f->language) ? 0 : -2;
}

static void neutral_step(void)
{
	struct fixture f; init(&f); struct ir_fresh_run *run = start(&f);
	const struct ir_rule rule = {&owner, &f, no_commit};
	const struct ir_term *before = ir_fresh_snapshot(run), *out = f.input;
	const struct ir_identity_source *old = ir_graph_identity_source(f.graph, ir_fresh_source(run));
	assert(!ir_compute_step(f.graph, &rule, 1, f.input, IR_WEAK_HEAD, &out));
	ir_graph_identity_source(f.graph, old);
	assert(out == f.input && ir_fresh_snapshot(run) == before && !ir_fresh_invalid(run));
	ir_fresh_destroy(run); destroy(&f);
}

static size_t allocations(size_t after)
{
	struct fixture f; init(&f); struct ir_fresh_run *run = start(&f);
	const struct ir_term *before = ir_fresh_snapshot(run), *out = f.input;
	struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	int result = step(&f, run, &out);
	int failed = ir_memory_end(&memory); size_t count = memory.attempts;
	if (after == SIZE_MAX) assert(result == 1 && !failed && out != f.input);
	else {
		assert(result == -2 && failed && out == f.input && ir_fresh_snapshot(run) == before);
		assert(!ir_fresh_invalid(run) && step(&f, run, &out) == 1 && out != f.input);
	}
	ir_fresh_destroy(run); destroy(&f); return count;
}

static size_t payload_replay(size_t after, int changed)
{
	struct fixture f; init(&f);
	f.input = ir_application(f.graph, f.payload_operation, f.input->as.application.argument);
	const char *literal = changed ? "wrong" : token_payload;
	const struct ir_object *decoded = ir_language_object(&f.language, "test_token_v1", 13, literal, strlen(literal));
	assert(decoded && decoded->payload != token_payload);
	const struct ir_term *expected = ir_reference(f.graph, decoded);
	const struct ir_term *trace = strategy(&f, entry(&f, expected, f.freshness.empty));
	struct ir_fresh_run *run = ir_fresh_start(&f.freshness, f.input, trace); assert(run);
	const struct ir_term *out = f.input;
	struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	int result = step(&f, run, &out);
	int failed = ir_memory_end(&memory); size_t count = memory.attempts;
	if (after != SIZE_MAX) {
		assert(result == -2 && failed && out == f.input && !ir_fresh_invalid(run));
		assert(ir_fresh_snapshot(run) && step(&f, run, &out) == 1 && out == expected && ir_fresh_ready(run));
	} else if (changed) assert(result == -1 && !failed && out == f.input && ir_fresh_invalid(run));
	else assert(result == 1 && !failed && out == expected && ir_fresh_ready(run));
	ir_fresh_destroy(run); destroy(&f); return count;
}

int main(void)
{
	round_trip(); altered_events(); neutral_step();
	size_t count = allocations(SIZE_MAX);
	for (size_t i = 0; i < count; ++i) allocations(i);
	size_t replay = payload_replay(SIZE_MAX, 0); payload_replay(SIZE_MAX, 1);
	for (size_t i = 0; i < replay; ++i) payload_replay(i, 0);
	printf("freshness: mixed nominal/binder source-free replay, distinct handles, altered events, neutral rollback and %zu generation/%zu payload-replay allocation faults passed\n", count, replay);
	return 0;
}
