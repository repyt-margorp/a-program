#include "core.h"
#include "memory.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static size_t free_fault(size_t roots_count, const struct ir_term *const *roots,
	size_t count, const struct ir_binding *bindings, size_t after)
{
	unsigned char selected[80]; assert(count <= sizeof(selected));
	memset(selected, 0x55, sizeof(selected));
	struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	int result = ir_free_closure(roots_count, roots, count, bindings, selected);
	int failed = ir_memory_end(&memory);
	if (after == SIZE_MAX) assert(result == 1 && !failed);
	else {
		assert(result == -1 && failed);
		for (size_t i = 0; i < count; ++i) assert(selected[i] == 0x55);
		assert(ir_free_closure(roots_count, roots, count, bindings, selected) == 1);
	}
	return memory.attempts;
}

static void free_dependencies(void)
{
	struct ir_graph *graph = ir_graph_create(); assert(graph);
	struct ir_binding fields[80]; const struct ir_term *values[80];
	for (size_t i = 0; i < 80; ++i) {
		fields[i] = (struct ir_binding){ir_object_create(graph, IR_BINDER, NULL, NULL), NULL};
		values[i] = ir_reference(graph, fields[i].binder); assert(values[i]);
	}
	const struct ir_term *shared = ir_application(graph, values[0], values[1]);
	const struct ir_term *roots[] = {ir_lambda(graph, fields[0].binder, shared), ir_lambda(graph, fields[1].binder, shared)};
	unsigned char selected[80];
	assert(ir_free_closure(1, roots, 80, fields, selected) == 1 && !selected[0] && selected[1]);
	assert(ir_free_closure(2, roots, 80, fields, selected) == 1 && selected[0] && selected[1]);
	for (size_t i = 2; i < 80; ++i) assert(!selected[i]);
	const struct ir_term *masked = ir_lambda(graph, fields[0].binder, values[0]);
	for (size_t i = 0; i < 80; ++i) fields[i].value = values[(i + 1) % 80];
	assert(ir_free_closure(1, &masked, 80, fields, selected) == 1);
	for (size_t i = 0; i < 80; ++i) assert(!selected[i]);
	assert(ir_free_closure(1, values, 80, fields, selected) == 1);
	for (size_t i = 0; i < 80; ++i) assert(selected[i]);
	size_t faults = free_fault(2, roots, 80, fields, SIZE_MAX);
	for (size_t i = 0; i < faults; ++i) free_fault(2, roots, 80, fields, i);
	for (size_t i = 0; i < 80; ++i) fields[i].value = NULL;
	shared = ir_reference(graph, ir_object_create(graph, IR_BINDER, NULL, NULL));
	for (size_t i = 0; i < 8192; ++i) shared = ir_application(graph, shared, shared);
	const struct ir_term *many[64]; for (size_t i = 0; i < 64; ++i) many[i] = shared;
	assert(free_fault(64, many, 80, fields, SIZE_MAX) < 100);
	struct ir_binding duplicate[] = {fields[0], fields[0]};
	memset(selected, 0x55, sizeof(selected));
	assert(ir_free_closure(1, values, 2, duplicate, selected) == 0 && selected[0] == 0x55 && selected[1] == 0x55);
	assert(ir_free_closure(0, NULL, 0, NULL, NULL) == 1);
	ir_graph_destroy(graph);
	printf("free-closure: scoped shared roots, transitive/cyclic dependencies, 80 candidates, deep DAG reuse and %zu allocation-fault retries passed\n", faults);
}

static void roundtrip(struct ir_graph *graph, const struct ir_term *input, const struct ir_term *pattern)
{
	const struct ir_term *abstracted = ir_abstract_term(graph, input, pattern), *restored;
	assert(abstracted && abstracted->kind == IR_LAMBDA);
	assert(ir_beta(graph, ir_application(graph, abstracted, pattern), &restored) == 1);
	assert(ir_alpha_equal(restored, input) == 1);
}

static size_t abstraction_fault(size_t after)
{
	struct ir_graph *graph = ir_graph_create(); assert(graph);
	const struct ir_object *x = ir_object_create(graph, IR_BINDER, NULL, NULL);
	const struct ir_object *y = ir_object_create(graph, IR_BINDER, NULL, NULL);
	const struct ir_term *vx = ir_reference(graph, x), *vy = ir_reference(graph, y);
	const struct ir_term *pattern = ir_application(graph, vx, vy);
	const struct ir_term *input = ir_application(graph, pattern, ir_lambda(graph, x, pattern));
	assert(input);
	struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	const struct ir_term *result = ir_abstract_term(graph, input, pattern);
	int failed = ir_memory_end(&memory);
	if (after == SIZE_MAX) assert(!failed && result);
	else assert(failed && !result);
	size_t count = memory.attempts; ir_graph_destroy(graph); return count;
}

static size_t alpha_fault(const struct ir_term *left, const struct ir_term *right, size_t after)
{
	struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	int result = ir_alpha_equal(left, right), failed = ir_memory_end(&memory);
	if (after == SIZE_MAX) assert(result == 1 && !failed);
	else {
		assert(result == -1 && failed);
		assert(ir_alpha_equal(left, right) == 1);
	}
	return memory.attempts;
}

static void alpha_identity(void)
{
	struct ir_graph *graph = ir_graph_create(); assert(graph);
	const struct ir_object *x = ir_object_create(graph, IR_BINDER, NULL, NULL);
	const struct ir_object *y = ir_object_create(graph, IR_BINDER, NULL, NULL);
	const struct ir_term *vx = ir_reference(graph, x), *vy = ir_reference(graph, y);
	const struct ir_term *shared = ir_application(graph, vx, vx); assert(shared && vy);
	const struct ir_term *left = ir_lambda(graph, x, shared);
	const struct ir_term *right = ir_lambda(graph, y, shared); assert(left && right);
	/* Shared child identity is insufficient under different binder mappings. */
	assert(ir_alpha_equal(left, right) == 0 && ir_alpha_equal(right, left) == 0);
	const struct ir_term *renamed = ir_lambda(graph, y, ir_application(graph, vy, vy));
	assert(renamed && ir_alpha_equal(left, renamed) == 1);
	const struct ir_term *left_roots[] = {left, renamed, vx};
	const struct ir_term *right_roots[] = {renamed, left, vy};
	assert(ir_alpha_equal_many(0, NULL, NULL) == 1);
	assert(ir_alpha_equal_many(2, left_roots, right_roots) == 1);
	/* A preceding bound comparison cannot identify the following free keys. */
	assert(ir_alpha_equal_many(3, left_roots, right_roots) == 0);
	assert(ir_alpha_equal_many(1, NULL, right_roots) == 0);
	const struct ir_object *z = ir_object_create(graph, IR_BINDER, NULL, NULL); assert(z);
	/* An equal inner binder can mask either endpoint of an outer mapping. */
	assert(ir_alpha_equal(ir_lambda(graph, x, ir_lambda(graph, x, vx)),
		ir_lambda(graph, y, ir_lambda(graph, x, vx))) == 1);
	assert(ir_alpha_equal(ir_lambda(graph, x, ir_lambda(graph, y, vy)),
		ir_lambda(graph, y, ir_lambda(graph, y, vy))) == 1);
	const struct ir_term *masked = ir_lambda(graph, x, ir_lambda(graph, x, vx));
	const struct ir_term *escaped = ir_lambda(graph, y, ir_lambda(graph, x, vy));
	assert(ir_alpha_equal(masked, escaped) == 0 && ir_alpha_equal(escaped, masked) == 0);
	assert(ir_alpha_equal(ir_lambda(graph, x, ir_lambda(graph, z, vx)),
		ir_lambda(graph, y, ir_lambda(graph, z, vy))) == 1);
	assert(ir_alpha_equal(ir_lambda(graph, x, ir_lambda(graph, z, vx)),
		ir_lambda(graph, y, ir_lambda(graph, z, vx))) == 0);
	for (size_t i = 0; i < 8192; ++i) {
		shared = ir_application(graph, shared, shared); assert(shared);
	}
	const struct ir_term *small_left = ir_lambda(graph, z, ir_application(graph, left, vx));
	const struct ir_term *small_right = ir_lambda(graph, z, ir_application(graph, renamed, vx));
	const struct ir_term *large_left = ir_lambda(graph, z, ir_application(graph, left, shared));
	const struct ir_term *large_right = ir_lambda(graph, z, ir_application(graph, renamed, shared));
	/* Irrelevant shared depth must not grow this comparison's allocation work. */
	size_t faults = alpha_fault(small_left, small_right, SIZE_MAX);
	assert(faults && alpha_fault(large_left, large_right, SIZE_MAX) == faults);
	for (size_t i = 0; i < faults; ++i) alpha_fault(large_left, large_right, i);
	struct ir_memory_scope memory; ir_memory_begin(&memory, 0);
	assert(ir_alpha_equal(shared, shared) == 1 && ir_alpha_equal(NULL, NULL) == 1);
	assert(!ir_memory_end(&memory) && memory.attempts == 0);
	ir_memory_begin(&memory, 0);
	assert(ir_alpha_equal(left, renamed) == -1);
	assert(ir_memory_end(&memory) && memory.attempts == 1);
	assert(ir_alpha_equal(left, renamed) == 1 && ir_alpha_equal(left, right) == 0);
	ir_graph_destroy(graph);
}

static size_t substitution_scopes(size_t after)
{
	struct ir_graph *graph = ir_graph_create(); assert(graph);
	const struct ir_object *x = ir_object_create(graph, IR_BINDER, NULL, NULL);
	const struct ir_object *y = ir_object_create(graph, IR_BINDER, NULL, NULL);
	const struct ir_object *z = ir_object_create(graph, IR_BINDER, NULL, NULL);
	const struct ir_object *w = ir_object_create(graph, IR_BINDER, NULL, NULL);
	const struct ir_term *vx = ir_reference(graph, x), *vy = ir_reference(graph, y), *vw = ir_reference(graph, w);
	const struct ir_term *identity = ir_lambda(graph, x, vx);
	const struct ir_term *masked = ir_application(graph, identity, vx);
	assert(ir_substitute(graph, masked, 1, &(struct ir_binding){x, vy}) == ir_application(graph, identity, vy));
	const struct ir_term *capture = ir_substitute(graph, ir_lambda(graph, y, vx), 2,
		(const struct ir_binding []){{x, vy}, {y, vw}});
	assert(capture && capture->as.lambda.binder != y && capture->as.lambda.body == vy);
	/* Only three new nodes per level, despite two different enclosing keys. */
	const struct ir_term *shared = vx;
	for (size_t i = 0; i < 64; ++i)
		shared = ir_application(graph, ir_lambda(graph, y, shared), ir_lambda(graph, z, shared));
	assert(shared);
	size_t before = ir_graph_term_count(graph);
	struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	const struct ir_term *result = ir_substitute(graph, shared, 1, &(struct ir_binding){x, vw});
	int failed = ir_memory_end(&memory); size_t attempts = memory.attempts;
	if (after != SIZE_MAX) {
		assert(failed && !result);
		result = ir_substitute(graph, shared, 1, &(struct ir_binding){x, vw});
	} else assert(!failed && result);
	assert(result && ir_graph_term_count(graph) - before <= 192);
	for (size_t i = 0; i < 64; ++i) {
		assert(result->kind == IR_APPLICATION);
		const struct ir_term *left = result->as.application.function, *right = result->as.application.argument;
		assert(left->kind == IR_LAMBDA && left->as.lambda.binder == y);
		assert(right->kind == IR_LAMBDA && right->as.lambda.binder == z);
		assert(left->as.lambda.body == right->as.lambda.body); result = left->as.lambda.body;
	}
	assert(result == vw); ir_graph_destroy(graph); return attempts;
}

struct kept_root { const struct ir_term *term; int reject; };

static int visit_root(void *state, int (*visit)(void *, const struct ir_term *), void *work)
{
	struct kept_root *root = state;
	return visit(work, root->term) && !root->reject;
}

static size_t collection_fault(size_t after)
{
	struct ir_graph *graph = ir_graph_create(); assert(graph);
	const struct ir_object *x = ir_object_create(graph, IR_BINDER, NULL, NULL);
	const struct ir_term *v = ir_reference(graph, x), *id = ir_lambda(graph, x, v);
	assert(id);
	for (size_t i = 0; i < 3000; ++i) assert(ir_reference(graph, ir_object_create(graph, IR_BINDER, NULL, NULL)));
	struct ir_term foreign = {.kind = IR_APPLICATION, .as.application = {id, v}};
	struct kept_root kept = {&foreign, 0}; struct ir_root_scope scope = {0};
	assert(ir_graph_roots_begin(graph, &scope, &kept, visit_root));
	size_t before = ir_graph_term_count(graph);
	struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	int result = ir_graph_collect(graph, 0, NULL);
	int failed = ir_memory_end(&memory); size_t attempts = memory.attempts;
	if (after == SIZE_MAX) assert(!failed && result && ir_graph_term_count(graph) == 2);
	else {
		assert(failed && !result && ir_graph_term_count(graph) == before && !ir_graph_epoch(graph));
		assert(ir_graph_owns(graph, id) && id == ir_lambda(graph, x, v));
		assert(ir_graph_collect(graph, 0, NULL) && ir_graph_term_count(graph) == 2);
	}
	assert(ir_graph_epoch(graph) == 1 && id == ir_lambda(graph, x, v));
	ir_graph_destroy(graph); assert(!scope.graph);
	return attempts;
}

static void collection(void)
{
	struct ir_graph *graph = ir_graph_create(); assert(graph);
	const struct ir_object *a = ir_object_create(graph, IR_SEMANTIC, NULL, NULL);
	const struct ir_object *b = ir_object_create(graph, IR_SEMANTIC, NULL, NULL);
	const struct ir_term *va = ir_reference(graph, a), *vb = ir_reference(graph, b);
	const struct ir_term *pair = ir_application(graph, va, vb); assert(pair);
	struct kept_root kept = {pair, 0}, other = {vb, 0};
	struct ir_root_scope first = {0}, second = {0};
	assert(ir_graph_roots_begin(graph, &first, &kept, visit_root));
	assert(!ir_graph_roots_begin(graph, &first, &kept, visit_root));
	assert(ir_graph_roots_begin(graph, &second, &other, visit_root));
	for (size_t i = 0; i < 3000; ++i) assert(ir_reference(graph, ir_object_create(graph, IR_BINDER, NULL, NULL)));
	size_t before = ir_graph_term_count(graph);
	assert(ir_graph_collect_boundary(graph, pair) && ir_graph_term_count(graph) == before && !ir_graph_epoch(graph));
	kept.reject = 1;
	assert(!ir_graph_collect(graph, 0, NULL) && ir_graph_term_count(graph) == before);
	kept.reject = 0;
	ir_graph_collect_after(graph, 1);
	assert(ir_graph_collect_boundary(graph, pair) && ir_graph_term_count(graph) == 3);
	assert(ir_reference(graph, a) == va && ir_reference(graph, b) == vb && va != vb);
	assert(ir_application(graph, va, vb) == pair);
	ir_graph_roots_end(&first); ir_graph_roots_end(&first);
	assert(ir_graph_collect(graph, 1, &va) && ir_graph_term_count(graph) == 2);
	ir_graph_roots_end(&second);
	assert(ir_graph_collect(graph, 0, NULL) && !ir_graph_term_count(graph));
	/* Nominal objects outlive reclaimed reference cells. */
	va = ir_reference(graph, a); vb = ir_reference(graph, b);
	assert(va && vb && va != vb && ir_alpha_equal(va, vb) == 0);
	ir_graph_destroy(graph);
	size_t faults = collection_fault(SIZE_MAX); assert(faults);
	for (size_t i = 0; i < faults; ++i) collection_fault(i);
}

int main(void)
{
	free_dependencies();
	collection();
	alpha_identity();
	size_t substitution_faults = substitution_scopes(SIZE_MAX); assert(substitution_faults);
	for (size_t i = 0; i < substitution_faults; ++i) substitution_scopes(i);
	struct ir_graph *graph = ir_graph_create();
	assert(graph);
	const struct ir_object *x = ir_object_create(graph, IR_BINDER, NULL, NULL);
	const struct ir_object *y = ir_object_create(graph, IR_BINDER, NULL, NULL);
	const struct ir_object *z = ir_object_create(graph, IR_BINDER, NULL, NULL);
	const struct ir_term *vx = ir_reference(graph, x), *vy = ir_reference(graph, y), *vz = ir_reference(graph, z);
	assert(vx && vy && vz && vx == ir_reference(graph, x) && vx != vy);
	assert(ir_reference_is(vx, x) && !ir_reference_is(vx, y) && !ir_reference_is(NULL, x));
	struct ir_term borrowed = *vx;
	assert(ir_graph_owns(graph, vx) && !ir_graph_owns(graph, &borrowed));
	assert(!ir_graph_owns(graph, NULL) && !ir_graph_owns(NULL, vx));
	const struct ir_term *identity = ir_lambda(graph, x, vx);
	assert(ir_graph_owns(graph, identity));
	assert(ir_graph_owns(graph, ir_application(graph, identity, vx)));
	struct ir_graph *foreign = ir_graph_create(); assert(foreign);
	const struct ir_term *foreign_reference = ir_reference(foreign, x);
	assert(foreign_reference && !ir_graph_owns(graph, foreign_reference));
	ir_graph_destroy(foreign);
	assert(identity == ir_lambda(graph, x, vx));
	assert(identity != ir_lambda(graph, y, vy));
	assert(ir_alpha_equal(identity, ir_lambda(graph, y, vy)) == 1);
	assert(ir_alpha_equal(identity, ir_lambda(graph, y, vx)) == 0);
	assert(ir_alpha_equal(ir_lambda(graph, x, vy), ir_lambda(graph, y, vy)) == 0);
	assert(ir_free_occurs(identity, x) == 0 && ir_free_occurs(ir_lambda(graph, y, vx), x) == 1);
	assert(ir_free_occurs(ir_application(graph, identity, vx), x) == 1);
	assert(ir_free_occurs(ir_application(graph, identity, vy), x) == 0);

	const int owner = 1, payload = 2;
	const struct ir_object *first = ir_object_create(graph, IR_SEMANTIC, &owner, &payload);
	const struct ir_object *second = ir_object_create(graph, IR_SEMANTIC, &owner, &payload);
	const struct ir_term *a = ir_reference(graph, first), *b = ir_reference(graph, second);
	assert(ir_reference_is(a, first) && !ir_reference_is(a, second));
	assert(first != second && ir_alpha_equal(a, b) == 0);
	assert(!ir_lambda(graph, first, vx));
	const struct ir_term *answer = vz;
	assert(ir_beta(graph, ir_application(graph, a, vx), &answer) == 0 && answer == vz);
	assert(ir_beta(graph, NULL, &answer) == -1 && answer == vz);
	assert(ir_beta(graph, ir_application(graph, identity, a), &answer) == 1 && answer == a);

	/* The argument's free y must remain free beneath a fresh target binder. */
	const struct ir_term *constant = ir_lambda(graph, x, ir_lambda(graph, y, vx));
	assert(ir_beta(graph, ir_application(graph, constant, vy), &answer) == 1);
	assert(answer->kind == IR_LAMBDA && answer->as.lambda.binder != y);
	assert(answer->as.lambda.body == vy && ir_free_occurs(answer, y) == 1);
	assert(ir_alpha_equal(answer, ir_lambda(graph, z, vy)) == 1);
	assert(ir_alpha_equal(answer, ir_lambda(graph, y, vy)) == 0);
	struct ir_binding replacements[] = {{x, vy}, {y, vz}};
	assert(ir_substitute(graph, ir_application(graph, vx, vy), 2, replacements) == ir_application(graph, vy, vz));
	struct ir_binding shadowed[] = {{x, vy}, {x, vz}};
	assert(ir_substitute(graph, vx, 2, shadowed) == vz);
	assert(ir_substitute(graph, identity, 2, replacements) == identity);
	assert(ir_substitute(graph, ir_lambda(graph, y, vy), 1, replacements) == ir_lambda(graph, y, vy));
	assert(ir_substitute(graph, vx, 0, NULL) == vx);
	/* Abstraction retains nominal keys and distinguishes a free occurrence
	 * from the same shared graph cell under a shadowing binder. */
	const struct ir_term *pattern = ir_application(graph, vx, a);
	const struct ir_term *shadow = ir_lambda(graph, x, pattern);
	const struct ir_term *input = ir_application(graph, pattern, shadow);
	const struct ir_term *abstracted = ir_abstract_term(graph, input, pattern); assert(abstracted);
	assert(ir_reference_is(abstracted->as.lambda.body->as.application.function, abstracted->as.lambda.binder));
	assert(abstracted->as.lambda.body->as.application.argument == shadow);
	roundtrip(graph, input, pattern);
	roundtrip(graph, ir_lambda(graph, y, pattern), pattern);
	abstracted = ir_abstract_term(graph, ir_application(graph, a, b), a); assert(abstracted);
	assert(abstracted->as.lambda.body->as.application.argument == b);
	roundtrip(graph, ir_application(graph, a, b), a);
	const struct ir_term *other_identity = ir_lambda(graph, y, vy);
	abstracted = ir_abstract_term(graph, ir_application(graph, identity, other_identity), identity); assert(abstracted);
	assert(abstracted->as.lambda.body->as.application.function == abstracted->as.lambda.body->as.application.argument);
	roundtrip(graph, ir_application(graph, identity, other_identity), identity);
	roundtrip(graph, identity, pattern);
	assert(!ir_abstract_term(NULL, identity, identity) && !ir_abstract_term(graph, NULL, identity) && !ir_abstract_term(graph, identity, NULL));
	struct ir_binding invalid = {first, vx};
	assert(!ir_substitute(graph, vx, 1, &invalid));
	const struct ir_object *owned_binder = ir_object_create(graph, IR_BINDER, &owner, &payload);
	const struct ir_term *owned_variable = ir_reference(graph, owned_binder);
	struct ir_binding capture = {x, owned_variable};
	answer = ir_substitute(graph, ir_lambda(graph, owned_binder, vx), 1, &capture);
	assert(answer && answer->as.lambda.binder != owned_binder);
	assert(answer->as.lambda.binder->owner == &owner && answer->as.lambda.binder->payload == &payload);
	assert(answer->as.lambda.body == owned_variable);

	/* Shared-DAG substitution must preserve sharing rather than expand the tree. */
	const struct ir_term *shared = vx;
	for (size_t i = 0; i < 512; ++i) shared = ir_application(graph, shared, shared);
	size_t before = ir_graph_term_count(graph);
	answer = ir_substitute(graph, shared, 1, replacements);
	assert(answer && ir_graph_term_count(graph) - before <= 512);
	assert(ir_free_occurs(answer, x) == 0 && ir_free_occurs(answer, y) == 1);
	for (size_t i = 0; i < 512; ++i) {
		assert(answer->as.application.function == answer->as.application.argument);
		answer = answer->as.application.function;
	}
	assert(answer == vy);
	before = ir_graph_term_count(graph);
	abstracted = ir_abstract_term(graph, shared, vx); assert(abstracted);
	assert(ir_graph_term_count(graph) - before <= 514);
	answer = abstracted->as.lambda.body;
	for (size_t i = 0; i < 512; ++i) {
		assert(answer->as.application.function == answer->as.application.argument);
		answer = answer->as.application.function;
	}
	assert(ir_reference_is(answer, abstracted->as.lambda.binder));

	/* Traversal uses explicit work stacks; C recursion depth is independent. */
	const struct ir_term *deep = vx, *expected = vy;
	for (size_t i = 0; i < 6000; ++i) {
		const struct ir_object *binder = ir_object_create(graph, IR_BINDER, NULL, NULL);
		deep = ir_lambda(graph, binder, deep);
		expected = ir_lambda(graph, binder, expected);
	}
	answer = ir_substitute(graph, deep, 1, replacements);
	assert(answer && ir_alpha_equal(answer, expected) == 1);
	assert(ir_free_occurs(answer, x) == 0 && ir_free_occurs(answer, y) == 1);
	roundtrip(graph, deep, vx);
	ir_graph_destroy(graph);
	size_t faults = abstraction_fault(SIZE_MAX); assert(faults);
	for (size_t i = 0; i < faults; ++i) abstraction_fault(i);
	printf("core: exact sharing, nominal references, scoped alpha, capture-free substitution, structural abstraction/beta, %zu abstraction and %zu substitution allocation faults passed\n", faults, substitution_faults);
	return 0;
}
