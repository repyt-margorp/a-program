#include "graph.h"
#include "dag.h"
#include "dimension.h"
#include "eval.h"
#include "eval_internal.h"
#include "typing.h"
#include "conversion.h"
#include "classifier.h"
#include "evidence.h"
#include "typed_query.h"
#include "function_graph.h"
#include "function_witness.h"
#include "derivation.h"
#include "computation.h"
#include "action.h"
#include "symmetry.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void arena_test(void)
{
	struct pg_graph graph = {0};
	size_t alignment = _Alignof(max_align_t);
	unsigned char *first = pg_alloc(&graph, 1), *second = pg_alloc(&graph, 1);
	assert(first && second && (uintptr_t)second - (uintptr_t)first == alignment);
	unsigned char *items[1024];
	const size_t sizes[] = {0, 1, _Alignof(max_align_t) - 1,
		_Alignof(max_align_t), _Alignof(max_align_t) + 1, 4095, 4096, 65537};
	for (size_t i = 0; i < 1024; ++i) {
		size_t size = sizes[i % (sizeof(sizes) / sizeof(*sizes))];
		items[i] = pg_alloc(&graph, size);
		assert(items[i] && (uintptr_t)items[i] % alignment == 0);
		for (size_t j = 0; j < size; ++j) assert(!items[i][j]);
		memset(items[i], (unsigned char)(i % 255 + 1), size ? size : 1);
	}
	struct pg_block *blocks = graph.blocks;
	assert(!pg_alloc(&graph, SIZE_MAX) && !pg_alloc(&graph, SIZE_MAX - alignment));
	assert(graph.blocks == blocks);
	for (size_t i = 0; i < 1024; ++i) {
		size_t size = sizes[i % (sizeof(sizes) / sizeof(*sizes))];
		for (size_t j = 0; j < (size ? size : 1); ++j)
			assert(items[i][j] == (unsigned char)(i % 255 + 1));
	}
	assert(pg_alloc(&graph, sizeof(max_align_t)));
	pg_graph_destroy(&graph);
	assert(!graph.blocks);
	puts("arena: aligned, zeroed, nonoverlapping byte storage across block growth");
}

struct dag_fixture {
	size_t count;
	const struct dag_fixture *children[2];
};

static int dag_child(void *context, const void *key, size_t index, const void **child)
{
	++*(size_t *)context;
	const struct dag_fixture *node = key;
	if (index == node->count) return 0;
	*child = node->children[index];
	return 1;
}

static void dag_test(void)
{
	struct dag_fixture leaf = {0}, middle = {2, {&leaf, &leaf}}, root = {2, {&middle, &middle}};
	struct pg_dag dag;
	size_t visits = 0;
	assert(pg_dag_init(&dag, dag_child, &visits) == 0);
	assert(pg_dag_add(&dag, &root) == 0 && dag.count == 3 && visits == 7);
	assert(pg_dag_find(&dag, &leaf)->id == 1 && pg_dag_find(&dag, &root)->id == 3);
	assert(pg_dag_add(&dag, &root) == 0 && visits == 7);
	assert(pg_dag_add(&dag, &leaf) == 0 && visits == 7);
	struct dag_fixture cycle = {1, {NULL}};
	cycle.children[0] = &cycle;
	assert(pg_dag_add(&dag, &cycle) == -1 && dag.failed);
	assert(pg_dag_add(&dag, &root) == -1);
	pg_dag_destroy(&dag);
	assert(pg_dag_init(&dag, dag_child, &visits) == 0);
	struct dag_fixture missing = {1, {NULL}};
	assert(pg_dag_add(&dag, &missing) == -1);
	pg_dag_destroy(&dag);
	visits = 0;
	assert(!pg_dag_init(&dag, dag_child, &visits));
	assert(!pg_dag_advance(&dag, &root, 0));
	assert(!dag.index.count && !dag.pending && !dag.storage.blocks && !visits);
	for (size_t i = 0; i < 7; ++i) {
		assert(pg_dag_advance(&dag, &root, 1) == (i == 6));
		assert(visits == i + 1);
		assert(pg_dag_advance(&dag, &root, 0) == (i == 6));
		assert(visits == i + 1);
	}
	assert(dag.count == 3 && !dag.pending && !dag.root);
	assert(pg_dag_find(&dag, &leaf)->id == 1 && pg_dag_find(&dag, &root)->id == 3);
	assert(pg_dag_advance(&dag, &root, 1) == 1 && visits == 7);
	pg_dag_destroy(&dag);
	visits = 0;
	assert(!pg_dag_init(&dag, dag_child, &visits));
	assert(!pg_dag_advance(&dag, &root, 3) && visits == 3);
	assert(pg_dag_advance(&dag, &root, 4) == 1 && visits == 7 && dag.count == 3);
	assert(pg_dag_advance(&dag, &cycle, 1) == -1 && dag.failed);
	pg_dag_destroy(&dag);
	assert(!pg_dag_init(&dag, dag_child, &visits));
	assert(!pg_dag_advance(&dag, &root, 1));
	assert(pg_dag_advance(&dag, &leaf, 1) == -1 && dag.failed);
	pg_dag_destroy(&dag);
}

static int dag_sparse_child(void *context, const void *key, size_t index, const void **child)
{
	int status = dag_child(context, key, index, child);
	return status == 1 && !*child ? 2 : status;
}

static void dag_shared_chain(void)
{
	const size_t length = 4096;
	struct pg_graph fixtures = {0};
	struct dag_fixture *chain = pg_alloc(&fixtures, length * sizeof(*chain));
	assert(chain);
	for (size_t i = 1; i < length; ++i)
		chain[i] = (struct dag_fixture){2, {&chain[i - 1], i % 2 ? &chain[i - 1] : NULL}};
	const uint64_t budgets[] = {UINT64_MAX, 1, 17};
	const struct dag_fixture *root = &chain[length - 1];
	for (size_t trial = 0; trial < sizeof(budgets) / sizeof(*budgets); ++trial) {
		struct pg_dag dag;
		size_t visits = 0;
		assert(!pg_dag_init(&dag, dag_sparse_child, &visits));
		int status;
		do {
			status = pg_dag_advance(&dag, root, budgets[trial]);
			assert(status >= 0 && visits <= 3 * length - 2);
			size_t before = visits;
			assert(pg_dag_advance(&dag, root, 0) == status && visits == before);
			if (!status) assert(dag.pending && !dag.pending->id && dag.root == root);
			if (dag.last) assert(!dag.last->next);
		} while (!status);
		assert(visits == 3 * length - 2 && dag.count == length && dag.index.count == length);
		assert(!dag.pending && !dag.root);
		const struct pg_dag_node *node = dag.first;
		for (size_t i = 0; i < length; ++i) {
			assert(node && node->id == i + 1 && node->key == &chain[i]);
			assert(pg_dag_find(&dag, &chain[i]) == node);
			node = node->next;
		}
		assert(!node && dag.last->key == root);
		assert(!pg_dag_add(&dag, root) && visits == 3 * length - 2);
		pg_dag_destroy(&dag);
	}
	pg_graph_destroy(&fixtures);
}

struct dag_alias_fixture {
	const struct dag_fixture *alias, *target;
	size_t visits;
};

static const void *dag_project_alias(void *context, const void *key)
{
	const struct dag_alias_fixture *fixture = context;
	return key == fixture->alias ? fixture->target : key;
}

static int dag_alias_child(void *context, const void *key, size_t index, const void **child)
{
	return dag_child(&((struct dag_alias_fixture *)context)->visits, key, index, child);
}

static void dag_projected_cycle(void)
{
	const struct dag_fixture alias = {0};
	const struct dag_fixture child = {1, {&alias}};
	const struct dag_fixture root = {1, {&child}};
	for (int resume_alias = 0; resume_alias <= 1; ++resume_alias) {
		struct pg_dag dag;
		struct dag_alias_fixture fixture = {&alias, &root, 0};
		assert(!pg_dag_init(&dag, dag_alias_child, &fixture));
		dag.key = dag_project_alias;
		assert(!pg_dag_advance(&dag, &root, 1) && fixture.visits == 1);
		const struct pg_dag_node *indexed = pg_dag_find(&dag, &alias);
		assert(indexed && indexed == pg_dag_find(&dag, &root) && !indexed->id);
		assert(!pg_dag_advance(&dag, &alias, 0) && fixture.visits == 1);
		assert(pg_dag_advance(&dag, resume_alias ? &alias : &root, 1) == -1);
		assert(fixture.visits == (resume_alias ? 1u : 2u) && dag.failed && !dag.count);
		assert(pg_dag_advance(&dag, &root, 0) == -1 && pg_dag_add(&dag, &root) == -1);
		pg_dag_destroy(&dag);
	}
}

struct borrowed_inputs {
	const struct pg_typing *typing;
	const struct pg_evidence *proof;
};

static const struct pg_evidence *borrowed_premise(const void *owner, size_t i)
{
	const struct borrowed_inputs *inputs = owner;
	const struct pg_evidence *child = NULL;
	return pg_derivation_input_dependency(inputs->typing, inputs->proof, i, &child) == 1 ? child : NULL;
}

static void reconstruct_derivation(struct pg_typing *typing,
	const struct pg_evidence *source)
{
	assert(source);
	struct pg_derivation_input input;
	assert(pg_derivation_input_header(source, &input) == 0);
	assert(pg_derivation_parameters(source, &input.parameters) == 0);
	size_t count = input.count;
	const struct pg_evidence *first = pg_evidence_premise(source, 0);
	if (pg_evidence_judgement(source) == PG_JUDGEMENT_CONTEXT) assert(!pg_evidence_premise_count(source));
	const struct pg_evidence **premises = pg_alloc(typing->graph, (count + 1) * sizeof(*premises));
	assert(premises);
	for (size_t i = 0; i < count; ++i) assert(pg_derivation_input_dependency(typing, source, i, premises + i) == 1);
	assert(pg_derivation_input_dependency(typing, source, count, premises + count) == 0);
	assert(pg_prove_derivation(typing, input.rule, &input.parameters, count, premises) == source);
	const struct borrowed_inputs borrowed = {typing, source};
	const struct pg_evidence_inputs view = {.owner = &borrowed, .at = borrowed_premise};
	for (size_t i = 0; i < count; ++i) assert(pg_evidence_input(view, i) == premises[i]);
	assert(!pg_evidence_input((struct pg_evidence_inputs){0}, 0));
	assert(!pg_evidence_input((struct pg_evidence_inputs){.owner = &borrowed,
		.at = borrowed_premise, .first = SIZE_MAX}, 1));
	assert(pg_prove_derivation_inputs(typing, input.rule, &input.parameters, count,
		&borrowed, borrowed_premise) == source);
	assert(!pg_prove_derivation_inputs(typing, input.rule, &input.parameters, count + 1,
		&borrowed, borrowed_premise));
	if (count) assert(!pg_prove_derivation_inputs(typing, input.rule, &input.parameters, count, &borrowed, NULL));
	assert(pg_evidence_premise(source, 0) == first);
	premises[count] = source;
	assert(!pg_prove_derivation(typing, input.rule, &input.parameters, count + 1, premises));
	if (count) {
		premises[0] = NULL;
		assert(!pg_prove_derivation(typing, input.rule, &input.parameters, count, premises));
	}
}

static void index_distribution_test(void)
{
	struct pg_index index;
	struct pg_index_entry entries[1024];
	assert(pg_index_init(&index) == 0);
	for (size_t i = 0; i < 1024; ++i) {
		assert(pg_index_insert(&index, &entries[i], ((uint64_t)i << 32) | 32) == 0);
		assert(index.capacity && !(index.capacity & (index.capacity - 1)));
	}
	size_t occupied = 0, longest = 0;
	for (size_t i = 0; i < index.capacity; ++i) {
		size_t length = 0;
		for (struct pg_index_entry *p = index.buckets[i]; p; p = p->next) ++length;
		if (length) ++occupied;
		if (length > longest) longest = length;
	}
	printf("aligned index: %zu occupied buckets, longest chain %zu\n", occupied, longest);
	assert(occupied > 512 && longest < 16);
	assert(index.count == index.capacity);
	assert(pg_index_prepare_insert(&index) == 0);
	assert(index.count == 1024 && index.capacity == 2048);
	struct pg_index_entry **buckets = index.buckets;
	assert(pg_index_prepare_insert(&index) == 0 && index.buckets == buckets);
	/* An impossible reservation must not mutate the existing entries. */
	struct pg_index oversized = index;
	oversized.count = oversized.capacity = SIZE_MAX / 2 + 1;
	assert(pg_index_prepare_insert(&oversized) == -1);
	assert(oversized.buckets == buckets && oversized.count == oversized.capacity);
	struct pg_index_entry collisions[2];
	for (size_t i = 0; i < 2; ++i)
		assert(pg_index_insert(&index, &collisions[i], 32) == 0);
	assert(index.capacity == 2048);
	size_t same_hash = 0;
	for (struct pg_index_entry *p = pg_index_candidates(&index, 32); p; p = p->next)
		if (p->hash == 32) ++same_hash;
	assert(same_hash == 3);
	for (size_t i = 0; i < 1024; ++i) {
		assert(entries[i].hash == (((uint64_t)i << 32) | 32));
		struct pg_index_entry *p = pg_index_candidates(&index, entries[i].hash);
		while (p && p != &entries[i]) p = p->next;
		assert(p == &entries[i]);
	}
	pg_index_destroy(&index);
}

static void graph_test(struct pg_graph *graph)
{
	const struct pg_object *x = pg_binder(graph);
	const struct pg_object *y = pg_binder(graph);
	const struct pg_object *z = pg_binder(graph);
	const struct pg_term *vx = pg_reference(graph, x);
	const struct pg_term *vy = pg_reference(graph, y);
	const struct pg_term *vz = pg_reference(graph, z);
	const struct pg_term *identity = pg_lambda(graph, x, vx);
	assert(identity == pg_lambda(graph, x, vx));
	assert(identity != pg_lambda(graph, y, vy));
	assert(pg_alpha_equal(identity, pg_lambda(graph, y, vy)) == 1);
	assert(vx != vy);
	assert(pg_lambda(graph, x, vy) != identity);
	const struct pg_term *first = pg_lambda(graph, x, pg_lambda(graph, y, vx));
	const struct pg_term *second = pg_lambda(graph, x, pg_lambda(graph, y, vy));
	assert(first != second);
	assert(!pg_alpha_equal(first, second));
	assert(pg_alpha_equal(first, pg_lambda(graph, y, pg_lambda(graph, z, vy))) == 1);
	assert(pg_lambda(graph, x, vz) != pg_lambda(graph, y, vz));
	assert(pg_alpha_equal(pg_lambda(graph, x, vz), pg_lambda(graph, y, vz)) == 1);
	assert(pg_lambda(graph, x, vz) != pg_lambda(graph, x, vy));
	const struct pg_term *app = pg_application(graph, identity, vx);
	assert(app == pg_application(graph, identity, vx));
	assert(app != pg_application(graph, vx, identity));
	struct pg_object *opaque = pg_alloc(graph, sizeof(*opaque));
	assert(opaque);
	opaque->kind = PG_SEMANTIC_OBJECT;
	assert(!pg_lambda(graph, opaque, vx));
	assert(pg_reference(graph, opaque) != vx);
	for (size_t i = 0; i < 4096; ++i) {
		const struct pg_object *fresh = pg_binder(graph);
		assert(fresh);
		assert(pg_reference(graph, fresh));
	}
	assert(graph->terms.capacity > 1024);
	assert(vx->as.reference == x);
	assert(identity == pg_lambda(graph, x, vx));
	assert(app == pg_application(graph, identity, vx));
	/* These DAGs contain 40 application nodes each, not 2^40 independent
	 * subterms. Hashing and alpha comparison must preserve that sharing. */
	const struct pg_term *left_dag = vx;
	const struct pg_term *right_dag = vy;
	for (size_t i = 0; i < 40; ++i) {
		left_dag = pg_application(graph, left_dag, left_dag);
		right_dag = pg_application(graph, right_dag, right_dag);
	}
	const struct pg_term *left_lambda = pg_lambda(graph, x, left_dag);
	const struct pg_term *right_lambda = pg_lambda(graph, y, right_dag);
	assert(left_lambda != right_lambda);
	assert(pg_alpha_equal(left_lambda, right_lambda) == 1);
	assert(pg_alpha_equal(left_dag, right_dag) == 0);
	/* Identical scopes do not require traversing a shared body again. */
	const struct pg_term *shared_left = pg_lambda(graph, x,
		pg_application(graph, left_dag, pg_lambda(graph, y, vy)));
	const struct pg_term *shared_right = pg_lambda(graph, x,
		pg_application(graph, left_dag, pg_lambda(graph, z, vz)));
	struct pg_comparison shared;
	assert(pg_comparison_init(&shared, shared_left, shared_right, NULL, NULL) == 0);
	assert(pg_comparison_advance(&shared, 100) == PG_COMPARISON_EQUAL);
	assert(pg_comparison_task_count(&shared) == 4);
	assert(pg_comparison_steps(&shared) == 4);
	pg_comparison_destroy(&shared);
	/* An identical inner binder masks a nonidentity outer correspondence. */
	assert(pg_alpha_equal(pg_lambda(graph, x, pg_lambda(graph, x, vx)),
		pg_lambda(graph, y, pg_lambda(graph, x, vx))) == 1);
	assert(pg_alpha_equal(pg_lambda(graph, x, pg_lambda(graph, z, vx)),
		pg_lambda(graph, y, pg_lambda(graph, z, vx))) == 0);
	/* A nonidentity outer map must not expand a shared Lambda DAG into a tree.
	 * Identical internal binders are unrelated to that map. */
	const struct pg_term *scope_dag = vz;
	for (size_t i = 0; i < 32; ++i)
		scope_dag = pg_application(graph,
			pg_lambda(graph, pg_binder(graph), scope_dag),
			pg_lambda(graph, pg_binder(graph), scope_dag));
	const struct pg_term *scoped_left = pg_lambda(graph, x, pg_application(graph, vx, scope_dag));
	const struct pg_term *scoped_right = pg_lambda(graph, y, pg_application(graph, vy, scope_dag));
	assert(!pg_comparison_init(&shared, scoped_left, scoped_right, NULL, NULL));
	while (pg_comparison_advance(&shared, 1) == PG_COMPARISON_PENDING)
		assert(pg_comparison_steps(&shared) < 200);
	assert(pg_comparison_status(&shared) == PG_COMPARISON_EQUAL);
	assert(pg_comparison_task_count(&shared) == 100);
	pg_comparison_destroy(&shared);
	assert(pg_alpha_equal(pg_lambda(graph, z, scoped_left), scoped_right) == 0);
	/* Shadowing one side must not forget the other side of the outer map. */
	assert(pg_alpha_equal(pg_lambda(graph, x, pg_lambda(graph, x, vy)),
		pg_lambda(graph, y, pg_lambda(graph, x, vy))) == 0);
	assert(pg_alpha_equal(pg_lambda(graph, x, pg_lambda(graph, y, vy)),
		pg_lambda(graph, y, pg_lambda(graph, y, vy))) == 1);
	assert(pg_term_independent(vx, x) == 0);
	assert(pg_term_independent(vy, x) == 1);
	assert(pg_term_independent(identity, x) == 1);
	assert(pg_term_independent(pg_lambda(graph, y, vx), x) == 0);
	assert(pg_term_independent(pg_lambda(graph, x, identity), x) == 1);
	assert(pg_term_independent(pg_application(graph, identity, vx), x) == 0);
	assert(pg_term_independent(NULL, x) == -1);
	assert(pg_term_independent(vx, NULL) == -1);
	assert(pg_term_independent(vx, opaque) == -1);
	/* A shared body under unrelated binders is still one independence query,
	 * not one query per path through the expanded tree. */
	const struct pg_term *independent_dag = vy;
	for (size_t i = 0; i < 32; ++i)
		independent_dag = pg_application(graph,
			pg_lambda(graph, pg_binder(graph), independent_dag),
			pg_lambda(graph, pg_binder(graph), independent_dag));
	struct pg_comparison independent;
	assert(!pg_independence_init(&independent, independent_dag, x));
	assert(pg_comparison_advance(&independent, 0) == PG_COMPARISON_PENDING);
	assert(pg_comparison_advance(&independent, 1000) == PG_COMPARISON_EQUAL);
	assert(pg_comparison_task_count(&independent) == 97);
	/* Structural nodes need no synthetic normalization; one extra step walks
	 * past the unrelated binder at the final free reference. */
	assert(pg_comparison_steps(&independent) == 98);
	pg_comparison_destroy(&independent);
	assert(pg_term_independent(independent_dag, y) == 0);
	assert(pg_term_independent(pg_lambda(graph, y, independent_dag), y) == 1);
	assert(pg_term_independent(pg_application(graph,
		pg_lambda(graph, y, independent_dag), independent_dag), y) == 0);
	struct pg_comparison split, whole;
	size_t terms = graph->terms.count;
	assert(pg_independence_init(&split, left_lambda, x) == 0);
	assert(pg_independence_init(&whole, left_lambda, x) == 0);
	assert(pg_comparison_advance(&split, 0) == PG_COMPARISON_PENDING);
	while (pg_comparison_advance(&split, 1) == PG_COMPARISON_PENDING)
		assert(pg_comparison_steps(&split) < 1000);
	assert(pg_comparison_status(&split) == PG_COMPARISON_EQUAL);
	assert(pg_comparison_advance(&whole, UINT64_MAX) == PG_COMPARISON_EQUAL);
	assert(pg_comparison_steps(&split) == pg_comparison_steps(&whole));
	assert(pg_comparison_task_count(&split) == 1);
	assert(graph->terms.count == terms);
	pg_comparison_destroy(&split);
	pg_comparison_destroy(&whole);
}

static const struct pg_dimension_map *maps[128];
static size_t map_count;

static size_t free_wait_count(const struct pg_typing *typing)
{
	size_t count = 0;
	for (const struct pg_typing_wait *frame = typing->free_waits; frame; frame = frame->parent) {
		assert(!frame->work && ++count < 100000);
	}
	return count;
}

static void context_test(struct pg_graph *graph)
{
	struct pg_typing typing;
	assert(pg_typing_init(&typing, graph) == 0);
	struct pg_object *type_a = pg_alloc(graph, sizeof(*type_a));
	struct pg_object *type_b = pg_alloc(graph, sizeof(*type_b));
	assert(type_a && type_b);
	type_a->kind = PG_SEMANTIC_OBJECT;
	type_b->kind = PG_SEMANTIC_OBJECT;
	const struct pg_term *a = pg_reference(graph, type_a);
	const struct pg_term *b = pg_reference(graph, type_b);
	const struct pg_object *x = pg_binder(graph);
	const struct pg_object *y = pg_binder(graph);
	const struct pg_context *in_a = pg_context_bind(&typing, NULL, x, a, PG_JUDGEMENT_VALUE);
	const struct pg_context *in_b = pg_context_bind(&typing, NULL, x, b, PG_JUDGEMENT_VALUE);
	assert(in_a && in_b);
	assert(in_a != in_b);
	const struct pg_context *family_binding = pg_context_bind(&typing, NULL, x, a, PG_JUDGEMENT_TYPE_FAMILY);
	assert(family_binding && family_binding != in_a);
	assert(family_binding == pg_context_bind(&typing, NULL, x, a, PG_JUDGEMENT_TYPE_FAMILY));
	assert(family_binding->binder == in_a->binder && family_binding->declared_type == in_a->declared_type);
	assert(!pg_context_bind(&typing, NULL, x, a, PG_JUDGEMENT_COMPUTATION));
	assert(in_a == pg_context_bind(&typing, NULL, x, a, PG_JUDGEMENT_VALUE));
	const struct pg_term *identity = pg_lambda(graph, x, pg_reference(graph, x));
	assert(identity == pg_lambda(graph, in_a->binder, pg_reference(graph, in_a->binder)));
	assert(identity == pg_lambda(graph, in_b->binder, pg_reference(graph, in_b->binder)));
	assert(pg_context_lookup(in_a, x)->declared_type == a);
	assert(pg_context_lookup(in_b, x)->declared_type == b);
	assert(!pg_context_lookup(in_a, y));
	const struct pg_context *extended = pg_context_bind(&typing, in_a, y, b, PG_JUDGEMENT_VALUE);
	assert(extended->parent == in_a);
	assert(pg_context_lookup(extended, x) == in_a);
	assert(pg_context_lookup(extended, y) == extended);
	for (size_t i = 0; i < 1000; ++i) {
		assert(pg_context_bind(&typing, in_a, pg_binder(graph), a, PG_JUDGEMENT_VALUE));
	}
	assert(in_a == pg_context_bind(&typing, NULL, x, a, PG_JUDGEMENT_VALUE));
	assert(in_a->declared_type == a);
	assert(in_b->declared_type == b);
	assert(!pg_context_bind(&typing, NULL, type_a, a, PG_JUDGEMENT_VALUE));
	const struct pg_term *vx = pg_reference(graph, x);
	const struct pg_occurrence *body_a = pg_occurrence(&typing, PG_JUDGEMENT_INPUT, in_a, vx, NULL, NULL, 0, NULL);
	const struct pg_occurrence *body_b = pg_occurrence(&typing, PG_JUDGEMENT_INPUT, in_b, vx, NULL, NULL, 0, NULL);
	assert(body_a && body_b && body_a != body_b);
	assert(body_a->core == body_b->core);
	const struct pg_occurrence *lambda_a = pg_occurrence(&typing, PG_JUDGEMENT_INPUT, NULL, identity, NULL, NULL, 1, &body_a);
	const struct pg_occurrence *lambda_b = pg_occurrence(&typing, PG_JUDGEMENT_INPUT, NULL, identity, NULL, NULL, 1, &body_b);
	assert(lambda_a && lambda_b && lambda_a != lambda_b);
	assert(lambda_a->core == lambda_b->core);
	assert(lambda_a == pg_occurrence(&typing, PG_JUDGEMENT_INPUT, NULL, identity, NULL, NULL, 1, &body_a));
	assert(lambda_a->operands[0]->context == in_a);
	assert(lambda_b->operands[0]->context == in_b);
	assert(pg_occurrence_scoped_input(lambda_a, 0) == body_a);
	assert(pg_occurrence_scoped_input(lambda_b, 0) == body_b);
	assert(!pg_occurrence_scoped_input(NULL, 0));
	assert(!pg_occurrence_scoped_input(lambda_a, 1));
	const struct pg_occurrence *wrong_binder = pg_occurrence(&typing, PG_JUDGEMENT_INPUT, NULL,
		pg_lambda(graph, y, vx), NULL, NULL, 1, &body_a);
	const struct pg_occurrence *wrong_body = pg_occurrence(&typing, PG_JUDGEMENT_INPUT, NULL,
		pg_lambda(graph, x, a), NULL, NULL, 1, &body_a);
	const struct pg_occurrence *wrong_scope = pg_occurrence(&typing, PG_JUDGEMENT_INPUT, in_a,
		identity, NULL, NULL, 1, &body_a);
	assert(!pg_occurrence_scoped_input(wrong_binder, 0));
	assert(!pg_occurrence_scoped_input(wrong_body, 0));
	assert(!pg_occurrence_scoped_input(wrong_scope, 0));
	const struct pg_occurrence *annotated = pg_occurrence(&typing, PG_JUDGEMENT_INPUT, in_a, vx, NULL, a, 0, NULL);
	assert(annotated && annotated != body_a);
	assert(annotated->annotation == a);
	const struct pg_occurrence *typed_a = pg_occurrence(&typing, PG_JUDGEMENT_VALUE, in_a, vx, a, NULL, 0, NULL);
	const struct pg_occurrence *typed_b = pg_occurrence(&typing, PG_JUDGEMENT_VALUE, in_a, vx, b, NULL, 0, NULL);
	assert(typed_a && typed_b && typed_a != typed_b && typed_a != body_a);
	assert(typed_a->core == typed_b->core && typed_a->context == typed_b->context);
	assert(typed_a->classifier == a && typed_b->classifier == b);
	assert(typed_a == pg_occurrence(&typing, PG_JUDGEMENT_VALUE, in_a, vx, a, NULL, 0, NULL));
	const struct pg_occurrence *as_type = pg_occurrence_boundary(&typing, typed_a, PG_JUDGEMENT_VALUE_TYPE, a);
	assert(as_type && as_type != typed_a && as_type->core == typed_a->core);
	assert(as_type->classifier == typed_a->classifier && as_type->judgement == PG_JUDGEMENT_VALUE_TYPE);
	assert(as_type->origin == typed_a && !as_type->operand_count);
	assert(pg_occurrence_boundary(&typing, as_type, PG_JUDGEMENT_VALUE, a) == typed_a);
	assert(!pg_occurrence_boundary(&typing, typed_a, PG_JUDGEMENT_CONTEXT, a));
	assert(!pg_occurrence_boundary(&typing, typed_a, PG_JUDGEMENT_VALUE, NULL));
	assert(!pg_occurrence_boundary(&typing, typed_a, PG_JUDGEMENT_INPUT, a));
	assert(typing.proofs.count == 0);
	assert(!pg_occurrence(&typing, PG_JUDGEMENT_INPUT, NULL, NULL, NULL, NULL, 0, NULL));
	assert(!pg_occurrence(&typing, PG_JUDGEMENT_INPUT, NULL, identity, NULL, NULL, 1, NULL));
	assert(!pg_occurrence(&typing, PG_JUDGEMENT_INPUT, NULL, identity, NULL, NULL, SIZE_MAX, &body_a));
	for (size_t i = 0; i < 1000; ++i) {
		const struct pg_term *variable = pg_reference(graph, pg_binder(graph));
		assert(pg_occurrence(&typing, PG_JUDGEMENT_INPUT, NULL, variable, NULL, NULL, 0, NULL));
	}
	assert(lambda_a == pg_occurrence(&typing, PG_JUDGEMENT_INPUT, NULL, identity, NULL, NULL, 1, &body_a));
	const struct pg_occurrence *parent = pg_occurrence(&typing, PG_JUDGEMENT_VALUE,
		in_a, pg_application(graph, identity, vx), a, NULL, 1, &typed_a);
	const struct pg_context_map *general = pg_context_map(&typing, in_a, in_a, 1, &typed_a);
	const struct pg_context_map *same = pg_context_map_projection(&typing, in_a, in_a);
	assert(same == general);
	const struct pg_context_map *projection = pg_context_map_projection(&typing, in_a, extended);
	assert(projection && projection->count == 1);
	assert(pg_context_map(&typing, in_a, extended, 1, projection->images) == projection);
	const struct pg_context_map *family_projection = pg_context_map_projection(&typing, family_binding, family_binding);
	assert(family_projection && family_projection->images[0]->judgement == PG_JUDGEMENT_TYPE_FAMILY);
	size_t projections = typing.context_projections.count, maps = typing.context_maps.count;
	size_t occurrences = typing.occurrences.count, terms = graph->terms.count;
	for (size_t i = 0; i < 10000; ++i) {
		assert(pg_context_map_projection(&typing, in_a, in_a) == general);
		assert(pg_context_map_projection(&typing, in_a, extended) == projection);
		assert(pg_context_map(&typing, in_a, extended, 1, projection->images) == projection);
	}
	const struct pg_occurrence *too_many[] = {projection->images[0], projection->images[0]};
	assert(!pg_context_map(&typing, in_a, extended, 2, too_many));
	assert(!pg_context_map(&typing, in_a, extended, 0, NULL));
	assert(!pg_context_map(&typing, in_a, extended, 1, &typed_a));
	assert(!pg_context_map_projection(&typing, in_a, in_b));
	assert(!pg_context_map_projection(&typing, extended, in_a));
	assert(!pg_context_map_projection(&typing, family_binding, in_a));
	assert(typing.context_projections.count == projections && typing.context_maps.count == maps);
	assert(typing.occurrences.count == occurrences && graph->terms.count == terms);
	const struct pg_context_map *empty_map = pg_context_map(&typing, NULL, extended, 0, NULL);
	assert(empty_map && pg_context_map_projection(&typing, NULL, extended) == empty_map);
	const struct pg_occurrence *deep = parent;
	for (size_t i = 0; i < 10000; ++i)
		deep = pg_occurrence_mapped(&typing, PG_JUDGEMENT_VALUE, parent->core, a, NULL, deep, same);
	struct pg_occurrence_input *input = pg_occurrence_input_request(&typing, deep, 0);
	assert(input && !pg_occurrence_input_result(input));
	assert(pg_occurrence_input_advance(input, 0) == PG_INPUT_PENDING);
	while (pg_occurrence_input_advance(input, 1) == PG_INPUT_PENDING) {}
	assert(pg_occurrence_input_result(input) == typed_a);
	assert(pg_occurrence_input_steps(input) == 20002);
	assert(pg_occurrence_input_request(&typing, deep, 0) == input);
	assert(pg_occurrence_input_advance(input, 1000) == PG_INPUT_READY);
	assert(pg_occurrence_input_steps(input) == 20002);
	struct pg_occurrence_action *identity_action = pg_occurrence_action_request(&typing, same, typed_a);
	assert(pg_occurrence_action_result(identity_action) == typed_a);
	assert(pg_occurrence_action_steps(identity_action) == 1);
	input = pg_occurrence_input_request(&typing, parent, 1);
	assert(pg_occurrence_input_advance(input, 10) == PG_INPUT_UNAVAILABLE);
	assert(!pg_occurrence_input_result(input));
	const struct pg_occurrence *scoped = pg_occurrence(&typing, PG_JUDGEMENT_COMPUTATION,
		NULL, identity, a, NULL, 1, &typed_a);
	input = pg_occurrence_input_request(&typing, scoped, 0);
	assert(pg_occurrence_input_advance(input, 10) == PG_INPUT_READY);
	assert(pg_occurrence_input_result(input) == typed_a);
	const struct pg_occurrence *derived = pg_occurrence_derived(&typing, parent, PG_JUDGEMENT_VALUE, vx, a);
	assert(derived && !derived->operand_count && derived->origin == parent && !derived->map);
	assert(!pg_occurrence_scoped_input(deep, 0));
	assert(!pg_occurrence_scoped_input(derived, 0));
	input = pg_occurrence_input_request(&typing, derived, 0);
	assert(pg_occurrence_input_advance(input, 10) == PG_INPUT_UNAVAILABLE);
	assert(pg_occurrence_input_advance(NULL, 10) == PG_INPUT_ERROR);
	/* Repeated component selection has depth independent of the C stack.
	 * One outer transition must not advance the entire dependency chain. */
	for (size_t budget = 1; budget <= 64; budget *= 64) {
		const struct pg_occurrence *nested[10001];
		const struct pg_term *head = pg_reference(graph, pg_binder(graph));
		nested[0] = parent;
		for (size_t i = 1; i <= 10000; ++i)
			nested[i] = pg_occurrence(&typing, PG_JUDGEMENT_VALUE, in_a,
				pg_application(graph, head, nested[i - 1]->core), a, NULL, 1, &nested[i - 1]);
		deep = nested[10000];
		for (size_t i = 10000; i; --i)
			deep = pg_occurrence_selected(&typing, deep, 0, NULL,
				PG_JUDGEMENT_VALUE, nested[i - 1]->core, a);
		input = pg_occurrence_input_request(&typing, deep, 0);
		size_t requests = typing.occurrence_inputs.count;
		assert(pg_occurrence_input_advance(input, 1) == PG_INPUT_PENDING);
		assert(pg_occurrence_input_steps(input) == 1);
		assert(typing.occurrence_inputs.count == requests + 1);
		/* Finish a shared dependency separately while the outer query waits. */
		struct pg_occurrence_input *shared = pg_occurrence_input_request(&typing, deep->origin, 0);
		if (budget == 1) {
			while (pg_occurrence_input_advance(shared, budget) == PG_INPUT_PENDING) {}
		} else {
			/* The dependency's own suspended stack must also be released when
			 * the outer caller finishes it. Its frames are not the caller's. */
			assert(pg_occurrence_input_advance(shared, 1) == PG_INPUT_PENDING);
		}
		while (pg_occurrence_input_advance(input, budget) == PG_INPUT_PENDING) {}
		assert(pg_occurrence_input_result(input) == typed_a);
		assert(pg_occurrence_input_steps(shared) <= 40002);
		if (budget == 1) assert(pg_occurrence_input_steps(input) <= 5);
		assert(free_wait_count(&typing) == 10000 + (budget != 1));
		struct pg_typing_wait *free_waits = typing.free_waits;
		assert(pg_occurrence_input_advance(shared, 0) == PG_INPUT_READY);
		assert(typing.free_waits == free_waits);
		uint64_t steps = pg_occurrence_input_steps(input);
		requests = typing.occurrence_inputs.count;
		assert(pg_occurrence_input_request(&typing, deep, 0) == input);
		assert(pg_occurrence_input_advance(input, 100000) == PG_INPUT_READY);
		assert(pg_occurrence_input_steps(input) == steps && typing.occurrence_inputs.count == requests);
	}
	/* Unavailable selections release the same scratch frames as successes. */
	size_t free_before = free_wait_count(&typing);
	deep = pg_occurrence_selected(&typing, parent, 1, NULL, PG_JUDGEMENT_VALUE, vx, a);
	for (size_t i = 0; i < 32; ++i)
		deep = pg_occurrence_selected(&typing, deep, 0, NULL, PG_JUDGEMENT_VALUE, vx, a);
	input = pg_occurrence_input_request(&typing, deep, 0);
	while (pg_occurrence_input_advance(input, 1) == PG_INPUT_PENDING) {}
	assert(pg_occurrence_input_advance(input, 0) == PG_INPUT_UNAVAILABLE);
	assert(!pg_occurrence_input_result(input) && free_wait_count(&typing) == free_before);
	assert(!typing.proofs.count && !typing.substitutions.jobs.count && typing.occurrence_actions.count == 1);
	pg_typing_destroy(&typing);
	puts("typing inputs: persistent contexts and distinct occurrences over shared Core passed");
}

static const struct pg_evidence *checked_normalize(struct pg_typing *typing,
	struct pg_whnf_work *work, const struct pg_evidence *input)
{
	struct pg_whnf_job *job = pg_whnf_request(work, &pg_pure_policy, pg_evidence_subject(input)->core);
	assert(job && pg_whnf_advance(job, 100000) == PG_EVAL_WHNF);
	const struct pg_evidence *result = pg_prove_normalization(typing, input, pg_whnf_certificate(job));
	assert(result && pg_evidence_context(result) == pg_evidence_context(input));
	assert(pg_evidence_classifier(result) == pg_evidence_classifier(input));
	return result;
}

static void unary_inversion_receipts(struct pg_graph *graph)
{
	for (size_t variant = 0; variant < 4; ++variant) {
		struct pg_typing typing, foreign;
		struct pg_whnf_work evaluation;
		assert(!pg_typing_init(&typing, graph));
		assert(!pg_typing_init(&foreign, graph));
		assert(!pg_whnf_work_init(&evaluation, graph));
		const struct pg_evidence *empty = pg_prove_empty_context(&typing);
		const struct pg_object *a = pg_binder(graph), *x = pg_binder(graph);
		const struct pg_evidence *parameters = pg_prove_context_extension(&typing, empty, a,
			pg_prove_universe(&typing, empty, 0));
		const struct pg_evidence *context = pg_prove_context_extension(&typing, parameters, x,
			pg_prove_value_type(&typing, pg_prove_variable(&typing, parameters, a)));
		const struct pg_evidence *source = pg_prove_return(&typing,
			pg_prove_variable(&typing, context, x));
		if (variant & 1) source = pg_prove_thunk(&typing, source);
		const struct pg_evidence *acted = pg_prove_reflexivity(&typing,
			pg_prove_classifier(&typing, context, source), source);
		const struct pg_evidence *formation = checked_normalize(&typing, &evaluation,
			pg_prove_classifier(&typing, context, acted));
		const struct pg_evidence *normal = checked_normalize(&typing, &evaluation, acted);
		struct pg_conversion conversion;
		assert(!pg_conversion_init(&conversion, &evaluation, pg_evidence_classifier(normal),
			pg_evidence_subject(formation)->core));
		assert(pg_conversion_advance(&conversion, 10000) == PG_CONVERSION_EQUAL);
		source = pg_prove_conversion(&typing, normal, formation, pg_conversion_certificate(&conversion));
		pg_conversion_destroy(&conversion);
		assert(source);
		const struct pg_evidence *canonical = source;
		if (variant & 2) source = pg_prove_reindex(&typing,
			pg_prove_substitution_projection(&typing, context, context), source);
		const struct pg_evidence *content = variant & 1 ? pg_prove_thunk_computation(&typing, source)
			: pg_prove_return_value(&typing, source);
		assert(content && pg_evidence_subject(content)->origin == pg_evidence_subject(source));
		assert(pg_evidence_rule(content) == (variant & 1 ? PG_THUNK_COMPUTATION : PG_RETURN_VALUE));
		assert(pg_evidence_premise_count(content) == 1 && !pg_evidence_premise(content, 1));
		assert(pg_evidence_premise(content, 0) == canonical);
		assert(!pg_evidence_retained_premise_count(content));
		reconstruct_derivation(&typing, content);
		size_t proofs = typing.proofs.count, occurrences = typing.occurrences.count;
		assert((variant & 1 ? pg_prove_thunk_computation(&typing, source)
			: pg_prove_return_value(&typing, source)) == content);
		assert(typing.proofs.count == proofs && typing.occurrences.count == occurrences);
		assert(!pg_prove_return_value(&foreign, source) && !pg_prove_thunk_computation(&foreign, source));
		pg_typing_destroy(&foreign);
		pg_typing_destroy(&typing);
		assert(pg_evidence_premise(content, 0) == canonical);
		pg_whnf_work_destroy(&evaluation);
	}
	puts("unary inversions: borrowed origins, exact alternatives, reconstruction and index-free lifetime passed");
}

static void returned_value_rebase_test(struct pg_graph *graph)
{
	struct pg_typing typing;
	struct pg_whnf_work evaluation;
	assert(!pg_typing_init(&typing, graph));
	assert(!pg_whnf_work_init(&evaluation, graph));
	const struct pg_evidence *empty = pg_prove_empty_context(&typing);
	const struct pg_evidence *u1 = pg_prove_universe(&typing, empty, 1);
	const struct pg_object *a = pg_binder(graph), *x = pg_binder(graph);
	const struct pg_evidence *scope = pg_prove_context_extension(&typing, empty, a, u1);
	const struct pg_evidence *value = pg_prove_thunk(&typing,
		pg_prove_return(&typing, pg_prove_variable(&typing, scope, a)));
	const struct pg_evidence *argument = pg_prove_context_extension(&typing, scope, x,
		pg_prove_classifier(&typing, scope, value));
	const struct pg_evidence *body = pg_prove_return(&typing, pg_prove_variable(&typing, argument, x));
	const struct pg_evidence *identity = pg_prove_lambda(&typing,
		pg_prove_pi(&typing, argument, pg_prove_classifier(&typing, argument, body)), body);
	const struct pg_evidence *normal = checked_normalize(&typing, &evaluation,
		pg_prove_fold(&typing, pg_prove_return(&typing, value), identity));
	const struct pg_evidence *extracted = pg_prove_return_value(&typing, normal);
	assert(extracted);
	const struct pg_evidence *destination = pg_prove_context_extension(&typing, empty, pg_binder(graph), u1);
	const struct pg_evidence *u0 = pg_prove_type_value(&typing, pg_prove_universe(&typing, empty, 0));
	const struct pg_evidence *images[] = {pg_prove_projection(&typing, destination, u0)};
	const struct pg_evidence *map = pg_prove_substitution(&typing, scope, destination, 1, images);
	const struct pg_evidence *mapped = pg_prove_reindex(&typing, map, extracted);
	assert(mapped);
	struct pg_typed_query *query = pg_rebase_request(&typing, empty, mapped);
	assert(query && pg_typed_query_role(query)->size <= 5 * sizeof(void *));
	while (!pg_typed_query_advance(query, 1)) assert(pg_typed_query_steps(query) < 1000);
	const struct pg_evidence *result = pg_typed_query_result(query);
	const struct pg_evidence *expected = pg_prove_thunk(&typing, pg_prove_return(&typing, u0));
	assert(result && pg_evidence_context(result) == pg_evidence_context(empty));
	assert(pg_evidence_subject(result)->core == pg_evidence_subject(expected)->core);
	assert(pg_evidence_classifier(result) == pg_evidence_classifier(expected));
	reconstruct_derivation(&typing, result);
	size_t proofs = typing.proofs.count, subjects = typing.occurrences.count;
	uint64_t steps = pg_typed_query_steps(query);
	assert(pg_rebase_request(&typing, empty, mapped) == query);
	assert(pg_typed_query_advance(query, 64) == 1 && pg_typed_query_steps(query) == steps);
	assert(typing.proofs.count == proofs && typing.occurrences.count == subjects);
	query = pg_rebase_request(&typing, empty, extracted);
	while (!pg_typed_query_advance(query, 1)) assert(pg_typed_query_steps(query) < 1000);
	assert(!pg_typed_query_result(query));
	pg_whnf_work_destroy(&evaluation);
	pg_typing_destroy(&typing);
	puts("returned value rebase: checked computation transport progresses and rejects capture");
}

static void evidence_test(struct pg_graph *graph)
{
	struct pg_typing typing;
	assert(pg_typing_init(&typing, graph) == 0);
	const struct pg_evidence *empty = pg_prove_empty_context(&typing);
	assert(empty && pg_evidence_rule(empty) == PG_CONTEXT_EMPTY);
	assert(empty == pg_prove_empty_context(&typing));
	const struct pg_evidence *u0 = pg_prove_universe(&typing, empty, 0);
	const struct pg_evidence *u1 = pg_prove_universe(&typing, empty, 1);
	assert(u0 && u1);
	assert(pg_evidence_classifier(u0) == pg_universe(graph, 1));
	assert(pg_evidence_premise(u0, 0) == empty);
	assert(pg_evidence_premise_count(u0) == 1);
	assert(pg_evidence_retained_premise_bytes(u0) == sizeof(const struct pg_evidence *));
	assert(!pg_evidence_premise(u0, 1));
	assert(!pg_prove_universe(&typing, empty, UINT64_MAX));
	const struct pg_object *a = pg_binder(graph);
	const struct pg_object *x = pg_binder(graph);
	const struct pg_object *y = pg_binder(graph);
	const struct pg_evidence *a_context = pg_prove_context_extension(&typing, empty, a, u0);
	assert(a_context && pg_context_declared_input(&typing, a_context) == u0);
	const struct pg_context *owned_context = pg_evidence_context(a_context);
	assert(pg_context_owned_by(owned_context, &typing) && pg_context_owned_by(NULL, &typing));
	assert(!pg_context_owned_by(NULL, NULL));
	struct pg_context copied_context = *owned_context;
	assert(copied_context.receipts && !pg_context_owned_by(&copied_context, &typing));
	struct pg_typing foreign_context_owner;
	assert(!pg_typing_init(&foreign_context_owner, graph));
	const struct pg_context *foreign_context = pg_context_intern(&foreign_context_owner, &copied_context);
	assert(foreign_context && foreign_context != owned_context);
	assert(pg_context_owned_by(foreign_context, &foreign_context_owner));
	assert(!pg_context_owned_by(foreign_context, &typing));
	assert(!pg_context_owned_by(owned_context, &foreign_context_owner));
	pg_typing_destroy(&foreign_context_owner);
	assert(!pg_context_owned_by(foreign_context, &foreign_context_owner));
	const struct pg_evidence *a_type = pg_prove_variable(&typing, a_context, a);
	assert(a_type && pg_evidence_classifier(a_type) == pg_universe(graph, 0));
	const struct pg_evidence *x_context = pg_prove_context_extension(&typing, a_context, x, a_type);
	assert(x_context);
	const struct pg_evidence *mapped_universe = pg_prove_projection(&typing, a_context, u0);
	assert(mapped_universe && pg_evidence_premise_count(mapped_universe) == 2);
	assert(!pg_evidence_retained_premise_count(mapped_universe));
	assert(pg_evidence_premise(mapped_universe, 0) == a_context);
	assert(pg_evidence_premise(mapped_universe, 1) == u0);
	const struct pg_evidence *alternate_universe = pg_prove_reindex(&typing,
		pg_prove_substitution_projection(&typing, empty, empty), u0);
	const struct pg_evidence *selected_projection = pg_prove_projection(&typing, a_context, alternate_universe);
	assert(selected_projection != mapped_universe);
	assert(pg_evidence_subject(selected_projection) == pg_evidence_subject(mapped_universe));
	assert(pg_evidence_retained_premise_count(selected_projection) == 1);
	assert(pg_evidence_retained_premise_bytes(selected_projection) == 2 * sizeof(const struct pg_evidence *));
	assert(pg_evidence_premise(selected_projection, 0) == a_context);
	assert(pg_evidence_premise(selected_projection, 1) == alternate_universe);
	assert(!pg_evidence_premise(selected_projection, 2));
	reconstruct_derivation(&typing, mapped_universe);
	reconstruct_derivation(&typing, selected_projection);
	const struct pg_evidence *variable_projection = pg_prove_projection(&typing, x_context, a_type);
	assert(!pg_evidence_subject(variable_projection)->origin);
	assert(pg_evidence_retained_premise_count(variable_projection) == 2);
	reconstruct_derivation(&typing, variable_projection);
	const struct pg_evidence *fa = pg_prove_return_type(&typing, a_type);
	assert(fa && pg_evidence_judgement(fa) == PG_JUDGEMENT_COMPUTATION_TYPE);
	assert(!pg_prove_value_type(&typing, fa));
	assert(!pg_prove_context_extension(&typing, a_context, x, fa));
	assert(!pg_prove_return_type(&typing, fa));
	assert(!pg_prove_thunk_type(&typing, a_type));
	const struct pg_evidence *ufa = pg_prove_thunk_type(&typing, fa);
	assert(ufa && pg_evidence_judgement(ufa) == PG_JUDGEMENT_VALUE_TYPE);
	assert(pg_prove_context_extension(&typing, a_context, pg_binder(graph), ufa));
	const struct pg_evidence *a_in_x = pg_prove_variable(&typing, x_context, a);
	const struct pg_evidence *fa_in_x = pg_prove_return_type(&typing, a_in_x);
	const struct pg_evidence *pi = pg_prove_pi(&typing, x_context, fa_in_x);
	assert(pi && pg_evidence_judgement(pi) == PG_JUDGEMENT_COMPUTATION_TYPE);
	assert(pg_evidence_classifier(pi) == pg_universe(graph, 0));
	assert(pg_prove_pi(&typing, x_context, fa_in_x) == pi);
	assert(!pg_evidence_premise_count(pi));
	assert(pg_evidence_binding_scope(pi) == pg_evidence_scope(x_context));
	assert(pg_evidence_subject(pi)->operands[1] == pg_evidence_subject(fa_in_x));
	assert(!pg_prove_pi(&typing, x_context, a_in_x));
	assert(!pg_prove_pi(&typing, x_context, fa));
	assert(!pg_prove_pi(&typing, empty, fa_in_x));
	assert(!pg_prove_context_extension(&typing, a_context, pg_binder(graph), pi));
	const struct pg_evidence *high = pg_prove_universe(&typing, x_context, 2);
	const struct pg_evidence *fhigh = pg_prove_return_type(&typing, high);
	const struct pg_evidence *high_pi = pg_prove_pi(&typing, x_context, fhigh);
	assert(high_pi && pg_evidence_classifier(high_pi) == pg_universe(graph, 3));
	const struct pg_term *inner;
	assert(pg_thunk_type_view(pg_evidence_subject(ufa)->core, &inner));
	assert(inner == pg_evidence_subject(fa)->core);
	assert(pg_return_type_view(inner, &inner) && inner == pg_reference(graph, a));
	const struct pg_evidence *x_term = pg_prove_variable(&typing, x_context, x);
	assert(x_term && pg_evidence_classifier(x_term) == pg_reference(graph, a));
	const struct pg_evidence *returned = pg_prove_return(&typing, x_term);
	assert(returned && pg_evidence_classifier(returned) == pg_evidence_subject(fa_in_x)->core);
	assert(pg_prove_return_value(&typing, returned) == x_term);
	assert(!pg_prove_return_value(&typing, x_term));
	assert(!pg_prove_return_value(&typing, NULL));
	const struct pg_evidence *delayed = pg_prove_thunk(&typing, returned);
	const struct pg_evidence *forced = pg_prove_force(&typing, delayed);
	assert(forced && pg_evidence_classifier(forced) == pg_evidence_classifier(returned));
	assert(pg_evidence_subject(forced)->core != pg_evidence_subject(returned)->core);
	struct pg_whnf_work evaluation;
	assert(pg_whnf_work_init(&evaluation, graph) == 0);
	assert(pg_evidence_subject(checked_normalize(&typing, &evaluation, forced))->core
		== pg_evidence_subject(returned)->core);
	assert(checked_normalize(&typing, &evaluation, returned) == returned);
	assert(checked_normalize(&typing, &evaluation, x_term) == x_term);
	assert(!pg_prove_force(&typing, x_term));
	assert(!pg_prove_return(&typing, returned));
	assert(!pg_prove_thunk(&typing, x_term));
	const struct pg_evidence *identity = pg_prove_lambda(&typing, pi, returned);
	assert(identity && pg_evidence_classifier(identity) == pg_evidence_subject(pi)->core);
	/* The Pi construction, not the route by which it was checked, supplies
	 * Lambda's binder and body scope. No second scope or term is rebuilt. */
	assert(pg_prove_thunk_content(&typing, pg_prove_thunk_type(&typing, pi)) == pi);
	const struct pg_evidence *alternate_pi = pg_prove_reindex(&typing,
		pg_prove_substitution_projection(&typing, a_context, a_context), pi);
	assert(alternate_pi && pg_evidence_rule(alternate_pi) != PG_PI_FORM);
	assert(pg_evidence_subject(alternate_pi) == pg_evidence_subject(pi));
	size_t contexts_before = typing.contexts.count, terms_before = graph->terms.count;
	const struct pg_evidence *alternate_identity = pg_prove_lambda(&typing, alternate_pi, returned);
	assert(alternate_identity && pg_evidence_subject(alternate_identity) == pg_evidence_subject(identity));
	assert(typing.contexts.count == contexts_before && graph->terms.count == terms_before);
	assert(pg_prove_lambda(&typing, alternate_pi, returned) == alternate_identity);
	assert(!pg_prove_lambda(&typing, alternate_pi, x_term));
	assert(!pg_prove_lambda(&typing, pg_prove_thunk_type(&typing, pi), returned));
	assert(!pg_prove_lambda(&typing, fa, returned));
	assert(!pg_prove_lambda(&typing, pi, x_term));
	assert(!pg_prove_lambda(&typing, high_pi, returned));
	assert(!pg_prove_application(&typing, identity, x_term)); /* Different scopes. */
	const struct pg_evidence *y_context = pg_prove_context_extension(&typing, x_context, y, a_in_x);
	const struct pg_evidence *y_term = pg_prove_variable(&typing, y_context, y);
	const struct pg_evidence *a_in_y = pg_prove_variable(&typing, y_context, a);
	const struct pg_evidence *fa_in_y = pg_prove_return_type(&typing, a_in_y);
	const struct pg_evidence *pi_y = pg_prove_pi(&typing, y_context, fa_in_y);
	const struct pg_evidence *return_y = pg_prove_return(&typing, y_term);
	const struct pg_evidence *identity_y = pg_prove_lambda(&typing, pi_y, return_y);
	assert(!pg_prove_lambda(&typing, alternate_pi, return_y));
	const struct pg_evidence *app = pg_prove_application(&typing, identity_y, x_term);
	assert(app && pg_evidence_classifier(app) == pg_evidence_classifier(returned));
	assert(pg_prove_application(&typing, identity_y, x_term) == app);
	assert(pg_evidence_subject(app)->operands[0] == pg_evidence_subject(identity_y));
	/* Check beta's substitution independently of the evaluator. */
	const struct pg_evidence *beta_images[] = {a_in_x, x_term, x_term};
	const struct pg_evidence *substitution = pg_prove_substitution(&typing, y_context, x_context, 3, beta_images);
	const struct pg_evidence *reduct = pg_prove_reindex(&typing, substitution, return_y);
	assert(reduct && pg_evidence_rule(reduct) == PG_REINDEX);
	assert(pg_evidence_subject(reduct)->core == pg_evidence_subject(returned)->core);
	assert(pg_evidence_classifier(reduct) == pg_evidence_classifier(app));
	assert(pg_prove_reindex(&typing, substitution, return_y) == reduct);
	assert(pg_evidence_subject(checked_normalize(&typing, &evaluation, app))->core
		== pg_evidence_subject(reduct)->core);
	const struct pg_evidence *weakened_function = pg_prove_projection(&typing, y_context, identity_y);
	const struct pg_evidence *weakened_app = pg_prove_application(&typing, weakened_function, y_term);
	const struct pg_evidence *weakened_reduct = checked_normalize(&typing, &evaluation, weakened_app);
	assert(weakened_reduct && pg_evidence_subject(weakened_reduct)->core == pg_evidence_subject(return_y)->core);
	/* Alpha alignment may rename bound pointers, never free arguments. */
	assert(!pg_prove_normalization(&typing, app, pg_evidence_normalization(weakened_reduct)));
	/* Congruent NF exposes checked result inputs, not the source's redexes.
	 * The Lambda body retains its extended context; RETURN/THUNK do not. */
	const struct pg_evidence *suspended_app = pg_prove_thunk(&typing, app);
	const struct pg_evidence *redex_lambda = pg_prove_lambda(&typing, pi_y, weakened_app);
	const struct pg_evidence *nf_scope = pg_prove_context_extension(&typing, x_context, pg_binder(graph), a_in_x);
	const struct pg_evidence *nf_images[] = {a_in_y, y_term};
	const struct pg_evidence *nf_map = pg_prove_substitution(&typing, x_context, y_context, 2, nf_images);
	assert(nf_scope && nf_map);
	const struct pg_evidence *normal_inputs[] = {suspended_app,
		pg_prove_return(&typing, suspended_app),
		redex_lambda, pg_prove_projection(&typing, nf_scope, suspended_app),
		pg_prove_reindex(&typing, nf_map, suspended_app),
		pg_prove_projection(&typing, nf_scope, redex_lambda),
		pg_prove_reindex(&typing, nf_map, redex_lambda)};
	const struct pg_term *input_results[] = {pg_evidence_subject(returned)->core,
		pg_evidence_subject(delayed)->core, NULL, pg_evidence_subject(returned)->core,
		pg_evidence_subject(return_y)->core, NULL, NULL};
	for (size_t i = 0; i < sizeof(normal_inputs) / sizeof(*normal_inputs); ++i) {
		assert(normal_inputs[i]);
		struct pg_nf_job *nf = pg_nf_request(&evaluation, &pg_pure_policy,
			pg_evidence_subject(normal_inputs[i])->core);
		while (pg_nf_advance(nf, i % 2 ? 64 : 1) == PG_NF_PENDING)
			assert(pg_nf_steps(nf) < 100000);
		const struct pg_reduction_certificate *receipt = pg_nf_certificate(nf);
		assert(pg_reduction_congruence(receipt));
		const struct pg_evidence *input = pg_prove_normalization_input(&typing, normal_inputs[i], receipt, 0);
		assert(input);
		const struct pg_context *parent_scope = pg_evidence_context(normal_inputs[i]);
		if (input_results[i]) {
			assert(pg_evidence_subject(input)->core == input_results[i]);
			assert(pg_evidence_context(input) == parent_scope);
		} else {
			const struct pg_term *lambda = pg_nf_result(nf);
			assert(lambda->kind == PG_LAMBDA);
			assert(pg_evidence_subject(input)->core == lambda->as.lambda.body);
			assert(pg_evidence_context(input)->parent == parent_scope);
			assert(pg_evidence_context(input)->binder == lambda->as.lambda.binder);
		}
		struct pg_occurrence_input *source_input = pg_occurrence_input_request(&typing, pg_evidence_subject(normal_inputs[i]), 0);
		assert(pg_occurrence_input_advance(source_input, 0) == PG_INPUT_READY);
		assert(pg_evidence_classifier(input) == pg_occurrence_input_result(source_input)->classifier);
		reconstruct_derivation(&typing, input);
		const struct pg_evidence *normal = pg_prove_normalization(&typing, normal_inputs[i], receipt);
		assert(normal && pg_evidence_subject(normal)->origin == pg_evidence_subject(normal_inputs[i]));
		assert(!pg_evidence_subject(normal)->operand_count);
		if (input_results[i]) {
			const struct pg_evidence *extraction = i == 1 ? pg_prove_return_value(&typing, normal)
				: pg_prove_thunk_computation(&typing, normal);
			assert(extraction && pg_evidence_subject(extraction) == pg_evidence_subject(input));
			reconstruct_derivation(&typing, extraction);
		}
		size_t proofs = typing.proofs.count, occurrences = typing.occurrences.count;
		assert(pg_prove_normalization_input(&typing, normal_inputs[i], receipt, 0) == input);
		assert(typing.proofs.count == proofs && typing.occurrences.count == occurrences);
		assert(!pg_prove_normalization_input(&typing, normal_inputs[i], receipt, 1));
		assert(!pg_prove_normalization_input(&typing, returned, receipt, 0));
		if (i == 0 || i == 2) {
			const struct pg_evidence *wrapped[] = {pg_prove_projection(&typing, nf_scope, normal),
				pg_prove_reindex(&typing, nf_map, normal)};
			for (size_t j = 0; j < 2; ++j) {
				assert(wrapped[j]);
				const struct pg_occurrence *parent = pg_evidence_subject(wrapped[j]);
				struct pg_occurrence_input *blocked = pg_occurrence_input_request(&typing, parent, 0);
				proofs = typing.proofs.count;
				while (pg_occurrence_input_advance(blocked, 1) == PG_INPUT_PENDING) {}
				assert(pg_occurrence_input_blocked_source(blocked) == pg_evidence_subject(normal));
				assert(!pg_occurrence_input_resume_request(&typing, blocked, NULL));
				/* A supplied child exhausts discovery even when its scope cannot
				 * be transported; do not rediscover the original blocked source. */
				struct pg_occurrence_input *wrong_scope = pg_occurrence_input_resume_request(&typing,
					blocked, pg_evidence_subject(u0));
				assert(pg_occurrence_input_advance(wrong_scope, 1) == PG_INPUT_UNAVAILABLE);
				assert(!pg_occurrence_input_blocked_source(wrong_scope));
				assert(!pg_occurrence_input_result(wrong_scope) && typing.proofs.count == proofs);
				struct pg_occurrence_input *moved_input = pg_occurrence_input_resume_request(&typing,
					blocked, pg_evidence_subject(input));
				assert(pg_occurrence_input_advance(moved_input, 0) == PG_INPUT_PENDING);
				assert(!pg_occurrence_input_blocked_source(moved_input));
				while (pg_occurrence_input_advance(moved_input, j ? 64 : 1) == PG_INPUT_PENDING)
					assert(pg_occurrence_input_steps(moved_input) < 100000);
				const struct pg_occurrence *moved = pg_occurrence_input_result(moved_input);
				assert(moved && typing.proofs.count == proofs);
				assert(!pg_occurrence_input_blocked_source(moved_input));
				struct pg_typed_query *checked_input = pg_typed_input_request(&typing, wrapped[j], 0);
				assert(checked_input && !pg_typed_query_advance(checked_input, 0));
				uint64_t steps = 0;
				while (!pg_typed_query_advance(checked_input, j ? 64 : 1)) {
					assert(pg_typed_query_steps(checked_input) <= steps + (j ? 64 : 1));
					steps = pg_typed_query_steps(checked_input);
					assert(steps < 10000);
				}
				assert(pg_typed_query_result(checked_input));
				struct pg_nf_job *again = pg_nf_request(&evaluation, &pg_pure_policy, pg_evidence_subject(wrapped[j])->core);
				while (pg_nf_advance(again, j ? 64 : 1) == PG_NF_PENDING) assert(pg_nf_steps(again) < 100000);
				const struct pg_reduction_certificate *again_receipt = pg_nf_certificate(again);
				const struct pg_evidence *child = pg_prove_normalization_input(&typing, wrapped[j], again_receipt, 0);
				assert(child);
				assert(pg_typed_query_result(checked_input) == child);
				assert(moved->core == pg_evidence_subject(child)->core);
				assert(moved->context == pg_evidence_context(child));
				assert(moved->classifier == pg_evidence_classifier(child));
				if (i == 2) {
					const struct pg_term *lambda = pg_nf_result(again);
					assert(lambda->kind == PG_LAMBDA && pg_evidence_subject(child)->core == lambda->as.lambda.body);
					assert(pg_evidence_context(child)->parent == pg_evidence_context(wrapped[j]));
					assert(pg_evidence_context(child)->binder == lambda->as.lambda.binder);
				} else {
					assert(pg_evidence_subject(child)->core == pg_evidence_subject(j ? return_y : returned)->core);
					assert(pg_evidence_context(child) == pg_evidence_context(wrapped[j]));
				}
				reconstruct_derivation(&typing, child);
				proofs = typing.proofs.count; occurrences = typing.occurrences.count;
				uint64_t moved_steps = pg_occurrence_input_steps(moved_input);
				assert(pg_occurrence_input_resume_request(&typing, blocked, pg_evidence_subject(input)) == moved_input);
				assert(pg_occurrence_input_advance(moved_input, 64) == PG_INPUT_READY);
				assert(pg_occurrence_input_steps(moved_input) == moved_steps);
				steps = pg_typed_query_steps(checked_input);
				assert(pg_typed_input_request(&typing, wrapped[j], 0) == checked_input);
				assert(pg_typed_query_advance(checked_input, 64) == 1 && pg_typed_query_steps(checked_input) == steps);
				assert(pg_prove_normalization_input(&typing, wrapped[j], again_receipt, 0) == child);
				assert(typing.proofs.count == proofs && typing.occurrences.count == occurrences);
			}
		}
	}
	assert(!pg_occurrence_input_resume_request(&typing, NULL, pg_evidence_subject(app)));
	assert(!pg_occurrence_input_resume_request(&typing,
		pg_occurrence_input_request(&typing, pg_evidence_subject(suspended_app), 0), pg_evidence_subject(app)));
	assert(!pg_typed_input_request(&typing, empty, 0));
	assert(!pg_typed_input_request(&typing, app, SIZE_MAX));
	struct pg_nf_job *beta_nf = pg_nf_request(&evaluation, &pg_pure_policy, pg_evidence_subject(app)->core);
	assert(pg_nf_advance(beta_nf, 100000) == PG_NF_DONE);
	assert(!pg_reduction_congruence(pg_nf_certificate(beta_nf)));
	assert(pg_reduction_head_congruence(pg_nf_certificate(beta_nf)));
	const struct pg_evidence *beta_result = pg_prove_normalization(&typing, app, pg_nf_certificate(beta_nf));
	assert(pg_evidence_premise_count(beta_result) == 1 && !pg_evidence_retained_premise_count(beta_result));
	assert(!pg_evidence_retained_premise_bytes(beta_result));
	assert(pg_evidence_premise(beta_result, 0) == app && !pg_evidence_premise(beta_result, 1));
	const struct pg_evidence *alternate_app = pg_prove_reindex(&typing,
		pg_prove_substitution_projection(&typing, x_context, x_context), app);
	assert(alternate_app != app && pg_evidence_subject(alternate_app) == pg_evidence_subject(app));
	const struct pg_evidence *selected_normal = pg_prove_normalization(&typing, alternate_app, pg_nf_certificate(beta_nf));
	assert(selected_normal != beta_result && pg_evidence_subject(selected_normal) == pg_evidence_subject(beta_result));
	assert(pg_evidence_retained_premise_count(selected_normal) == 1);
	assert(pg_evidence_retained_premise_bytes(selected_normal) == sizeof(const struct pg_evidence *));
	assert(pg_evidence_premise(selected_normal, 0) == alternate_app);
	assert(pg_prove_normalization(&typing, alternate_app, pg_nf_certificate(beta_nf)) == selected_normal);
	reconstruct_derivation(&typing, beta_result);
	reconstruct_derivation(&typing, selected_normal);
	struct pg_typed_query *changed_head = pg_typed_input_request(&typing, beta_result, 0);
	while (!pg_typed_query_advance(changed_head, 1)) assert(pg_typed_query_steps(changed_head) < 10000);
	/* The source is APP but its result is RETURN. Input zero must be the
	 * returned value, never the original callee. */
	assert(pg_typed_query_advance(changed_head, 0) == 1 && pg_typed_query_result(changed_head));
	const struct pg_evidence *beta_input = pg_typed_query_result(changed_head);
	assert(pg_evidence_subject(beta_input)->core == pg_evidence_subject(x_term)->core);
	assert(pg_evidence_classifier(beta_input) == pg_evidence_classifier(x_term));
	assert(pg_evidence_context(beta_input) == pg_evidence_context(x_term));
	assert(pg_prove_normalization_input(&typing, app, pg_nf_certificate(beta_nf), 0) == beta_input);
	assert(!pg_prove_normalization_input(&typing, app, pg_nf_certificate(beta_nf), 1));
	reconstruct_derivation(&typing, beta_input);
	const struct pg_evidence *mapped_beta[] = {pg_prove_projection(&typing, nf_scope, beta_result),
		pg_prove_reindex(&typing, nf_map, beta_result)};
	for (size_t i = 0; i < 2; ++i) {
		struct pg_typed_query *query = pg_typed_input_request(&typing, mapped_beta[i], 0);
		assert(query && !pg_typed_query_advance(query, 0));
		while (!pg_typed_query_advance(query, i ? 64 : 1)) assert(pg_typed_query_steps(query) < 10000);
		const struct pg_evidence *child = pg_typed_query_result(query);
		assert(child && pg_evidence_context(child) == pg_evidence_context(mapped_beta[i]));
		assert(pg_evidence_subject(child)->core == pg_evidence_subject(i ? y_term : x_term)->core);
		assert(pg_evidence_classifier(child) == pg_evidence_classifier(x_term));
		reconstruct_derivation(&typing, child);
		uint64_t steps = pg_typed_query_steps(query);
		assert(pg_typed_input_request(&typing, mapped_beta[i], 0) == query);
		assert(pg_typed_query_advance(query, 64) == 1 && pg_typed_query_steps(query) == steps);
	}
	assert(!pg_prove_normalization_input(&typing, NULL, pg_nf_certificate(beta_nf), 0));
	assert(!pg_prove_normalization_input(&typing, suspended_app, NULL, 0));
	assert(!pg_reduction_congruence(NULL));
	assert(!pg_reduction_head_congruence(NULL));
	assert(!pg_prove_application(&typing, identity_y, returned));
	assert(!pg_prove_application(&typing, identity_y, a_in_x));
	const struct pg_evidence *quoted_function = pg_prove_thunk(&typing, identity_y);
	assert(!pg_prove_application(&typing, quoted_function, x_term));
	assert(pg_prove_application(&typing, pg_prove_force(&typing, quoted_function), x_term));
	/* Beta can expose a neutral call rather than a constructor or RETURN.
	 * Its typed inputs still belong to the result, not the erased redex. */
	const struct pg_object *neutral_binder = pg_binder(graph);
	const struct pg_evidence *neutral_scope = pg_prove_context_extension(&typing, x_context,
		neutral_binder, pg_prove_thunk_type(&typing, pi_y));
	const struct pg_evidence *neutral = pg_prove_variable(&typing, neutral_scope, neutral_binder);
	const struct pg_evidence *force_neutral = pg_prove_force(&typing, neutral);
	const struct pg_evidence *neutral_x = pg_prove_projection(&typing, neutral_scope, x_term);
	const struct pg_evidence *neutral_domain = pg_prove_projection(&typing, neutral_scope, a_in_x);
	const struct pg_object *call_binder = pg_binder(graph);
	const struct pg_evidence *call_scope = pg_prove_context_extension(&typing, neutral_scope, call_binder, neutral_domain);
	const struct pg_evidence *call_argument = pg_prove_variable(&typing, call_scope, call_binder);
	const struct pg_evidence *call_function = pg_prove_projection(&typing, call_scope, force_neutral);
	const struct pg_evidence *neutral_bodies[] = {call_function,
		pg_prove_application(&typing, call_function, call_argument)};
	for (size_t i = 0; i < 2; ++i) {
		const struct pg_evidence *signature = pg_prove_pi(&typing, call_scope,
			pg_prove_classifier(&typing, call_scope, neutral_bodies[i]));
		const struct pg_evidence *redex = pg_prove_application(&typing,
			pg_prove_lambda(&typing, signature, neutral_bodies[i]), neutral_x);
		assert(redex);
		struct pg_nf_job *nf = pg_nf_request(&evaluation, &pg_pure_policy, pg_evidence_subject(redex)->core);
		while (pg_nf_advance(nf, i ? 64 : 1) == PG_NF_PENDING) assert(pg_nf_steps(nf) < 100000);
		assert(pg_reduction_head_congruence(pg_nf_certificate(nf)));
		const struct pg_evidence *normal = pg_prove_normalization(&typing, redex, pg_nf_certificate(nf));
		const struct pg_evidence *expected[] = {i ? force_neutral : neutral, neutral_x};
		for (size_t j = 0; j <= i; ++j) {
			struct pg_typed_query *query = pg_typed_input_request(&typing, normal, j);
			while (!pg_typed_query_advance(query, i ? 64 : 1)) assert(pg_typed_query_steps(query) < 10000);
			const struct pg_evidence *input = pg_typed_query_result(query);
			assert(input && pg_evidence_subject(input)->core == pg_evidence_subject(expected[j])->core);
			assert(pg_alpha_equal(pg_evidence_classifier(input), pg_evidence_classifier(expected[j])) == 1);
			assert(pg_evidence_context(input) == pg_evidence_context(normal));
			reconstruct_derivation(&typing, input);
			uint64_t steps = pg_typed_query_steps(query);
			size_t proofs = typing.proofs.count, subjects = typing.occurrences.count;
			assert(pg_typed_input_request(&typing, normal, j) == query);
			assert(pg_typed_query_advance(query, 64) == 1 && pg_typed_query_steps(query) == steps);
			assert(typing.proofs.count == proofs && typing.occurrences.count == subjects);
		}
		assert(!pg_prove_normalization_input(&typing, redex, pg_nf_certificate(nf), i + 1));
		/* Substituting an actual function removes neutrality. The same input
		 * query must follow that beta/force result instead of the old head. */
		const struct pg_evidence *images[] = {a_in_x, x_term, quoted_function};
		const struct pg_evidence *map = pg_prove_substitution(&typing, neutral_scope, x_context, 3, images);
		const struct pg_evidence *instantiated = pg_prove_reindex(&typing, map, redex);
		assert(instantiated && !pg_prove_normalization(&typing, instantiated, pg_nf_certificate(nf)));
		struct pg_nf_job *concrete = pg_nf_request(&evaluation, &pg_pure_policy, pg_evidence_subject(instantiated)->core);
		while (pg_nf_advance(concrete, i ? 1 : 64) == PG_NF_PENDING) assert(pg_nf_steps(concrete) < 100000);
		const struct pg_evidence *child = pg_prove_normalization_input(&typing, instantiated, pg_nf_certificate(concrete), 0);
		assert(child);
		if (i) {
			assert(pg_evidence_subject(child)->core == pg_evidence_subject(x_term)->core);
			assert(pg_evidence_context(child) == pg_evidence_context(x_term));
		} else {
			const struct pg_term *lambda = pg_nf_result(concrete);
			assert(lambda->kind == PG_LAMBDA && pg_evidence_subject(child)->core == lambda->as.lambda.body);
			assert(pg_evidence_context(child)->binder == lambda->as.lambda.binder);
			assert(pg_evidence_context(child)->parent == pg_evidence_context(instantiated));
		}
		reconstruct_derivation(&typing, child);
	}
	/* Right-unit fold exposes the computation even when no returned value
	 * can be known, as with a call through a free function parameter. */
	const struct pg_evidence *neutral_call = pg_prove_application(&typing, force_neutral, neutral_x);
	const struct pg_evidence *unit_fold = pg_prove_fold(&typing, neutral_call,
		pg_prove_projection(&typing, neutral_scope, identity_y));
	assert(unit_fold);
	const struct pg_evidence *unit_scope = pg_prove_context_extension(&typing, neutral_scope,
		pg_binder(graph), neutral_domain);
	const struct pg_evidence *delayed_fold = pg_prove_fold(&typing, neutral_call,
		pg_prove_projection(&typing, neutral_scope, redex_lambda));
	assert(delayed_fold);
	const struct pg_evidence *nested_fold = pg_prove_fold(&typing, delayed_fold,
		pg_prove_projection(&typing, neutral_scope, redex_lambda));
	const struct pg_evidence *triple_fold = pg_prove_fold(&typing, nested_fold,
		pg_prove_projection(&typing, neutral_scope, redex_lambda));
	const struct pg_evidence *unit_variable = pg_prove_variable(&typing, unit_scope, pg_evidence_context(unit_scope)->binder);
	const struct pg_evidence *unit_images[] = {pg_prove_projection(&typing, unit_scope, neutral_domain), unit_variable,
		pg_prove_projection(&typing, unit_scope, neutral)};
	const struct pg_evidence *unit_map = pg_prove_substitution(&typing, neutral_scope, unit_scope, 3, unit_images);
	const struct pg_evidence *unit_mapped_call = pg_prove_application(&typing,
		pg_prove_projection(&typing, unit_scope, force_neutral), unit_variable);
	const struct pg_evidence *unit_sources[] = {unit_fold, pg_prove_projection(&typing, unit_scope, unit_fold),
		delayed_fold, pg_prove_projection(&typing, unit_scope, delayed_fold), nested_fold,
		triple_fold, pg_prove_reindex(&typing, unit_map, delayed_fold),
		pg_prove_reindex(&typing, unit_map, triple_fold)};
	const struct pg_evidence *unit_inputs[] = {force_neutral, neutral_x};
	for (size_t side = 0; side < sizeof(unit_sources) / sizeof(*unit_sources); ++side) {
		assert(unit_sources[side]);
		struct pg_nf_job *unit_nf = pg_nf_request(&evaluation, &pg_pure_policy, pg_evidence_subject(unit_sources[side])->core);
		while (pg_nf_advance(unit_nf, 1) == PG_NF_PENDING) assert(pg_nf_steps(unit_nf) < 100000);
		assert(!!pg_reduction_head_congruence(pg_nf_certificate(unit_nf)) == (side < 2));
		assert(pg_nf_result(unit_nf) == pg_evidence_subject(side >= 6 ? unit_mapped_call : neutral_call)->core);
		const struct pg_evidence *unit_normal = pg_prove_normalization(&typing, unit_sources[side], pg_nf_certificate(unit_nf));
		for (size_t i = 0; i < 2; ++i) {
			struct pg_typed_query *query = pg_typed_input_request(&typing, unit_normal, i);
			uint64_t before = pg_typed_query_steps(query);
			pg_typed_query_advance(query, 0);
			assert(pg_typed_query_steps(query) == before);
			while (!pg_typed_query_advance(query, i ? 64 : 1)) assert(pg_typed_query_steps(query) < 10000);
			const struct pg_evidence *input = pg_typed_query_result(query);
			const struct pg_evidence *expected = side >= 6 && i == 1 ? unit_variable : unit_inputs[i];
			assert(input && pg_evidence_subject(input)->core == pg_evidence_subject(expected)->core);
			assert(pg_evidence_context(input) == pg_evidence_context(unit_normal));
			assert(pg_alpha_equal(pg_evidence_classifier(input), pg_evidence_classifier(expected)) == 1);
			reconstruct_derivation(&typing, input);
			before = pg_typed_query_steps(query);
			size_t proofs = typing.proofs.count, subjects = typing.occurrences.count;
			assert(pg_typed_input_request(&typing, unit_normal, i) == query);
			assert(pg_typed_query_advance(query, 64) == 1 && pg_typed_query_steps(query) == before);
			assert(typing.proofs.count == proofs && typing.occurrences.count == subjects);
		}
		assert(!pg_prove_normalization_input(&typing, unit_sources[side], pg_nf_certificate(unit_nf), 2));
	}
	/* A beta result may still be an eliminator: this continuation is not
	 * right unit, so the neutral Fold must remain, with its own two inputs. */
	const struct pg_evidence *constant_scope = pg_prove_context_extension(&typing, call_scope,
		pg_binder(graph), pg_prove_projection(&typing, call_scope, neutral_domain));
	const struct pg_evidence *constant_body = pg_prove_return(&typing,
		pg_prove_projection(&typing, constant_scope, call_argument));
	const struct pg_evidence *constant = pg_prove_lambda(&typing,
		pg_prove_pi(&typing, constant_scope, pg_prove_classifier(&typing, constant_scope, constant_body)), constant_body);
	const struct pg_evidence *stuck_fold = pg_prove_fold(&typing,
		pg_prove_projection(&typing, call_scope, neutral_call), constant);
	const struct pg_evidence *stuck_redex = pg_prove_application(&typing, pg_prove_lambda(&typing,
		pg_prove_pi(&typing, call_scope, pg_prove_classifier(&typing, call_scope, stuck_fold)), stuck_fold), neutral_x);
	const struct pg_evidence *stuck_sources[] = {stuck_redex, pg_prove_fold(&typing, stuck_fold, constant)};
	for (size_t side = 0; side < 2; ++side) {
		assert(stuck_sources[side]);
		struct pg_nf_job *stuck_nf = pg_nf_request(&evaluation, &pg_pure_policy, pg_evidence_subject(stuck_sources[side])->core);
		while (pg_nf_advance(stuck_nf, 1) == PG_NF_PENDING) assert(pg_nf_steps(stuck_nf) < 100000);
		const struct pg_term *stuck = pg_nf_result(stuck_nf);
		assert(stuck && stuck->kind == PG_APPLICATION && stuck->as.application.function->kind == PG_APPLICATION);
		assert(stuck->as.application.function->as.application.function == pg_reference(graph, &pg_fold_operation));
		const struct pg_term *stuck_inputs[] = {stuck->as.application.function->as.application.argument,
			stuck->as.application.argument};
		const struct pg_evidence *stuck_normal = pg_prove_normalization(&typing, stuck_sources[side], pg_nf_certificate(stuck_nf));
		for (size_t i = 0; i < 2; ++i) {
			struct pg_typed_query *query = pg_typed_input_request(&typing, stuck_normal, i);
			while (!pg_typed_query_advance(query, i ? 64 : 1)) assert(pg_typed_query_steps(query) < 10000);
			const struct pg_evidence *input = pg_typed_query_result(query);
			assert(input && pg_alpha_equal(pg_evidence_subject(input)->core, stuck_inputs[i]) == 1);
			assert(pg_evidence_context(input) == pg_evidence_context(stuck_sources[side]));
			reconstruct_derivation(&typing, input);
		}
	}
	const struct pg_object *z = pg_binder(graph);
	const struct pg_evidence *z_context = pg_prove_context_extension(&typing, x_context, z, a_in_x);
	const struct pg_evidence *a_in_z = pg_prove_variable(&typing, z_context, a);
	const struct pg_evidence *fa_in_z = pg_prove_return_type(&typing, a_in_z);
	const struct pg_evidence *pi_z = pg_prove_pi(&typing, z_context, fa_in_z);
	const struct pg_evidence *upi_z = pg_prove_thunk_type(&typing, pi_z);
	const struct pg_term *old_classifier = pg_evidence_classifier(quoted_function);
	const struct pg_term *new_classifier = pg_evidence_subject(upi_z)->core;
	assert(old_classifier != new_classifier);
	const struct pg_object *f = pg_binder(graph);
	const struct pg_evidence *f_context = pg_prove_context_extension(&typing, x_context, f, upi_z);
	const struct pg_evidence *f_body = pg_prove_projection(&typing, f_context, returned);
	const struct pg_evidence *f_pi = pg_prove_pi(&typing, f_context,
		pg_prove_projection(&typing, f_context, fa_in_x));
	const struct pg_evidence *ignore_function = pg_prove_lambda(&typing, f_pi, f_body);
	assert(pg_prove_application(&typing, ignore_function, quoted_function));
	assert(!pg_prove_application(&typing, ignore_function, delayed));
	assert(pg_prove_fold(&typing, pg_prove_return(&typing, quoted_function), ignore_function));
	assert(!pg_prove_fold(&typing, returned, ignore_function));
	assert(pg_evidence_classifier(quoted_function) == old_classifier);
	struct pg_whnf_work work;
	struct pg_conversion comparison;
	assert(pg_whnf_work_init(&work, graph) == 0);
	assert(pg_conversion_init(&comparison, &work, old_classifier, new_classifier) == 0);
	assert(!pg_conversion_certificate(&comparison));
	while (pg_conversion_advance(&comparison, 1) == PG_CONVERSION_PENDING)
		assert(!pg_conversion_certificate(&comparison));
	const struct pg_conversion_certificate *certificate = pg_conversion_certificate(&comparison);
	assert(certificate);
	pg_conversion_destroy(&comparison);
	pg_whnf_work_destroy(&work);
	const struct pg_evidence *converted = pg_prove_conversion(&typing, quoted_function, upi_z, certificate);
	assert(converted && pg_evidence_classifier(converted) == new_classifier);
	assert(pg_evidence_classifier(quoted_function) == old_classifier);
	assert(pg_evidence_subject(converted) != pg_evidence_subject(quoted_function));
	assert(pg_evidence_subject(converted)->core == pg_evidence_subject(quoted_function)->core);
	assert(pg_evidence_subject(converted)->classifier == new_classifier);
	assert(pg_evidence_subject(quoted_function)->classifier == old_classifier);
	assert(pg_evidence_subject(converted)->origin == pg_evidence_subject(quoted_function));
	assert(!pg_evidence_subject(converted)->operand_count);
	struct pg_occurrence_input *converted_input = pg_occurrence_input_request(&typing, pg_evidence_subject(converted), 0);
	while (pg_occurrence_input_advance(converted_input, 1) == PG_INPUT_PENDING) {}
	assert(pg_occurrence_input_result(converted_input) == pg_evidence_subject(quoted_function)->operands[0]);
	assert(pg_evidence_conversion(converted) == certificate);
	assert(pg_evidence_premise(converted, 0) == quoted_function);
	assert(pg_evidence_premise(converted, 1) == upi_z);
	assert(!pg_evidence_retained_premise_count(converted));
	const struct pg_evidence *alternate_quote = pg_prove_reindex(&typing,
		pg_prove_substitution_projection(&typing, x_context, x_context), quoted_function);
	assert(alternate_quote != quoted_function && pg_evidence_subject(alternate_quote) == pg_evidence_subject(quoted_function));
	const struct pg_evidence *selected_conversion = pg_prove_conversion(&typing, alternate_quote, upi_z, certificate);
	assert(selected_conversion != converted && pg_evidence_subject(selected_conversion) == pg_evidence_subject(converted));
	assert(pg_evidence_retained_premise_count(selected_conversion) == 1);
	assert(pg_evidence_premise(selected_conversion, 0) == alternate_quote);
	assert(pg_evidence_premise(selected_conversion, 1) == upi_z);
	assert(pg_evidence_conversion(selected_conversion) == certificate);
	reconstruct_derivation(&typing, selected_conversion);
	assert(pg_prove_conversion(&typing, quoted_function, upi_z, certificate) == converted);
	assert(!pg_prove_conversion(&typing, quoted_function, upi_z, NULL));
	assert(!pg_prove_conversion(&typing, x_term, upi_z, certificate));
	assert(!pg_prove_conversion(&typing, quoted_function, ufa, certificate));
	assert(!pg_prove_conversion(&typing, quoted_function, pi_z, certificate));
	assert(pg_prove_application(&typing, pg_prove_force(&typing, converted), x_term));
	/* Cancelling weakening must preserve a variable's converted classifier,
	 * including its exact typed origin; no extra identity map is needed. */
	const struct pg_object *converted_binder = pg_binder(graph);
	const struct pg_evidence *converted_scope = pg_prove_context_extension(&typing, x_context,
		converted_binder, pg_prove_classifier(&typing, x_context, quoted_function));
	const struct pg_evidence *converted_variable = pg_prove_conversion(&typing,
		pg_prove_variable(&typing, converted_scope, converted_binder),
		pg_prove_projection(&typing, converted_scope, upi_z), certificate);
	assert(converted_variable);
	const struct pg_evidence *outer_scope = pg_prove_context_extension(&typing, converted_scope,
		pg_binder(graph), pg_prove_projection(&typing, converted_scope, a_in_x));
	const struct pg_evidence *weakened_variable = pg_prove_projection(&typing, outer_scope, converted_variable);
	assert(weakened_variable);
	size_t unproject_nodes = typing.occurrences.count;
	assert(pg_occurrence_unproject(&typing, pg_evidence_subject(weakened_variable),
		pg_evidence_context(converted_scope)) == pg_evidence_subject(converted_variable));
	assert(typing.occurrences.count == unproject_nodes);
	assert(pg_whnf_work_init(&work, graph) == 0);
	assert(pg_conversion_init(&comparison, &work, pg_evidence_classifier(identity_y), pg_evidence_subject(pi_z)->core) == 0);
	while (pg_conversion_advance(&comparison, 1) == PG_CONVERSION_PENDING) {}
	const struct pg_evidence *converted_lambda = pg_prove_conversion(&typing, identity_y, pi_z,
		pg_conversion_certificate(&comparison));
	pg_conversion_destroy(&comparison);
	pg_whnf_work_destroy(&work);
	assert(converted_lambda && pg_evidence_subject(converted_lambda)->origin == pg_evidence_subject(identity_y));
	assert(pg_occurrence_scoped_input(pg_evidence_subject(converted_lambda), 0) == pg_evidence_subject(return_y));
	const struct pg_evidence *construction_map = NULL;
	size_t construction_proofs = typing.proofs.count, construction_subjects = typing.occurrences.count;
	for (size_t i = 0; i < 100; ++i)
		assert(pg_prove_construction_origin(&typing, converted_lambda, &construction_map) == identity_y);
	assert(!construction_map && typing.proofs.count == construction_proofs && typing.occurrences.count == construction_subjects);
	{
		/* Swap then duplicate is not duplicate then swap. Accumulating an
		 * outer projection must preserve that order and the dependent type A. */
		const struct pg_evidence *vx = pg_prove_variable(&typing, y_context, x);
		const struct pg_evidence *swap_images[] = {a_in_y, y_term, vx};
		const struct pg_evidence *duplicate_images[] = {a_in_y, vx, vx};
		const struct pg_evidence *swap = pg_prove_substitution(&typing, y_context, y_context, 3, swap_images);
		const struct pg_evidence *duplicate = pg_prove_substitution(&typing, y_context, y_context, 3, duplicate_images);
		const struct pg_evidence *scope = pg_prove_context_extension(&typing, y_context, pg_binder(graph), a_in_y);
		const struct pg_evidence *moved = pg_prove_projection(&typing, scope,
			pg_prove_reindex(&typing, duplicate, pg_prove_reindex(&typing, swap, return_y)));
		const struct pg_evidence *environment = NULL;
		assert(moved && pg_prove_construction_origin(&typing, moved, &environment) == return_y);
		assert(pg_evidence_context_map(environment)->source == pg_evidence_context(y_context));
		assert(pg_evidence_context_map(environment)->destination == pg_evidence_context(scope));
		const struct pg_evidence *image = pg_substitution_image(&typing, environment, y);
		assert(image && pg_evidence_subject(image)->core == pg_evidence_subject(vx)->core);
		assert(pg_evidence_classifier(image) == pg_evidence_subject(a_in_y)->core);
		const struct pg_evidence *rebuilt = pg_prove_reindex(&typing, environment, return_y);
		assert(rebuilt && pg_evidence_subject(rebuilt)->core == pg_evidence_subject(moved)->core);
		size_t proofs = typing.proofs.count, subjects = typing.occurrences.count;
		const struct pg_evidence *again = NULL;
		assert(pg_prove_construction_origin(&typing, moved, &again) == return_y && again == environment);
		assert(typing.proofs.count == proofs && typing.occurrences.count == subjects);
		const struct pg_evidence *parameter = pg_prove_context_extension(&typing, y_context, pg_binder(graph), a_in_y);
		const struct pg_evidence *constant_body = pg_prove_projection(&typing, parameter, return_y);
		const struct pg_evidence *constant = pg_prove_lambda(&typing,
			pg_prove_pi(&typing, parameter,
				pg_prove_classifier(&typing, parameter, constant_body)), constant_body);
		constant = pg_prove_projection(&typing, scope,
			pg_prove_reindex(&typing, duplicate, pg_prove_reindex(&typing, swap, constant)));
		struct pg_typed_query *queries[] = {
			pg_return_body_request(&typing, moved),
			pg_application_body_request(&typing, constant, pg_prove_projection(&typing, scope, y_term))
		};
		for (size_t i = 0; i < 2; ++i) {
			struct pg_typed_query *query = queries[i];
			while (!pg_typed_query_advance(query, i ? 64 : 1)) assert(pg_typed_query_steps(query) < 10000);
			const struct pg_evidence *result = pg_typed_query_result(query);
			const struct pg_evidence *expected = i ? pg_prove_return(&typing, image) : image;
			assert(result && pg_evidence_context(result) == pg_evidence_context(scope));
			assert(pg_evidence_subject(result)->core == pg_evidence_subject(expected)->core);
			assert(pg_evidence_classifier(result) == pg_evidence_classifier(expected));
			proofs = typing.proofs.count; subjects = typing.occurrences.count;
			uint64_t steps = pg_typed_query_steps(query);
			assert(pg_typed_query_advance(query, 64) == 1 && pg_typed_query_steps(query) == steps);
			assert(typing.proofs.count == proofs && typing.occurrences.count == subjects);
		}
	}
	reconstruct_derivation(&typing, converted_lambda);
	const struct pg_evidence *folded = pg_prove_fold(&typing, returned, identity_y);
	assert(folded && pg_evidence_classifier(folded) == pg_evidence_classifier(returned));
	assert(!pg_prove_fold(&typing, x_term, identity_y));
	assert(!pg_prove_fold(&typing, returned, quoted_function));
	assert(pg_evidence_subject(checked_normalize(&typing, &evaluation, folded))->core
		== pg_evidence_subject(returned)->core);
	const struct pg_evidence *reindexed_fold = pg_prove_fold(&typing, reduct, identity_y);
	const struct pg_evidence *reindexed_result = checked_normalize(&typing, &evaluation, reindexed_fold);
	assert(pg_evidence_premise(reindexed_result, 0) == reindexed_fold);
	assert(reindexed_result && pg_evidence_subject(reindexed_result)->core == pg_evidence_subject(returned)->core);
	const struct pg_evidence *weakened_delayed = pg_prove_projection(&typing, y_context, delayed);
	const struct pg_evidence *weakened_forced = pg_prove_force(&typing, weakened_delayed);
	const struct pg_evidence *weakened_return = pg_prove_projection(&typing, y_context, returned);
	const struct pg_evidence *weak_result = checked_normalize(&typing, &evaluation, weakened_forced);
	assert(pg_evidence_premise(weak_result, 0) == weakened_forced);
	assert(pg_evidence_subject(weak_result)->core == pg_evidence_subject(weakened_return)->core);
	assert(pg_evidence_classifier(weak_result) == pg_evidence_classifier(weakened_return));
	const struct pg_evidence *weakened_fold = pg_prove_fold(&typing, weakened_return, weakened_function);
	const struct pg_evidence *weakened_fold_result = checked_normalize(&typing, &evaluation, weakened_fold);
	assert(weakened_fold_result && pg_evidence_context(weakened_fold_result) == pg_evidence_context(y_context));
	assert(pg_evidence_subject(weakened_fold_result)->core == pg_evidence_subject(weakened_return)->core);
	const struct pg_evidence *reindexed_thunk = pg_prove_reindex(&typing, substitution,
		pg_prove_thunk(&typing, return_y));
	const struct pg_evidence *reindexed_force = pg_prove_force(&typing, reindexed_thunk);
	const struct pg_evidence *force_result = checked_normalize(&typing, &evaluation, reindexed_force);
	assert(pg_evidence_premise(force_result, 0) == reindexed_force);
	assert(pg_evidence_subject(force_result)->core == pg_evidence_subject(reduct)->core);
	assert(pg_evidence_classifier(force_result) == pg_evidence_classifier(reduct));
	const struct pg_evidence *exposed = pg_prove_return_value(&typing, reduct);
	assert(exposed && pg_evidence_subject(exposed)->core == pg_evidence_subject(x_term)->core);
	assert(pg_evidence_classifier(exposed) == pg_evidence_classifier(x_term));
	const struct pg_evidence *converted_force = pg_prove_force(&typing, converted);
	const struct pg_evidence *converted_code = checked_normalize(&typing, &evaluation, converted_force);
	assert(pg_evidence_premise(converted_code, 0) == converted_force);
	assert(pg_evidence_classifier(converted_code) == pg_evidence_subject(pi_z)->core);
	/* Beta reads typed construction, independently of the chosen receipt and
	 * of conversion, normalization or suspended-function wrappers. */
	const struct pg_evidence *function_variable = pg_prove_variable(&typing, f_context, f);
	const struct pg_evidence *apply_pi = pg_prove_pi(&typing, f_context,
		pg_prove_projection(&typing, f_context, pi_z));
	const struct pg_evidence *apply_function = pg_prove_lambda(&typing, apply_pi,
		pg_prove_force(&typing, function_variable));
	const struct pg_evidence *nested_application = pg_prove_application(&typing, apply_function, converted);
	const struct pg_evidence *identity_map = pg_prove_substitution_projection(&typing, x_context, x_context);
	const struct pg_evidence *fold_function = pg_prove_fold(&typing,
		pg_prove_return(&typing, converted), apply_function);
	assert(fold_function);
	/* Different callers share the callee's beta work and the Fold prefix,
	 * instead of evaluating them on private continuation stacks. */
	struct pg_typed_query *shared_beta = pg_application_body_request(&typing, apply_function, converted);
	struct pg_typed_query *shared_prefix = pg_return_body_request(&typing,
		pg_prove_return(&typing, converted));
	assert(shared_beta && shared_prefix);
	assert(!pg_typed_query_advance(shared_beta, 0) && !pg_typed_query_advance(shared_prefix, 0));
	const struct pg_evidence *beta_functions[] = {identity_y,
		pg_prove_reindex(&typing, identity_map, identity_y), converted_force,
		converted_code, pg_prove_thunk_computation(&typing, converted), nested_application,
		fold_function, checked_normalize(&typing, &evaluation, fold_function),
		pg_prove_force(&typing, pg_prove_thunk(&typing, fold_function))};
	const struct pg_evidence *beta_results[sizeof(beta_functions) / sizeof(*beta_functions)];
	for (size_t i = 0; i < sizeof(beta_functions) / sizeof(*beta_functions); ++i) {
		struct pg_typed_query *work = pg_application_body_request(&typing, beta_functions[i], x_term);
		assert(work && pg_application_body_request(&typing, beta_functions[i], x_term) == work);
		uint64_t steps = pg_typed_query_steps(work);
		int status = pg_typed_query_advance(work, 0);
		assert(pg_typed_query_steps(work) == steps);
		while (!status) {
			status = pg_typed_query_advance(work, i % 2 ? 64 : 1);
			assert(pg_typed_query_steps(work) <= steps + (i % 2 ? 64 : 1));
			steps = pg_typed_query_steps(work);
			assert(steps < 10000);
		}
		assert(status == 1);
		beta_results[i] = pg_typed_query_result(work);
		assert(pg_prove_application_body(&typing, beta_functions[i], x_term) == beta_results[i]);
		assert(pg_typed_query_steps(work) == steps);
		assert(beta_results[i]);
		assert(pg_evidence_context(beta_results[i]) == pg_evidence_context(x_term));
		assert(pg_alpha_equal(pg_evidence_subject(beta_results[i])->core, pg_evidence_subject(returned)->core) == 1);
		assert(pg_alpha_equal(pg_evidence_classifier(beta_results[i]), pg_evidence_classifier(returned)) == 1);
		reconstruct_derivation(&typing, beta_results[i]);
	}
	assert(pg_application_body_request(&typing, beta_functions[0], x_term) ==
		pg_application_body_request(&typing, beta_functions[1], x_term));
	assert(pg_typed_query_advance(shared_beta, 0) == 1 && pg_typed_query_result(shared_beta));
	assert(pg_typed_query_advance(shared_prefix, 0) == 1);
	assert(pg_typed_query_result(shared_prefix) == converted);
	uint64_t shared_beta_steps = pg_typed_query_steps(shared_beta);
	uint64_t shared_prefix_steps = pg_typed_query_steps(shared_prefix);
	assert(!pg_application_body_request(&typing, NULL, x_term));
	assert(!pg_application_body_request(&typing, identity_y, returned));
	assert(pg_typed_query_advance(NULL, 1) == -1);
	assert(!pg_typed_query_result(NULL) && !pg_typed_query_steps(NULL));
	assert(!pg_return_body_request(&typing, x_term));
	const struct pg_object *suspension = pg_binder(graph);
	const struct pg_evidence *suspension_scope = pg_prove_context_extension(&typing, x_context, suspension,
		pg_prove_classifier(&typing, x_context, delayed));
	const struct pg_evidence *suspension_map = pg_prove_substitution_pair(&typing, identity_map, suspension_scope, delayed);
	const struct pg_evidence *mapped_force = pg_prove_reindex(&typing, suspension_map,
		pg_prove_force(&typing, pg_prove_variable(&typing, suspension_scope, suspension)));
	assert(mapped_force);
	const struct pg_evidence *suspension_identity = pg_prove_abstract(&typing, x_context, suspension_scope,
		pg_prove_return(&typing, pg_prove_variable(&typing, suspension_scope, suspension)));
	const struct pg_evidence *returned_suspension = pg_prove_return_value(&typing, checked_normalize(&typing, &evaluation,
		pg_prove_application(&typing, suspension_identity, delayed)));
	assert(returned_suspension);
	assert(pg_evidence_subject(returned_suspension)->core == pg_evidence_subject(delayed)->core);
	assert(pg_evidence_classifier(returned_suspension) == pg_evidence_classifier(delayed));
	const struct pg_evidence *computed_force = pg_prove_force(&typing, returned_suspension);
	const struct pg_evidence *return_sources[] = {returned, app, folded, reindexed_fold, weakened_fold,
		forced, mapped_force, computed_force};
	for (size_t i = 0; i < sizeof(return_sources) / sizeof(*return_sources); ++i) {
		struct pg_typed_query *work = pg_return_body_request(&typing, return_sources[i]);
		assert(work && pg_return_body_request(&typing, return_sources[i]) == work);
		uint64_t steps = pg_typed_query_steps(work);
		pg_typed_query_advance(work, 0);
		assert(pg_typed_query_steps(work) == steps);
		while (!pg_typed_query_advance(work, i % 2 ? 64 : 1)) {
			assert(pg_typed_query_steps(work) <= steps + (i % 2 ? 64 : 1));
			steps = pg_typed_query_steps(work);
			assert(steps < 10000);
		}
		const struct pg_evidence *value = pg_typed_query_result(work);
		assert(value && pg_evidence_context(value) == pg_evidence_context(return_sources[i]));
		assert(pg_alpha_equal(pg_evidence_subject(value)->core, pg_evidence_subject(x_term)->core) == 1);
		steps = pg_typed_query_steps(work);
		assert(pg_typed_query_advance(work, 64) == 1 && pg_typed_query_steps(work) == steps);
	}
	const struct pg_evidence *projected_beta = pg_prove_application_body(&typing, weakened_function, y_term);
	assert(projected_beta && pg_evidence_subject(projected_beta)->core == pg_evidence_subject(return_y)->core);
	const struct pg_evidence *projected_fold = pg_prove_application_body(&typing,
		pg_prove_projection(&typing, y_context, fold_function), y_term);
	assert(projected_fold && pg_evidence_context(projected_fold) == pg_evidence_context(y_term));
	assert(pg_alpha_equal(pg_evidence_subject(projected_fold)->core, pg_evidence_subject(return_y)->core) == 1);
	assert(pg_typed_query_steps(shared_beta) == shared_beta_steps);
	assert(pg_typed_query_steps(shared_prefix) == shared_prefix_steps);
	for (size_t i = 0; i < sizeof(beta_functions) / sizeof(*beta_functions); ++i) {
		struct pg_nf_job *nf = pg_nf_request(&evaluation, &pg_pure_policy, pg_evidence_subject(beta_functions[i])->core);
		while (pg_nf_advance(nf, 64) == PG_NF_PENDING) assert(pg_nf_steps(nf) < 10000);
		const struct pg_term *lambda = pg_nf_result(nf);
		assert(lambda && lambda->kind == PG_LAMBDA);
		const struct pg_evidence *body = pg_prove_normalization_input(&typing, beta_functions[i], pg_nf_certificate(nf), 0);
		assert(body && pg_evidence_subject(body)->core == lambda->as.lambda.body);
		assert(pg_evidence_context(body)->parent == pg_evidence_context(beta_functions[i]));
		assert(pg_evidence_context(body)->binder == lambda->as.lambda.binder);
		reconstruct_derivation(&typing, body);
	}
	assert(!pg_prove_application_body(&typing, identity_y, a_in_x));
	assert(!pg_prove_application_body(&typing, identity_y, returned));
	size_t beta_terms = graph->terms.count, beta_proofs = typing.proofs.count;
	for (size_t i = 0; i < 100; ++i)
		for (size_t j = 0; j < sizeof(beta_functions) / sizeof(*beta_functions); ++j)
			assert(pg_prove_application_body(&typing, beta_functions[j], x_term) == beta_results[j]);
	assert(graph->terms.count == beta_terms && typing.proofs.count == beta_proofs);
	const struct pg_evidence *deep_function = identity_y;
	for (size_t i = 0; i < 10000; ++i) {
		deep_function = pg_prove_force(&typing, pg_prove_thunk(&typing, deep_function));
		assert(deep_function);
	}
	struct pg_typed_query *deep_body = pg_application_body_request(&typing, deep_function, x_term);
	assert(deep_body && !pg_typed_query_advance(deep_body, 0));
	assert(!pg_typed_query_steps(deep_body) && !pg_typed_query_result(deep_body));
	assert(!pg_typed_query_advance(deep_body, 1) && pg_typed_query_steps(deep_body) == 1);
	assert(pg_application_body_request(&typing, deep_function, x_term) == deep_body);
	while (!pg_typed_query_advance(deep_body, 64)) assert(pg_typed_query_steps(deep_body) < 100000);
	assert(pg_typed_query_result(deep_body) == beta_results[0]);
	uint64_t deep_steps = pg_typed_query_steps(deep_body);
	assert(deep_steps >= 20000);
	assert(pg_prove_application_body(&typing, deep_function, x_term) == beta_results[0]);
	assert(pg_typed_query_steps(deep_body) == deep_steps);
	size_t reduction_terms = graph->terms.count, reduction_proofs = typing.proofs.count;
	for (size_t i = 0; i < 100; ++i) {
		assert(checked_normalize(&typing, &evaluation, reindexed_force) == force_result);
		assert(checked_normalize(&typing, &evaluation, reindexed_fold) == reindexed_result);
		assert(checked_normalize(&typing, &evaluation, weakened_fold) == weakened_fold_result);
	}
	assert(graph->terms.count == reduction_terms && typing.proofs.count == reduction_proofs);
	const struct pg_evidence *fold_formation = pg_prove_classifier(&typing, x_context, folded);
	assert(fold_formation && pg_evidence_subject(fold_formation)->core == pg_evidence_classifier(folded));
	size_t fold_terms = graph->terms.count, fold_proofs = typing.proofs.count;
	for (size_t i = 0; i < 100; ++i) {
		assert(pg_prove_fold(&typing, returned, identity_y) == folded);
		assert(pg_prove_classifier(&typing, x_context, folded) == fold_formation);
	}
	assert(graph->terms.count == fold_terms && typing.proofs.count == fold_proofs);
	/* U eta holds for both returned computations and raw Pi computations. */
	const struct pg_evidence *computations[] = {returned, identity_y};
	for (size_t i = 0; i < 2; ++i) {
		const struct pg_evidence *quote = pg_prove_thunk(&typing, computations[i]);
		const struct pg_evidence *type = pg_prove_classifier(&typing, x_context, quote);
		const struct pg_object *u = pg_binder(graph);
		const struct pg_evidence *context = pg_prove_context_extension(&typing, x_context, u, type);
		const struct pg_evidence *value = pg_prove_variable(&typing, context, u);
		const struct pg_evidence *code = pg_prove_force(&typing, value);
		const struct pg_evidence *eta = pg_prove_thunk(&typing, code);
		const struct pg_evidence *normal = checked_normalize(&typing, &evaluation, eta);
		assert(normal && pg_evidence_subject(normal)->core == pg_evidence_subject(value)->core);
		assert(pg_evidence_classifier(normal) == pg_evidence_classifier(value));
		assert(pg_prove_classifier(&typing, context, normal));
		if (i) continue;
		const struct pg_evidence *unit = pg_prove_projection(&typing, context, identity_y);
		const struct pg_evidence *sequence = pg_prove_fold(&typing, code, unit);
		normal = checked_normalize(&typing, &evaluation, sequence);
		assert(pg_evidence_subject(normal)->core == pg_evidence_subject(code)->core);
		assert(pg_evidence_classifier(normal) == pg_evidence_classifier(code));
		eta = pg_prove_thunk(&typing, sequence);
		normal = checked_normalize(&typing, &evaluation, eta);
		assert(pg_evidence_subject(normal)->core == pg_evidence_subject(value)->core);
		assert(pg_evidence_classifier(normal) == pg_evidence_classifier(value));
	}
	pg_whnf_work_destroy(&evaluation);
	const struct pg_evidence *x_formation = pg_prove_classifier(&typing, x_context, x_term);
	assert(x_formation && pg_evidence_subject(x_formation)->core == pg_evidence_classifier(x_term));
	const struct pg_evidence *body_formation = pg_prove_classifier(&typing, x_context, returned);
	assert(body_formation && pg_evidence_subject(body_formation)->core == pg_evidence_classifier(returned));
	const struct pg_evidence *synth_pi = pg_prove_pi(&typing, x_context, body_formation);
	assert(synth_pi && pg_prove_lambda(&typing, synth_pi, returned));
	const struct pg_evidence *delayed_formation = pg_prove_classifier(&typing, x_context, delayed);
	assert(delayed_formation && pg_evidence_subject(delayed_formation)->core == pg_evidence_classifier(delayed));
	const struct pg_evidence *forced_formation = pg_prove_classifier(&typing, x_context, forced);
	assert(forced_formation && pg_evidence_subject(forced_formation)->core == pg_evidence_classifier(forced));
	assert(pg_prove_classifier(&typing, a_context, identity) == pi);
	assert(pg_prove_classifier(&typing, x_context, converted) == upi_z);
	const struct pg_evidence *projected_x = pg_prove_projection(&typing, y_context, x_term);
	assert(projected_x && pg_evidence_subject(projected_x)->core == pg_evidence_subject(x_term)->core);
	assert(pg_evidence_context(projected_x) == pg_evidence_context(y_context));
	assert(pg_evidence_premise(projected_x, 1) == x_term);
	assert(pg_prove_projection(&typing, y_context, x_term) == projected_x);
	assert(pg_prove_projection(&typing, x_context, x_term) == x_term);
	assert(!pg_prove_projection(&typing, a_context, x_term));
	assert(!pg_prove_projection(&typing, z_context, y_term));
	assert(!pg_prove_projection(&typing, x_context, a_context));
	/* Equal weakening results do not erase an explicitly supplied map recipe. */
	const struct pg_evidence *first_weakening = pg_prove_projection(&typing, x_context, identity);
	const struct pg_evidence *second_weakening = pg_prove_projection(&typing, y_context, first_weakening);
	const struct pg_evidence *direct_weakening = pg_prove_projection(&typing, y_context, identity);
	assert(second_weakening && direct_weakening && second_weakening != direct_weakening);
	assert(pg_evidence_subject(second_weakening)->core == pg_evidence_subject(direct_weakening)->core);
	assert(pg_evidence_classifier(second_weakening) == pg_evidence_classifier(direct_weakening));
	assert(pg_evidence_context(second_weakening) == pg_evidence_context(direct_weakening));
	assert(pg_evidence_premise(second_weakening, 1) == first_weakening);
	assert(pg_evidence_premise(direct_weakening, 1) == identity);
	reconstruct_derivation(&typing, second_weakening);
	reconstruct_derivation(&typing, direct_weakening);
	size_t shared_subjects = typing.occurrences.count, shared_proofs = typing.proofs.count;
	for (size_t i = 0; i < 32; ++i) {
		assert(pg_prove_projection(&typing, y_context, first_weakening) == second_weakening);
		assert(pg_prove_projection(&typing, y_context, identity) == direct_weakening);
	}
	assert(typing.occurrences.count == shared_subjects && typing.proofs.count == shared_proofs);
	/* A map with noncanonical typed images is not an erased weakening recipe. */
	const struct pg_context_map *plain_projection = pg_context_map_projection(&typing,
		pg_evidence_context(x_context), pg_evidence_context(y_context));
	const struct pg_occurrence *plain_image = plain_projection->images[0];
	const struct pg_occurrence *different_images[] = {
		pg_occurrence_derived(&typing, plain_image, plain_image->judgement, plain_image->core, plain_image->classifier),
		plain_projection->images[1]
	};
	const struct pg_context_map *different_projection = pg_context_map(&typing,
		plain_projection->source, plain_projection->destination, 2, different_images);
	const struct pg_occurrence *different_weakening = pg_occurrence_projection(&typing,
		different_projection, pg_evidence_subject(first_weakening));
	assert(different_weakening && different_weakening != pg_evidence_subject(direct_weakening));
	assert(different_weakening->origin == pg_evidence_subject(first_weakening));
	assert(different_weakening->map == different_projection);
	/* An explicitly supplied map recipe remains independently checkable. */
	const struct pg_evidence *explicit_context = pg_prove_context_extension(&typing,
		y_context, pg_binder(graph), a_in_y);
	const struct pg_context_map *explicit_map = pg_context_map_projection(&typing,
		pg_evidence_context(x_context), pg_evidence_context(explicit_context));
	const struct pg_occurrence *first_subject = pg_evidence_subject(first_weakening);
	const struct pg_occurrence *explicit_weakening = pg_occurrence_mapped(&typing,
		first_subject->judgement, first_subject->core, first_subject->classifier,
		first_subject->annotation, first_subject, explicit_map);
	assert(!pg_evidence_for_subject(&typing, explicit_weakening, NULL));
	const struct pg_evidence *explicit_proof = pg_prove_structural_subject(&typing, explicit_weakening);
	assert(explicit_proof && pg_evidence_subject(explicit_proof) == explicit_weakening);
	assert(pg_evidence_rule(explicit_proof) == PG_REINDEX);
	reconstruct_derivation(&typing, explicit_proof);
	const struct pg_evidence *projected_formation = pg_prove_classifier(&typing, y_context, projected_x);
	assert(projected_formation && pg_evidence_subject(projected_formation)->core == pg_evidence_classifier(projected_x));
	assert(!pg_prove_classifier(&typing, y_context, x_term));
	struct pg_eval application_machine;
	pg_eval_init(&application_machine, pg_evidence_subject(app)->core);
	assert(pg_eval_advance(&application_machine, 100) == PG_EVAL_WHNF);
	assert(pg_eval_readback(&application_machine, graph) == pg_evidence_subject(returned)->core);
	pg_eval_destroy(&application_machine);
	assert(!pg_prove_context_extension(&typing, x_context, y, x_term));
	assert(!pg_prove_context_extension(&typing, a_context, a, a_type));
	assert(!pg_prove_context_extension(&typing, a_context, x, u0));
	assert(!pg_prove_variable(&typing, empty, x));
	assert(!pg_prove_variable(&typing, x_term, x));
	assert(x_term == pg_prove_variable(&typing, x_context, x));
	const struct pg_evidence *a_context_high = pg_prove_context_extension(&typing, empty, a, u1);
	const struct pg_evidence *a_type_high = pg_prove_variable(&typing, a_context_high, a);
	assert(a_type_high && a_type_high != a_type);
	assert(pg_evidence_subject(a_type)->core == pg_evidence_subject(a_type_high)->core);
	assert(pg_evidence_subject(a_type) != pg_evidence_subject(a_type_high));
	assert(pg_evidence_classifier(a_type) != pg_evidence_classifier(a_type_high));
	for (uint64_t i = 2; i < 300; ++i) assert(pg_prove_universe(&typing, empty, i));
	assert(u0 == pg_prove_universe(&typing, empty, 0));
	const struct pg_evidence *u0_value = pg_prove_type_value(&typing, u0);
	assert(u0_value && pg_evidence_subject(u0_value) != pg_evidence_subject(u0));
	assert(pg_evidence_subject(u0_value)->core == pg_evidence_subject(u0)->core);
	assert(pg_evidence_subject(u0_value)->judgement == PG_JUDGEMENT_VALUE);
	const struct pg_evidence *u0_again = pg_prove_value_type(&typing, u0_value);
	assert(u0_again == u0);
	assert(pg_context_declared_input(&typing, a_context) == u0);
	const struct pg_evidence *records[] = {empty, u0, a_context, a_type, x_context,
		fa, ufa, pi, high_pi, x_term, returned, delayed, forced, identity,
		identity_y, app, converted, projected_x, projected_formation};
	for (size_t i = 0; i < sizeof(records) / sizeof(*records); ++i) {
		const struct pg_occurrence *subject = pg_evidence_subject(records[i]);
		if (subject) {
			assert(subject->judgement == pg_evidence_judgement(records[i]));
			assert(subject->classifier == pg_evidence_classifier(records[i]));
			assert(subject->context == pg_evidence_context(records[i]));
		}
		reconstruct_derivation(&typing, records[i]);
	}
	/* Phase checking owns only its immutable key and existing dependency.
	 * Zero private bytes must never be initialized as a different query. */
	size_t phases = 0;
	for (size_t i = 0; i < typing.typed_queries.capacity; ++i) {
		for (struct pg_index_entry *entry = typing.typed_queries.buckets[i]; entry; entry = entry->next) {
			struct pg_typed_query *query = (void *)entry;
			if (pg_typed_query_role(query)->size) continue;
			uint64_t steps = pg_typed_query_steps(query);
			int status = query->status;
			assert(pg_typed_query_advance(query, 0) == status);
			assert(pg_typed_query_steps(query) == steps);
			if (status != 1) continue;
			const struct pg_evidence *result = pg_typed_query_result(query);
			assert(result && pg_typed_query_advance(query, 1) == 1);
			assert(pg_typed_query_result(query) == result && pg_typed_query_steps(query) == steps);
			++phases;
		}
	}
	assert(phases);
	pg_typing_destroy(&typing);
	assert(pg_evidence_premise(mapped_universe, 0) == a_context);
	assert(pg_evidence_premise(mapped_universe, 1) == u0);
	assert(pg_evidence_premise(selected_projection, 1) == alternate_universe);
	assert(pg_evidence_premise(beta_result, 0) == app);
	assert(pg_evidence_premise(selected_normal, 0) == alternate_app);
	assert(pg_evidence_retained_premise_bytes(selected_normal) == sizeof(const struct pg_evidence *));
	assert(pg_evidence_premise(converted, 0) == quoted_function && pg_evidence_premise(converted, 1) == upi_z);
	assert(pg_evidence_premise(selected_conversion, 0) == alternate_quote);
	puts("evidence: checked contexts, stratified universes and occurrence-based variable derivations passed");
}

static void dependent_application_test(struct pg_graph *graph)
{
	struct pg_typing typing;
	assert(pg_typing_init(&typing, graph) == 0);
	const struct pg_evidence *empty = pg_prove_empty_context(&typing);
	const struct pg_evidence *u1 = pg_prove_universe(&typing, empty, 1);
	const struct pg_object *a = pg_binder(graph);
	const struct pg_evidence *a_context = pg_prove_context_extension(&typing, empty, a, u1);
	const struct pg_evidence *a_type = pg_prove_variable(&typing, a_context, a);
	const struct pg_evidence *fa = pg_prove_return_type(&typing, a_type);
	/* A : U1 |- F A computation type. No runtime result is guessed. */
	const struct pg_evidence *pi = pg_prove_pi(&typing, a_context, fa);
	assert(pi);
	/* Independent readback can rename a binder in both its body and the
	 * body's dependent classifier. Pi and Lambda use one scope action. */
	const struct pg_object *inner_x = pg_binder(graph);
	const struct pg_evidence *xc = pg_prove_context_extension(&typing, a_context, inner_x, a_type);
	const struct pg_evidence *inner = pg_prove_abstract(&typing, a_context, xc,
		pg_prove_return(&typing, pg_prove_variable(&typing, xc, inner_x)));
	const struct pg_evidence *outer = pg_prove_abstract(&typing, empty, a_context, inner);
	/* Telescope application uses accepted domains, never allocation annotations. */
	const struct pg_term *allocation = pg_pi(graph, pg_universe(graph, 99), a,
		pg_pi(graph, pg_universe(graph, 98), inner_x, pg_universe(graph, 97)));
	struct pg_call_telescope telescope;
	assert(!pg_prove_call_telescope(&typing, empty, outer, allocation, &telescope));
	assert(pg_evidence_context(telescope.context) == pg_evidence_context(xc));
	struct pg_call_telescope retained = telescope;
	const struct pg_evidence *first_call = pg_prove_application(&typing,
		pg_prove_projection(&typing, a_context, outer), a_type);
	const struct pg_evidence *expected_call = pg_prove_application(&typing,
		pg_prove_projection(&typing, xc, first_call), pg_prove_variable(&typing, xc, inner_x));
	assert(pg_evidence_subject(telescope.call)->core == pg_evidence_subject(expected_call)->core);
	assert(pg_evidence_subject(telescope.classifier)->core == pg_evidence_classifier(expected_call));
	assert(pg_evidence_subject(telescope.classifier)->core == pg_return_type(graph, pg_reference(graph, a)));
	reconstruct_derivation(&typing, telescope.call);
	size_t telescope_proofs = typing.proofs.count, telescope_occurrences = typing.occurrences.count;
	for (size_t i = 0; i < 100; ++i) {
		assert(!pg_prove_call_telescope(&typing, empty, outer, allocation, &telescope));
		assert(telescope.call == retained.call && telescope.context == retained.context &&
			telescope.classifier == retained.classifier);
	}
	assert(typing.proofs.count == telescope_proofs && typing.occurrences.count == telescope_occurrences);
	struct pg_call_telescope fresh;
	assert(!pg_prove_call_telescope(&typing, empty, outer, NULL, &fresh));
	const struct pg_context *fresh_scope = pg_evidence_context(fresh.context);
	assert(fresh_scope->binder != inner_x && fresh_scope->parent->binder != a);
	assert(fresh_scope->declared_type == pg_reference(graph, fresh_scope->parent->binder));
	assert(pg_evidence_subject(fresh.classifier)->core == pg_return_type(graph,
		pg_reference(graph, fresh_scope->parent->binder)));
	reconstruct_derivation(&typing, fresh.call);
	/* No Pi leaves the computation alone; failure does not publish half a view. */
	assert(!pg_prove_call_telescope(&typing, xc, expected_call, NULL, &telescope));
	assert(telescope.call == expected_call && telescope.context == xc);
	assert(pg_prove_call_telescope(&typing, empty, outer, pg_universe(graph, 0), &telescope));
	assert(pg_prove_call_telescope(&typing, a_context, outer, allocation, &telescope));
	assert(pg_prove_call_telescope(&typing, empty, u1, allocation, &telescope));
	assert(pg_prove_call_telescope(&typing, empty, outer, allocation, NULL));
	assert(pg_prove_call_telescope(NULL, empty, outer, allocation, &telescope));
	assert(telescope.call == expected_call && telescope.context == xc);
	const struct pg_evidence *sources[] = {pi, outer,
		pg_prove_force(&typing, pg_prove_thunk(&typing, outer))};
	struct pg_whnf_work normalization;
	assert(!pg_whnf_work_init(&normalization, graph));
	for (size_t i = 0; i < 3; ++i) {
		const struct pg_object *renamed = pg_binder(graph);
		const struct pg_binding_value binding = {a, pg_reference(graph, renamed)};
		const struct pg_evidence *original_child = i ? inner : fa;
		const struct pg_term *body = pg_substitution_compute(&typing.substitutions,
			pg_evidence_subject(original_child)->core, 1, (struct pg_binding_inputs){.owner = &binding});
		const struct pg_term *alpha = i ? pg_lambda(graph, renamed, body)
			: pg_pi(graph, pg_evidence_subject(u1)->core, renamed, body);
		if (i == 2) alpha = pg_application(graph, pg_reference(graph, &pg_force_operation),
			pg_application(graph, pg_reference(graph, &pg_thunk_operation), alpha));
		const struct pg_reduction_certificate *unchanged = pg_reduction_identity(graph, &pg_pure_policy, alpha);
		const struct pg_evidence *renamed_source = pg_prove_normalization(&typing, sources[i], unchanged);
		assert(renamed_source && pg_evidence_subject(renamed_source)->core == alpha);
		assert(pg_evidence_classifier(renamed_source) == pg_evidence_classifier(sources[i]));
		assert(!pg_reduction_phases(unchanged) && !pg_reduction_normality(unchanged));
		reconstruct_derivation(&typing, renamed_source);
		assert(!pg_prove_normalization(&typing, sources[i],
			pg_reduction_identity(graph, &pg_pure_policy, pg_reference(graph, pg_binder(graph)))));
		assert(!pg_prove_normalization(&typing, sources[i], pg_reduction_identity(graph, &pg_beta_policy, alpha)));
		struct pg_nf_job *nf = pg_nf_request(&normalization, &pg_pure_policy, alpha);
		while (pg_nf_advance(nf, 1) == PG_NF_PENDING) assert(pg_nf_steps(nf) < 10000);
		const struct pg_evidence *normal = pg_prove_normalization(&typing, sources[i], pg_nf_certificate(nf));
		assert(normal);
		const struct pg_evidence *prefix = pg_prove_substitution_projection(&typing, empty, empty);
		struct pg_typed_query *lift = pg_substitution_lift_request(&typing, prefix, a_context, renamed);
		assert(lift && !pg_typed_query_advance(lift, 0) && !pg_typed_query_steps(lift));
		struct pg_typed_query *query = pg_typed_input_request(&typing, normal, i ? 0 : 1);
		assert(!pg_typed_query_advance(query, 0) && !pg_typed_query_steps(query));
		uint64_t chunk = i == 1 ? 64 : 1;
		int status;
		do {
			uint64_t before = pg_typed_query_steps(lift);
			status = pg_typed_query_advance(query, chunk);
			assert(pg_typed_query_steps(lift) - before <= chunk);
			assert(pg_typed_query_steps(query) < 10000);
		} while (!status);
		assert(status == 1 && pg_typed_query_steps(lift) && pg_typed_query_result(lift));
		const struct pg_evidence *child = pg_typed_query_result(query);
		assert(child && pg_evidence_context(child)->parent == pg_evidence_context(empty));
		assert(pg_evidence_context(child)->binder == renamed && pg_evidence_subject(child)->core == body);
		const struct pg_term *classifier = pg_substitution_compute(&typing.substitutions,
			pg_evidence_classifier(original_child), 1, (struct pg_binding_inputs){.owner = &binding});
		assert(pg_evidence_classifier(child) == classifier);
		uint64_t steps = pg_typed_query_steps(lift);
		size_t proofs = typing.proofs.count, queries = typing.typed_queries.count;
		assert(pg_typed_query_advance(query, 64) == 1);
		assert(pg_typed_input_request(&typing, normal, i ? 0 : 1) == query);
		assert(pg_prove_substitution_lift(&typing, prefix, a_context, renamed) == pg_typed_query_result(lift));
		assert(pg_typed_query_steps(lift) == steps && typing.proofs.count == proofs && typing.typed_queries.count == queries);
		reconstruct_derivation(&typing, child);
	}
	pg_whnf_work_destroy(&normalization);
	assert(!pg_prove_type_value(&typing, pi));
	assert(!pg_prove_type_value(&typing, fa));
	const struct pg_evidence *upi = pg_prove_thunk_type(&typing, pi);
	assert(pg_prove_type_value(&typing, upi));
	/* Pi's Universe bound can exceed that of its constant body. F/U
	 * inversion preserves the body's construction across that boundary. */
	const struct pg_evidence *closed = pg_prove_return_type(&typing, upi);
	const struct pg_evidence *u3 = pg_prove_universe(&typing, empty, 3);
	const struct pg_evidence *unused = pg_prove_context_extension(&typing, empty, pg_binder(graph), u3);
	const struct pg_evidence *wide = pg_prove_pi(&typing, unused,
		pg_prove_projection(&typing, unused, closed));
	const struct pg_evidence *constant_body = pg_prove_pi_constant_codomain(&typing, wide);
	const struct pg_evidence *exposed_upi = pg_prove_return_content(&typing, constant_body);
	const struct pg_evidence *exposed_pi = pg_prove_thunk_content(&typing, exposed_upi);
	assert(exposed_pi && pg_evidence_classifier(exposed_pi) == pg_evidence_classifier(wide));
	assert(pg_evidence_subject(constant_body)->origin == pg_evidence_subject(wide));
	assert(pg_evidence_subject(exposed_upi)->origin == pg_evidence_subject(constant_body));
	assert(!pg_evidence_subject(exposed_upi)->operand_count);
	assert(pg_evidence_subject(exposed_pi)->origin == pg_evidence_subject(exposed_upi));
	assert(pg_evidence_subject(exposed_pi)->selection == 1);
	const struct pg_evidence *exposed_domain = pg_prove_pi_domain(&typing, exposed_pi);
	assert(exposed_domain && pg_evidence_subject(exposed_domain) == pg_evidence_subject(u1));
	assert(exposed_domain == u1);
	/* A raw Context does not select its declaration's Universe bound. Keep
	 * the supplied formation when constructing Pi, not the first receipt. */
	const struct pg_object *shared_binder = pg_binder(graph);
	const struct pg_evidence *narrow_scope = pg_prove_context_extension(&typing, empty, shared_binder, upi);
	const struct pg_evidence *wide_scope = pg_prove_context_extension(&typing, empty, shared_binder, exposed_upi);
	assert(narrow_scope && wide_scope && narrow_scope != wide_scope);
	assert(pg_evidence_context(narrow_scope) == pg_evidence_context(wide_scope));
	assert(pg_evidence_subject(upi)->core == pg_evidence_subject(exposed_upi)->core);
	assert(pg_evidence_classifier(upi) != pg_evidence_classifier(exposed_upi));
	const struct pg_evidence *small_result = pg_prove_return_type(&typing,
		pg_prove_universe(&typing, narrow_scope, 0));
	const struct pg_evidence *narrow_pi = pg_prove_pi(&typing, narrow_scope, small_result);
	const struct pg_evidence *wide_pi = pg_prove_pi(&typing, wide_scope, small_result);
	assert(narrow_pi && wide_pi);
	assert(pg_evidence_subject(narrow_pi)->core == pg_evidence_subject(wide_pi)->core);
	assert(pg_evidence_classifier(narrow_pi) != pg_evidence_classifier(wide_pi));
	assert(pg_evidence_subject(narrow_pi)->operands[0] == pg_evidence_subject(upi));
	assert(pg_evidence_subject(wide_pi)->operands[0] == pg_evidence_subject(exposed_upi));
	reconstruct_derivation(&typing, exposed_pi);
	reconstruct_derivation(&typing, exposed_domain);
	size_t input_count = typing.occurrences.count, proof_count = typing.proofs.count;
	for (size_t i = 0; i < 100; ++i) {
		assert(pg_prove_return_content(&typing, constant_body) == exposed_upi);
		assert(pg_prove_thunk_content(&typing, exposed_upi) == exposed_pi);
		assert(pg_prove_pi_domain(&typing, exposed_pi) == exposed_domain);
	}
	assert(typing.occurrences.count == input_count && typing.proofs.count == proof_count);
	/* Selecting a mapped open codomain borrows the same checked lift. */
	const struct pg_evidence *local_scope = pg_prove_context_extension(&typing, unused, a,
		pg_prove_universe(&typing, unused, 1));
	const struct pg_evidence *local_pi = pg_prove_pi(&typing, local_scope,
		pg_prove_return_type(&typing, pg_prove_variable(&typing, local_scope, a)));
	const struct pg_evidence *selected_base = pg_prove_pi(&typing, unused, local_pi);
	const struct pg_evidence *selected_pi = pg_prove_pi_constant_codomain(&typing,
		pg_prove_projection(&typing, unused, selected_base));
	assert(selected_pi && pg_evidence_subject(selected_pi)->selection);
	const struct pg_term *selected_domain, *selected_body;
	const struct pg_object *selected_binder;
	assert(selected_pi && pg_pi_view(pg_evidence_subject(selected_pi)->core,
		&selected_domain, &selected_binder, &selected_body));
	const struct pg_evidence *selected_prefix = pg_prove_substitution_projection(&typing, empty, unused);
	const struct pg_evidence *selected_scope = pg_prove_context_extension(&typing, empty, a,
		pg_prove_pi_domain(&typing, pg_prove_pi_constant_codomain(&typing, selected_base)));
	assert(selected_scope && pg_evidence_context(selected_scope) == pg_evidence_context(a_context));
	struct pg_typed_query *selected_lift = pg_substitution_lift_request(&typing,
		selected_prefix, selected_scope, selected_binder);
	struct pg_typed_query *selected_query = pg_typed_input_request(&typing, selected_pi, 1);
	assert(selected_lift && selected_query && !pg_typed_query_advance(selected_query, 0));
	int selected_status;
	do {
		uint64_t before = pg_typed_query_steps(selected_lift);
		selected_status = pg_typed_query_advance(selected_query, 1);
		assert(pg_typed_query_steps(selected_lift) - before <= 1);
		assert(pg_typed_query_steps(selected_query) < 10000);
	} while (!selected_status);
	const struct pg_evidence *selected_child = pg_typed_query_result(selected_query);
	assert(selected_status == 1 && selected_child && pg_typed_query_result(selected_lift));
	assert(pg_typed_query_steps(selected_lift));
	assert(pg_evidence_context(selected_child)->binder == selected_binder);
	assert(pg_evidence_context(selected_child)->parent == pg_evidence_context(unused));
	assert(pg_evidence_subject(selected_child)->core == selected_body);
	input_count = typing.occurrences.count; proof_count = typing.proofs.count;
	uint64_t selected_steps = pg_typed_query_steps(selected_lift);
	assert(pg_typed_query_advance(selected_query, 64) == 1);
	assert(pg_typed_query_steps(selected_lift) == selected_steps);
	assert(typing.occurrences.count == input_count && typing.proofs.count == proof_count);
	/* An occupied binder needs one fresh allocation, retained across pauses. */
	selected_pi = pg_prove_pi_constant_codomain(&typing,
		pg_prove_projection(&typing, a_context, selected_base));
	assert(selected_pi && pg_pi_view(pg_evidence_subject(selected_pi)->core,
		&selected_domain, &selected_binder, &selected_body));
	selected_query = pg_typed_input_request(&typing, selected_pi, 1);
	while (!pg_typed_query_advance(selected_query, 1))
		assert(pg_typed_query_steps(selected_query) < 10000);
	selected_child = pg_typed_query_result(selected_query);
	assert(selected_child && pg_evidence_context(selected_child)->binder != a);
	assert(pg_evidence_context(selected_child)->parent == pg_evidence_context(a_context));
	assert(pg_alpha_equal(pg_lambda(graph, pg_evidence_context(selected_child)->binder,
		pg_evidence_subject(selected_child)->core), pg_lambda(graph, selected_binder, selected_body)) == 1);
	const struct pg_object *f = pg_binder(graph);
	const struct pg_evidence *f_context = pg_prove_context_extension(&typing, empty, f, upi);
	const struct pg_evidence *function = pg_prove_force(&typing, pg_prove_variable(&typing, f_context, f));
	const struct pg_evidence *u0 = pg_prove_universe(&typing, f_context, 0);
	const struct pg_evidence *argument = pg_prove_type_value(&typing, u0);
	assert(argument && pg_evidence_judgement(argument) == PG_JUDGEMENT_VALUE);
	assert(pg_prove_type_value(&typing, u0) == argument);
	const struct pg_evidence *app = pg_prove_application(&typing, function, argument);
	assert(app);
	assert(pg_evidence_classifier(app) == pg_return_type(graph, pg_universe(graph, 0)));
	assert(pg_evidence_subject(app)->operands[1] == pg_evidence_subject(argument));
	assert(!pg_prove_pi_constant_codomain(&typing, pi));
	assert(!pg_pi_constant_codomain(pg_evidence_subject(pi)->core));
	assert(!pg_pi_constant_codomain(NULL));
	assert(!pg_pi_constant_codomain(pg_universe(graph, 0)));
	const struct pg_term *constant = pg_return_type(graph, pg_universe(graph, 0));
	assert(pg_pi_constant_codomain(pg_pi(graph, pg_universe(graph, 1), a, constant)) == constant);
	/* A beta-redex that discards its argument is still structurally dependent. */
	const struct pg_term *redex = pg_application(graph, pg_lambda(graph, pg_binder(graph), constant), pg_reference(graph, a));
	assert(!pg_pi_constant_codomain(pg_pi(graph, pg_universe(graph, 1), a, redex)));
	assert(!pg_prove_fold(&typing, pg_prove_return(&typing, argument), function));
	const struct pg_operation_declaration *dependent_response = pg_operation_declaration(&typing, u1, u1);
	assert(dependent_response && !pg_prove_request(&typing, dependent_response, argument, function));
	const struct pg_evidence *app_formation = pg_prove_classifier(&typing, f_context, app);
	assert(app_formation && pg_evidence_subject(app_formation)->core == pg_evidence_classifier(app));
	assert(!pg_prove_application(&typing, function, u0));
	/* Open value arguments stay symbolic: the output is F B, not F U0. */
	const struct pg_evidence *u1_in_f = pg_prove_universe(&typing, f_context, 1);
	const struct pg_object *b = pg_binder(graph);
	const struct pg_evidence *b_context = pg_prove_context_extension(&typing, f_context, b, u1_in_f);
	const struct pg_evidence *open_function = pg_prove_force(&typing, pg_prove_variable(&typing, b_context, f));
	const struct pg_evidence *b_value = pg_prove_variable(&typing, b_context, b);
	const struct pg_evidence *open_app = pg_prove_application(&typing, open_function, b_value);
	assert(open_app);
	assert(pg_evidence_classifier(open_app) == pg_return_type(graph, pg_reference(graph, b)));
	const struct pg_evidence *open_formation = pg_prove_classifier(&typing, b_context, open_app);
	assert(open_formation && pg_evidence_subject(open_formation)->core == pg_evidence_classifier(open_app));
	/* A returning function leaves binders in the substituted classifier. */
	const struct pg_object *x = pg_binder(graph), *g = pg_binder(graph);
	const struct pg_evidence *x_context = pg_prove_context_extension(&typing, a_context, x, a_type);
	const struct pg_evidence *inner_fa = pg_prove_return_type(&typing, pg_prove_variable(&typing, x_context, a));
	const struct pg_evidence *inner_pi = pg_prove_pi(&typing, x_context, inner_fa);
	const struct pg_evidence *outer_pi = pg_prove_pi(&typing, a_context, inner_pi);
	const struct pg_evidence *g_context = pg_prove_context_extension(&typing, empty, g,
		pg_prove_thunk_type(&typing, outer_pi));
	const struct pg_evidence *g_term = pg_prove_force(&typing, pg_prove_variable(&typing, g_context, g));
	const struct pg_evidence *g_argument = pg_prove_type_value(&typing, pg_prove_universe(&typing, g_context, 0));
	struct pg_binding_value image = {a, pg_evidence_subject(g_argument)->core};
	struct pg_substitution *prepared = pg_substitution_request(&typing.substitutions,
		pg_evidence_subject(inner_pi)->core, 1, (struct pg_binding_inputs){.owner = &image});
	assert(prepared && pg_substitution_advance(prepared, 1) == PG_SUBSTITUTION_PENDING);
	const struct pg_evidence *g_app = pg_prove_application(&typing, g_term, g_argument);
	assert(pg_substitution_status(prepared) == PG_SUBSTITUTION_DONE);
	assert(pg_evidence_classifier(g_app) == pg_substitution_result(prepared));
	uint64_t substituted_steps = pg_substitution_steps(prepared);
	assert(pg_substitution_request(&typing.substitutions, pg_evidence_subject(inner_pi)->core, 1, (struct pg_binding_inputs){.owner = &image}) == prepared);
	assert(pg_substitution_advance(prepared, 100) == PG_SUBSTITUTION_DONE);
	assert(pg_substitution_steps(prepared) == substituted_steps);
	const struct pg_evidence *g_formation = pg_prove_classifier(&typing, g_context, g_app);
	assert(g_app && g_formation);
	size_t terms = graph->terms.count, proofs = typing.proofs.count;
	for (size_t i = 0; i < 100; ++i) {
		assert(pg_prove_application(&typing, g_term, g_argument) == g_app);
		assert(pg_prove_classifier(&typing, g_context, g_app) == g_formation);
	}
	assert(graph->terms.count == terms && typing.proofs.count == proofs);
	pg_typing_destroy(&typing);
	puts("dependent application: concrete and open type arguments substitute without executing computations");
}

static void weakening_inputs(struct pg_graph *graph)
{
	struct pg_typing typing;
	assert(!pg_typing_init(&typing, graph));
	const struct pg_term *u = pg_universe(graph, 1), *other = pg_universe(graph, 2);
	const struct pg_object *binder = pg_binder(graph);
	const struct pg_context *source = pg_context_bind(&typing, NULL, binder, u, PG_JUDGEMENT_VALUE);
	for (size_t i = 0; i < 32; ++i)
		source = pg_context_bind(&typing, source, pg_binder(graph), u, PG_JUDGEMENT_VALUE);
	const struct pg_context *destination = pg_context_bind(&typing, source, pg_binder(graph), u, PG_JUDGEMENT_VALUE);
	const struct pg_term *reference = pg_reference(graph, binder);
	const struct pg_occurrence *value = pg_occurrence(&typing, PG_JUDGEMENT_VALUE, source, reference, u, u, 0, NULL);
	size_t maps = typing.context_maps.count, occurrences = typing.occurrences.count;
	const struct pg_occurrence *weakened = pg_occurrence_weaken(&typing, destination, value);
	assert(weakened && weakened->context == destination && weakened->core == reference && !weakened->annotation);
	assert(typing.context_maps.count == maps && typing.occurrences.count == occurrences + 1);
	assert(!pg_occurrence_weaken(&typing, NULL, value) && !pg_occurrence_weaken(&typing, destination, NULL));
	const struct pg_context_map *map = pg_context_map_projection(&typing, source, destination);
	assert(pg_occurrence_projection(&typing, map, value) == weakened);
	const struct pg_occurrence *inputs[] = {
		value,
		pg_occurrence(&typing, PG_JUDGEMENT_VALUE, source, reference, other, NULL, 0, NULL),
		pg_occurrence(&typing, PG_JUDGEMENT_VALUE_TYPE, source, reference, u, NULL, 0, NULL),
		pg_occurrence(&typing, PG_JUDGEMENT_COMPUTATION, source, pg_lambda(graph, pg_binder(graph), reference), u, NULL, 0, NULL)
	};
	for (size_t i = 0; i < sizeof(inputs) / sizeof(*inputs); ++i) {
		assert(pg_occurrence_weaken(&typing, destination, inputs[i]) == pg_occurrence_projection(&typing, map, inputs[i]));
		const struct pg_context_map *identity = pg_context_map_projection(&typing, source, source);
		assert(pg_occurrence_weaken(&typing, source, inputs[i]) == pg_occurrence_projection(&typing, identity, inputs[i]));
	}
	/* Raw duplicate declarations must not change which map image is selected. */
	const struct pg_context *duplicate = pg_context_bind(&typing, source, binder, other, PG_JUDGEMENT_VALUE);
	const struct pg_context *outer = pg_context_bind(&typing, duplicate, pg_binder(graph), u, PG_JUDGEMENT_VALUE);
	const struct pg_context_map *duplicate_map = pg_context_map_projection(&typing, duplicate, outer);
	for (size_t i = 0; i < 2; ++i) {
		const struct pg_occurrence *input = pg_occurrence(&typing, PG_JUDGEMENT_VALUE, duplicate, reference, i ? other : u, NULL, 0, NULL);
		assert(pg_occurrence_weaken(&typing, outer, input) == pg_occurrence_projection(&typing, duplicate_map, input));
	}
	assert(!typing.proofs.count);
	pg_typing_destroy(&typing);
}

static void typed_substitution_test(struct pg_graph *graph)
{
	struct pg_typing typing;
	assert(pg_typing_init(&typing, graph) == 0);
	const struct pg_evidence *empty = pg_prove_empty_context(&typing);
	const struct pg_evidence *universe = pg_prove_universe(&typing, empty, 1);
	const struct pg_object *a = pg_binder(graph), *x = pg_binder(graph);
	const struct pg_object *b = pg_binder(graph), *y = pg_binder(graph);
	const struct pg_evidence *a_scope = pg_prove_context_extension(&typing, empty, a, universe);
	const struct pg_evidence *b_scope = pg_prove_context_extension(&typing, empty, b, universe);
	const struct pg_evidence *a_type = pg_prove_variable(&typing, a_scope, a);
	const struct pg_evidence *b_type = pg_prove_variable(&typing, b_scope, b);
	const struct pg_evidence *source = pg_prove_context_extension(&typing, a_scope, x, a_type);
	const struct pg_evidence *destination = pg_prove_context_extension(&typing, b_scope, y, b_type);
	const struct pg_evidence *source_x = pg_prove_variable(&typing, source, x);
	const struct pg_evidence *destination_b = pg_prove_variable(&typing, destination, b);
	const struct pg_evidence *destination_y = pg_prove_variable(&typing, destination, y);
	/* A structural map may first be certified with a projected variable as
	 * its image. Nominal lookup must not chase that receipt back into itself. */
	const struct pg_evidence *projected_a = pg_prove_projection(&typing, source, a_type);
	const struct pg_evidence *projected_image_map = pg_prove_substitution(&typing, a_scope, source, 1, &projected_a);
	assert(projected_image_map && pg_prove_context_map(&typing, pg_evidence_context_map(projected_image_map)) == projected_image_map);
	const struct pg_evidence *unknown_type = pg_prove_value_type(&typing, projected_a);
	struct pg_typed_query *nominal = pg_inductive_request(&typing, unknown_type);
	assert(nominal && !pg_typed_query_advance(nominal, 0));
	int nominal_status = 0;
	for (size_t i = 0; i < 16 && !nominal_status; ++i)
		nominal_status = pg_typed_query_advance(nominal, 1);
	assert(nominal_status < 0 && !pg_inductive_query_result(nominal));
	uint64_t nominal_steps = pg_typed_query_steps(nominal);
	for (size_t budget = 1; budget <= 64; budget *= 64) {
		assert(pg_inductive_request(&typing, unknown_type) == nominal);
		assert(pg_typed_query_advance(nominal, budget) < 0);
		assert(pg_typed_query_steps(nominal) == nominal_steps);
	}
	const struct pg_evidence *images[] = {destination_b, destination_y};
	const struct pg_evidence *sigma = pg_prove_substitution(&typing, source, destination, 2, images);
	assert(sigma && pg_evidence_judgement(sigma) == PG_JUDGEMENT_SUBSTITUTION);
	assert(pg_prove_substitution(&typing, source, destination, 2, images) == sigma);
	assert(!pg_prove_substitution(NULL, source, destination, 2, images));
	size_t correspondence_proofs = typing.proofs.count;
	assert(pg_prove_telescope_correspondence(&typing, source, destination) == sigma);
	assert(typing.proofs.count == correspondence_proofs);
	assert(!pg_prove_telescope_correspondence(&typing, source, b_scope));
	assert(!pg_prove_telescope_correspondence(&typing, NULL, destination));
	assert(!pg_prove_telescope_correspondence(&typing, source, destination_y));
	const struct pg_evidence *wrong_field = pg_prove_context_extension(&typing,
		b_scope, y, pg_prove_projection(&typing, b_scope, universe));
	assert(wrong_field && !pg_prove_telescope_correspondence(&typing, source, wrong_field));
	const struct pg_context_map *map = pg_evidence_context_map(sigma);
	assert(map && map->source == pg_evidence_context(source));
	assert(map->destination == pg_evidence_context(destination) && map->count == 2);
	assert(map->images[0] == pg_evidence_subject(destination_b));
	assert(map->images[1] == pg_evidence_subject(destination_y));
	size_t position = SIZE_MAX;
	assert(pg_context_map_lookup(map, a, &position) == map->images[0] && position == 0);
	assert(pg_context_map_lookup(map, x, &position) == map->images[1] && position == 1);
	assert(!pg_context_map_lookup(map, b, &position) && position == 1);
	assert(!pg_context_map_lookup(map, NULL, NULL));
	assert(!pg_context_map_lookup(NULL, a, NULL));
	{
		struct pg_binding_inputs bindings = pg_context_map_bindings(map);
		struct pg_binding_value first = pg_binding_input(bindings, 0), second = pg_binding_input(bindings, 1);
		assert(first.binder == a && first.value == pg_evidence_subject(destination_b)->core);
		assert(second.binder == x && second.value == pg_evidence_subject(destination_y)->core);
		assert(!pg_binding_input(bindings, map->count).binder);
		assert(!pg_binding_input(pg_context_map_bindings(NULL), 0).binder);
		const struct pg_term *pair = pg_application(graph, pg_reference(graph, a), pg_reference(graph, x));
		struct pg_substitution *map_request = pg_substitution_request(&typing.substitutions, pair, 2, bindings);
		const struct pg_binding_value array[] = {first, second};
		assert(map_request && !pg_substitution_steps(map_request));
		assert(pg_substitution_request(&typing.substitutions, pair, 2, (struct pg_binding_inputs){.owner = array}) == map_request);
		assert(pg_substitution_compute(&typing.substitutions, pair, 2, bindings) == pg_application(graph, first.value, second.value));
		const struct pg_context *duplicate_scope = pg_context_bind(&typing, NULL, a, first.value, PG_JUDGEMENT_VALUE);
		duplicate_scope = pg_context_bind(&typing, duplicate_scope, a, first.value, PG_JUDGEMENT_VALUE);
		const struct pg_context_map *raw = pg_context_map(&typing, duplicate_scope, map->destination, 2, map->images);
		assert(raw && pg_context_map_lookup(raw, a, &position) == map->images[0] && position == 0);
	}
	assert(pg_prove_type_value(&typing, pg_prove_value_type(&typing, destination_b)) == destination_b);
	const struct pg_evidence *alternate_b = pg_prove_reindex(&typing,
		pg_prove_substitution_projection(&typing, destination, destination), destination_b);
	assert(alternate_b != destination_b && pg_evidence_subject(alternate_b) == pg_evidence_subject(destination_b));
	/* Positions select typed images, not alternative receipts for an image. */
	const struct pg_evidence *parallel = pg_prove_context_extension(&typing, a_scope, x,
		pg_prove_projection(&typing, a_scope, universe));
	const struct pg_evidence *equal_images[] = {destination_b, alternate_b};
	for (size_t reverse = 0; reverse < 2; ++reverse) {
		const struct pg_evidence *supplied = pg_prove_substitution(&typing, parallel, destination, 2, equal_images);
		const struct pg_context_map *same = pg_evidence_context_map(supplied);
		assert(same && same->images[0] == same->images[1]);
		assert(pg_context_map_lookup(same, a, &position) == same->images[0] && position == 0);
		assert(pg_context_map_lookup(same, x, &position) == same->images[1] && position == 1);
		assert(pg_evidence_subject(pg_substitution_image(&typing, supplied, a)) == same->images[0]);
		assert(pg_evidence_subject(pg_substitution_image(&typing, supplied, x)) == same->images[1]);
		assert(pg_substitution_image(&typing, supplied, a) == pg_substitution_image(&typing, supplied, x));
		reconstruct_derivation(&typing, supplied);
		equal_images[0] = alternate_b; equal_images[1] = destination_b;
	}
	/* F retains its typed input, not the receipt used to check that input.
	 * Sharing F also avoids duplicate dependent Pi admissions downstream. */
	const struct pg_evidence *pi_bodies[] = {
		pg_prove_return_type(&typing, destination_b), pg_prove_return_type(&typing, alternate_b)};
	const struct pg_evidence *pis[] = {
		pg_prove_pi(&typing, destination, pi_bodies[0]), pg_prove_pi(&typing, destination, pi_bodies[1])};
	assert(pi_bodies[0] && pi_bodies[0] == pi_bodies[1]);
	assert(!pg_evidence_premise_count(pi_bodies[0]));
	assert(pis[0] && pis[0] == pis[1]);
	assert(pg_evidence_subject(pis[0]) == pg_evidence_subject(pis[1]));
	size_t pi_proofs = typing.proofs.count, pi_occurrences = typing.occurrences.count;
	for (size_t repeat = 0; repeat < 100; ++repeat)
		for (size_t i = 0; i < 2; ++i) {
			assert(pg_prove_pi(&typing, destination, pi_bodies[i]) == pis[i]);
			assert(!pg_evidence_premise_count(pis[i]));
			assert(pg_evidence_subject(pis[i])->operands[1] == pg_evidence_subject(pi_bodies[i]));
		}
	assert(typing.proofs.count == pi_proofs && typing.occurrences.count == pi_occurrences);
	assert(!pg_prove_pi(&typing, source, pi_bodies[0]));
	assert(!pg_prove_pi(&typing, destination, destination_b));
	reconstruct_derivation(&typing, pis[0]);
	reconstruct_derivation(&typing, pis[1]);
	const struct pg_evidence *alternate_images[] = {alternate_b, destination_y};
	size_t map_count = typing.context_maps.count;
	const struct pg_evidence *alternate = pg_prove_substitution(&typing, source, destination, 2, alternate_images);
	assert(alternate && alternate != sigma && pg_evidence_context_map(alternate) == map);
	assert(typing.context_maps.count == map_count);
	assert(pg_substitution_image(&typing, sigma, a) == destination_b);
	assert(pg_substitution_image(&typing, alternate, a) == pg_substitution_image(&typing, sigma, a));
	/* An unchanged destination preserves the requested map derivation, not
	 * merely the first proof of each image's typed subject. */
	const struct pg_evidence *unchanged_maps[] = {sigma, alternate};
	struct pg_typed_query *unchanged_queries[2];
	size_t unchanged_proofs = typing.proofs.count, unchanged_work = typing.typed_queries.count;
	for (size_t i = 0; i < 2; ++i) {
		struct pg_typed_query *query = pg_substitution_rebase_request(&typing, destination, unchanged_maps[i]);
		unchanged_queries[i] = query;
		assert(query && !pg_typed_query_advance(query, 0));
		while (!pg_typed_query_advance(query, 1)) {}
		assert(pg_typed_query_result(query) == unchanged_maps[i]);
		assert(pg_substitution_rebase_request(&typing, destination, unchanged_maps[i]) == query);
	}
	assert(typing.proofs.count == unchanged_proofs && typing.typed_queries.count == unchanged_work + 2);
	for (size_t i = 0; i < 2; ++i) {
		struct pg_typed_query *query = unchanged_queries[i];
		assert(pg_typed_query_advance(query, 64) == 1 && pg_typed_query_steps(query) == 1);
	}
	{
		size_t proofs = typing.proofs.count, work = typing.substitutions.jobs.count;
		for (size_t repeat = 0; repeat < 16; ++repeat) {
			assert(pg_prove_substitution(&typing, source, destination, 2, images) == sigma);
			assert(pg_prove_substitution(&typing, source, destination, 2, alternate_images) == alternate);
		}
		assert(typing.proofs.count == proofs && typing.context_maps.count == map_count);
		assert(typing.substitutions.jobs.count == work);
		/* Reverse checking must still validate both ends of a dependent telescope. */
		const struct pg_evidence *bad_first[] = {destination_y, destination_y};
		const struct pg_evidence *bad_last[] = {destination_b, destination_b};
		assert(!pg_prove_substitution(&typing, source, destination, 2, bad_first));
		assert(!pg_prove_substitution(&typing, source, destination, 2, bad_last));
		assert(typing.proofs.count == proofs);
	}
	/* Map endpoints/images supply default receipts, not a second premise array.
	 * Prefix admission remains independent, including a zero-image extension. */
	const struct pg_evidence *receipt_destination = pg_prove_context_extension(&typing,
		destination, pg_binder(graph), pg_prove_universe(&typing, destination, 0));
	const struct pg_evidence *map_receipts[] = {
		pg_prove_substitution_projection(&typing, empty, empty),
		pg_prove_substitution_projection(&typing, empty, destination),
		pg_prove_substitution_projection(&typing, source, source),
		pg_prove_substitution_projection(&typing, a_scope, source),
		sigma, alternate,
		pg_prove_substitution_extension(&typing, source, receipt_destination, sigma, 0, (struct pg_evidence_inputs){.owner = NULL}),
		pg_prove_substitution_extension(&typing, source, receipt_destination, alternate, 0, (struct pg_evidence_inputs){.owner = NULL})
	};
	const struct pg_evidence *map_inputs[][5] = {
		{empty, empty}, {empty, destination}, {source, source}, {a_scope, source},
		{source, destination, map_receipts[1], destination_b, destination_y},
		{source, destination, map_receipts[1], alternate_b, destination_y},
		{source, receipt_destination, sigma}, {source, receipt_destination, alternate}
	};
	const size_t map_arities[] = {2, 2, 2, 2, 5, 5, 3, 3};
	const size_t map_retained[] = {2, 1, 0, 0, 1, 2, 1, 1};
	assert(map_receipts[6] != map_receipts[7]);
	assert(pg_evidence_context_map(map_receipts[6]) == pg_evidence_context_map(map_receipts[7]));
	size_t map_proofs = typing.proofs.count, map_terms = graph->terms.count;
	const struct pg_evidence *mutable_images[] = {alternate_b, destination_y};
	assert(pg_prove_substitution_extension(&typing, source, destination,
		map_receipts[1], 2, (struct pg_evidence_inputs){.owner = mutable_images}) == alternate);
	mutable_images[0] = destination_b;
	assert(pg_prove_substitution_extension(&typing, source, destination,
		map_receipts[1], 2, (struct pg_evidence_inputs){.owner = mutable_images}) == sigma);
	mutable_images[1] = NULL;
	assert(!pg_prove_substitution_extension(&typing, source, destination,
		map_receipts[1], 2, (struct pg_evidence_inputs){.owner = mutable_images}));
	assert(!pg_prove_substitution_extension(&typing, source, destination,
		map_receipts[1], SIZE_MAX, (struct pg_evidence_inputs){.owner = mutable_images}));
	assert(pg_evidence_premise(alternate, 3) == alternate_b);
	assert(pg_evidence_premise(sigma, 4) == destination_y);
	for (size_t n = 0; n < 8; ++n) {
		assert(map_receipts[n] && pg_evidence_premise_count(map_receipts[n]) == map_arities[n]);
		assert(pg_evidence_retained_premise_count(map_receipts[n]) == map_retained[n]);
		for (size_t i = 0; i < map_arities[n]; ++i)
			assert(pg_evidence_premise(map_receipts[n], i) == map_inputs[n][i]);
		assert(!pg_evidence_premise(map_receipts[n], map_arities[n]));
		reconstruct_derivation(&typing, map_receipts[n]);
	}
	assert(typing.proofs.count == map_proofs && graph->terms.count == map_terms);
	assert(!pg_evidence_context_map(destination_b) && !pg_evidence_context_map(NULL));
	assert(!pg_context_map(&typing, map->source, map->destination, 1, map->images));
	struct pg_occurrence_action *split = pg_occurrence_action_request(&typing, map, pg_evidence_subject(source_x));
	assert(split && pg_occurrence_action_request(&typing, map, pg_evidence_subject(source_x)) == split);
	size_t pending_proofs = typing.proofs.count;
	assert(pg_occurrence_action_advance(split, 0) == PG_SUBSTITUTION_PENDING);
	assert(pg_occurrence_action_steps(split) == 0);
	while (pg_occurrence_action_advance(split, 0) == PG_SUBSTITUTION_PENDING) {
		assert(!pg_occurrence_action_result(split));
		assert(typing.proofs.count == pending_proofs);
		uint64_t steps = pg_occurrence_action_steps(split);
		pg_occurrence_action_advance(split, 1);
		assert(pg_occurrence_action_steps(split) == steps + 1);
	}
	size_t substitutions = typing.substitutions.jobs.count, substituted_terms = graph->terms.count;
	uint64_t split_steps = pg_occurrence_action_steps(split);
	assert(pg_occurrence_action_advance(split, UINT64_MAX) == PG_SUBSTITUTION_DONE);
	assert(pg_occurrence_action_steps(split) == split_steps);
	assert(typing.substitutions.jobs.count == substitutions && graph->terms.count == substituted_terms);
	/* Completed descriptive work is not a typing proof. Certification keeps
	 * the actual supplied premises, even when the structure is already shared. */
	assert(typing.proofs.count == pending_proofs);
	const struct pg_evidence *reindexed = pg_prove_reindex(&typing, sigma, source_x);
	assert(reindexed && pg_evidence_subject(reindexed) == pg_occurrence_action_result(split));
	assert(typing.proofs.count == pending_proofs + 1);
	assert(pg_occurrence_action_steps(split) == split_steps);
	struct pg_occurrence_action *action = pg_occurrence_action_request(&typing, map, pg_evidence_subject(source_x));
	assert(action && pg_occurrence_action_result(action) == pg_evidence_subject(destination_y));
	uint64_t action_steps = pg_occurrence_action_steps(action);
	const struct pg_evidence *first_receipt = pg_evidence_for_subject(&typing, pg_evidence_subject(reindexed), NULL);
	size_t occurrence_count = typing.occurrences.count;
	const struct pg_evidence *alternative_result = pg_prove_reindex(&typing, alternate, source_x);
	assert(alternative_result != reindexed && pg_evidence_subject(alternative_result) == pg_evidence_subject(reindexed));
	assert(typing.occurrences.count == occurrence_count);
	assert(pg_evidence_for_subject(&typing, pg_evidence_subject(reindexed), NULL) == first_receipt);
	assert(pg_evidence_for_subject(&typing, pg_evidence_subject(reindexed), reindexed) == alternative_result);
	assert(!pg_evidence_for_subject(&typing, pg_evidence_subject(reindexed), alternative_result));
	struct pg_typed_query *classifier = pg_classifier_request(&typing, destination, reindexed);
	assert(classifier && pg_classifier_request(&typing, destination, alternative_result) == classifier);
	while (!pg_typed_query_advance(classifier, 1)) {}
	assert(pg_typed_query_result(classifier));
	const struct pg_occurrence *same_subject = pg_evidence_subject(reindexed);
	int saw_original = 0, saw_alternative = 0;
	size_t receipt_count = 0;
	for (const struct pg_evidence *receipt = pg_evidence_for_subject(&typing, same_subject, NULL);
		receipt; receipt = pg_evidence_for_subject(&typing, same_subject, receipt)) {
		assert(pg_evidence_subject(receipt) == same_subject);
		saw_original |= receipt == reindexed;
		saw_alternative |= receipt == alternative_result;
		assert(++receipt_count <= typing.proofs.count);
	}
	assert(saw_original && saw_alternative);
	/* Growing the derivation index cannot replace the owner-local admission. */
	size_t capacity = typing.proofs.capacity;
	const struct pg_evidence *after_alternative = pg_evidence_for_subject(&typing, same_subject, alternative_result);
	for (size_t level = 0; level <= capacity; ++level)
		assert(pg_prove_universe(&typing, empty, level));
	assert(typing.proofs.capacity > capacity);
	assert(pg_evidence_for_subject(&typing, same_subject, NULL) == first_receipt);
	assert(pg_evidence_for_subject(&typing, same_subject, reindexed) == alternative_result);
	assert(pg_evidence_for_subject(&typing, same_subject, alternative_result) == after_alternative);
	assert(pg_prove_reindex(&typing, alternate, source_x) == alternative_result);
	assert(!pg_evidence_for_subject(&typing, pg_evidence_subject(source_x), reindexed));
	assert(!pg_evidence_for_subject(&typing, NULL, NULL));
	assert(pg_occurrence_action_request(&typing, pg_evidence_context_map(alternate), pg_evidence_subject(source_x)) == action);
	assert(pg_occurrence_action_steps(action) == action_steps);
	assert(pg_prove_reindex(&typing, sigma, source_x) == reindexed);
	assert(pg_occurrence_action_steps(split) == split_steps);
	assert(!pg_prove_reindex(&typing, sigma, destination_y));
	assert(reindexed && pg_evidence_subject(reindexed)->core == pg_reference(graph, y));
	assert(pg_evidence_classifier(reindexed) == pg_reference(graph, b));
	assert(pg_evidence_context(reindexed) == pg_evidence_context(destination));
	assert(pg_evidence_premise(reindexed, 0) == sigma);
	assert(pg_evidence_premise(reindexed, 1) == source_x);
	assert(pg_evidence_subject(source_x)->core == pg_reference(graph, x));
	const struct pg_evidence *formation = pg_prove_classifier(&typing, destination, reindexed);
	assert(formation && pg_evidence_subject(formation)->core == pg_reference(graph, b));
	const struct pg_evidence *returned = pg_prove_return(&typing, source_x);
	/* Sharing endpoints does not make a substitution the identity. */
	const struct pg_context *same_context = pg_evidence_context(source);
	const struct pg_occurrence *swapped_subjects[] = {pg_evidence_subject(source_x), pg_evidence_subject(projected_a)};
	const struct pg_context_map *swapped_map = pg_context_map(&typing, same_context, same_context, 2, swapped_subjects);
	assert(swapped_map && !pg_occurrence_projection(&typing, swapped_map, pg_evidence_subject(returned)));
	struct pg_occurrence_action *swapped_action = pg_occurrence_action_request(&typing,
		swapped_map, pg_evidence_subject(returned));
	while (pg_occurrence_action_advance(swapped_action, 1) == PG_SUBSTITUTION_PENDING) {}
	const struct pg_occurrence *swapped_result = pg_occurrence_action_result(swapped_action);
	assert(swapped_result && swapped_result->core != pg_evidence_subject(returned)->core);
	assert(!pg_prove_context_map(&typing, swapped_map));
	/* Identity-shaped images with a false classifier are still unchecked. */
	const struct pg_occurrence *unchecked_images[] = {pg_evidence_subject(projected_a),
		pg_occurrence_boundary(&typing, pg_evidence_subject(source_x), PG_JUDGEMENT_VALUE, pg_universe(graph, 3))};
	const struct pg_context_map *unchecked_identity = pg_context_map(&typing,
		same_context, same_context, 2, unchecked_images);
	assert(unchecked_identity && pg_occurrence_projection(&typing, unchecked_identity,
		pg_evidence_subject(returned)) == pg_evidence_subject(returned));
	assert(!pg_prove_context_map(&typing, unchecked_identity));
	const struct pg_evidence *reindexed_return = pg_prove_reindex(&typing, sigma, returned);
	assert(reindexed_return && pg_evidence_classifier(reindexed_return) == pg_return_type(graph, pg_reference(graph, b)));
	const struct pg_evidence *alternate_return = pg_prove_reindex(&typing, alternate, returned);
	assert(alternate_return != reindexed_return && pg_evidence_subject(alternate_return) == pg_evidence_subject(reindexed_return));
	assert(pg_typed_input_request(&typing, alternate_return, 0) == pg_typed_input_request(&typing, reindexed_return, 0));
	assert(pg_evidence_subject(reindexed_return)->origin == pg_evidence_subject(returned));
	assert(pg_evidence_subject(reindexed_return)->map == map);
	assert(pg_evidence_subject(reindexed_return)->operand_count == 0);
	/* The mapped typed use already retains the map and source. Only exact
	 * receipt selections differing from their first admission need edges. */
	const struct pg_evidence *source_identity = pg_prove_substitution_projection(&typing, source, source);
	const struct pg_evidence *selected_source = pg_prove_reindex(&typing, source_identity, returned);
	assert(selected_source && selected_source != returned && pg_evidence_subject(selected_source) == pg_evidence_subject(returned));
	const struct pg_evidence *mapped_receipts[] = {
		reindexed_return, alternate_return,
		pg_prove_reindex(&typing, sigma, selected_source),
		pg_prove_reindex(&typing, alternate, selected_source),
		selected_source, reindexed, alternative_result
	};
	const struct pg_evidence *mapped_inputs[][2] = {
		{sigma, returned}, {alternate, returned},
		{sigma, selected_source}, {alternate, selected_source},
		{source_identity, returned}, {sigma, source_x}, {alternate, source_x}
	};
	const size_t mapped_retained[] = {0, 1, 1, 2, 2, 2, 2};
	size_t mapped_proofs = typing.proofs.count, mapped_terms = graph->terms.count;
	for (size_t n = 0; n < 7; ++n) {
		assert(mapped_receipts[n] && pg_evidence_premise_count(mapped_receipts[n]) == 2);
		assert(pg_evidence_retained_premise_count(mapped_receipts[n]) == mapped_retained[n]);
		for (size_t i = 0; i < 2; ++i)
			assert(pg_evidence_premise(mapped_receipts[n], i) == mapped_inputs[n][i]);
		assert(!pg_evidence_premise(mapped_receipts[n], 2));
		assert(pg_prove_reindex(&typing, mapped_inputs[n][0], mapped_inputs[n][1]) == mapped_receipts[n]);
		reconstruct_derivation(&typing, mapped_receipts[n]);
		if (n < 4) assert(pg_evidence_subject(mapped_receipts[n]) == pg_evidence_subject(reindexed_return));
	}
	assert(typing.proofs.count == mapped_proofs && graph->terms.count == mapped_terms);
	size_t input_proofs = typing.proofs.count;
	struct pg_occurrence_input *input = pg_occurrence_input_request(&typing, pg_evidence_subject(reindexed_return), 0);
	assert(input && !pg_occurrence_input_result(input));
	assert(pg_occurrence_input_advance(input, 0) == PG_INPUT_PENDING);
	while (pg_occurrence_input_advance(input, 1) == PG_INPUT_PENDING)
		assert(!pg_occurrence_input_result(input));
	assert(pg_occurrence_input_result(input) == pg_evidence_subject(destination_y));
	assert(typing.proofs.count == input_proofs);
	uint64_t input_steps = pg_occurrence_input_steps(input);
	assert(pg_occurrence_input_request(&typing, pg_evidence_subject(reindexed_return), 0) == input);
	assert(pg_occurrence_input_advance(input, 0) == PG_INPUT_READY);
	assert(pg_occurrence_input_steps(input) == input_steps);
	const struct pg_evidence *extracted = pg_prove_return_value(&typing, reindexed_return);
	assert(extracted && pg_evidence_subject(extracted) == pg_evidence_subject(destination_y));
	assert(extracted == destination_y && typing.proofs.count == input_proofs);
	/* A lazily mapped input has no receipt until ordinary rules check its map.
	 * Lookup itself is read-only; invalid boundaries never gain acceptance. */
	const struct pg_evidence *suspended_return = pg_prove_thunk(&typing, returned);
	struct pg_occurrence_action *suspended_action = pg_occurrence_action_request(&typing,
		map, pg_evidence_subject(suspended_return));
	while (pg_occurrence_action_advance(suspended_action, 1) == PG_SUBSTITUTION_PENDING) {}
	const struct pg_occurrence *mapped_suspended = pg_occurrence_action_result(suspended_action);
	assert(mapped_suspended && !pg_evidence_for_subject(&typing, mapped_suspended, NULL));
	size_t before_receipt = typing.proofs.count;
	const struct pg_evidence *suspended_receipt = pg_prove_structural_subject(&typing, mapped_suspended);
	assert(suspended_receipt && pg_evidence_subject(suspended_receipt) == mapped_suspended);
	assert(typing.proofs.count == before_receipt + 1);
	assert(pg_evidence_rule(suspended_receipt) == PG_REINDEX);
	for (size_t i = 0; i < 100; ++i)
		assert(pg_prove_structural_subject(&typing, mapped_suspended) == suspended_receipt);
	assert(typing.proofs.count == before_receipt + 1);
	const struct pg_occurrence *invalid_suspended = pg_occurrence_boundary(&typing,
		mapped_suspended, PG_JUDGEMENT_VALUE, pg_universe(graph, 3));
	assert(!pg_prove_structural_subject(&typing, invalid_suspended));
	assert(!pg_evidence_for_subject(&typing, invalid_suspended, NULL));
	assert(typing.proofs.count == before_receipt + 1);
	struct pg_typing foreign;
	assert(!pg_typing_init(&foreign, graph));
	assert(!pg_prove_telescope_correspondence(&foreign, source, destination));
	assert(!pg_evidence_for_subject(&foreign, mapped_suspended, NULL));
	assert(!pg_evidence_for_subject(&foreign, mapped_suspended, suspended_receipt));
	assert(!pg_prove_structural_subject(&foreign, mapped_suspended));
	assert(!pg_construction_origin_request(&foreign, suspended_receipt));
	pg_typing_destroy(&foreign);
	assert(!pg_prove_reindex(&typing, sigma, destination_y));
	assert(!pg_prove_reindex(&typing, sigma, source));
	assert(!pg_prove_projection(&typing, destination, sigma));
	assert(!pg_prove_substitution(&typing, source, destination, 1, images));
	const struct pg_evidence *bad[] = {destination_y, destination_b};
	const struct pg_occurrence *bad_subjects[] = {pg_evidence_subject(bad[0]), pg_evidence_subject(bad[1])};
	size_t accepted = typing.proofs.count;
	const struct pg_context_map *bad_map = pg_context_map(&typing, map->source, map->destination, 2, bad_subjects);
	assert(bad_map);
	assert(typing.proofs.count == accepted);
	const struct pg_occurrence *invalid_map_result = pg_occurrence_mapped(&typing,
		PG_JUDGEMENT_COMPUTATION, pg_evidence_subject(reindexed_return)->core,
		pg_evidence_classifier(reindexed_return), NULL, pg_evidence_subject(returned), bad_map);
	assert(invalid_map_result && !pg_prove_structural_subject(&typing, invalid_map_result));
	assert(!pg_evidence_for_subject(&typing, invalid_map_result, NULL));
	assert(typing.proofs.count == accepted);
	assert(!pg_prove_substitution(&typing, source, destination, 2, bad));
	assert(typing.proofs.count == accepted);
	bad[0] = destination_b;
	bad[1] = pg_prove_return(&typing, destination_y);
	assert(!pg_prove_substitution(&typing, source, destination, 2, bad));
	bad[1] = source_x;
	assert(!pg_prove_substitution(&typing, source, destination, 2, bad));
	const struct pg_evidence *closed = pg_prove_substitution(&typing, empty, destination, 0, NULL);
	assert(closed && pg_prove_reindex(&typing, closed, universe));
	assert(pg_prove_substitution_rebase(&typing, destination, sigma) == sigma);
	assert(pg_prove_substitution_rebase(&typing, empty, closed));
	assert(!pg_prove_substitution_rebase(&typing, empty, sigma));
	assert(!pg_prove_substitution_rebase(&typing, source, sigma));
	assert(!pg_prove_substitution_rebase(&typing, NULL, sigma));
	assert(!pg_prove_substitution_rebase(&typing, empty, NULL));
	assert(!pg_prove_substitution_rebase(&typing, empty, source));
	const struct pg_evidence *extended_destination = pg_prove_context_extension(&typing,
		destination, pg_binder(graph), pg_prove_classifier(&typing, destination, destination_y));
	assert(extended_destination);
	size_t before_projection = typing.proofs.count, actions = typing.occurrence_actions.count;
	const struct pg_evidence *projected = pg_prove_projection(&typing, extended_destination, reindexed_return);
	assert(projected && typing.proofs.count == before_projection + 1);
	assert(typing.occurrence_actions.count == actions);
	assert(pg_evidence_subject(projected)->origin == pg_evidence_subject(reindexed_return));
	assert(pg_evidence_subject(projected)->operand_count == 0);
	assert(pg_prove_projection(&typing, extended_destination, reindexed_return) == projected);
	assert(typing.proofs.count == before_projection + 1 && typing.occurrence_actions.count == actions);
	const struct pg_evidence *projection_map = pg_prove_substitution_projection(&typing, destination, extended_destination);
	assert(pg_evidence_subject(projected)->map == pg_evidence_context_map(projection_map));
	/* Alternative receipts of identical declaration inputs share the Context
	 * admission and its consumers. Different selected bounds are tested above. */
	const struct pg_evidence *other_destination = pg_prove_context_extension(&typing, b_scope, y,
		pg_prove_type_value(&typing, pg_prove_value_type(&typing, b_type)));
	assert(other_destination == destination);
	assert(pg_evidence_context(other_destination) == pg_evidence_context(destination));
	const struct pg_evidence *selected_type = pg_context_declared_input(&typing, destination);
	assert(pg_prove_return_content(&typing, pg_prove_return_type(&typing, selected_type)) == selected_type);
	const struct pg_evidence *alternative_type = pg_prove_reindex(&typing,
		pg_prove_substitution_projection(&typing, b_scope, b_scope), b_type);
	assert(alternative_type != b_type);
	assert(pg_evidence_subject(alternative_type) == pg_evidence_subject(b_type));
	assert(pg_prove_value_type(&typing, alternative_type) == selected_type);
	const struct pg_evidence *context_inputs[] = {b_scope, alternative_type};
	const struct pg_derivation_parameters context_parameters = {.binder = y};
	size_t context_proofs = typing.proofs.count;
	assert(pg_prove_derivation(&typing, PG_CONTEXT_EXTEND, &context_parameters, 2, context_inputs) == destination);
	assert(typing.proofs.count == context_proofs);
	const struct pg_evidence *other_rebase = pg_prove_substitution_rebase(&typing, other_destination, sigma);
	assert(other_rebase == sigma);
	assert(pg_evidence_context_map(other_rebase) == pg_evidence_context_map(sigma));
	assert(pg_evidence_premise(other_rebase, 1) == other_destination);
	reconstruct_derivation(&typing, other_rebase);
	/* Map checking reads the same selected declarations in either direction. */
	const struct pg_evidence *reverse_images[] = {projected_a, source_x};
	const struct pg_evidence *reverse = pg_prove_substitution(&typing, destination, source, 2, reverse_images);
	const struct pg_evidence *other_reverse = pg_prove_substitution(&typing, other_destination, source, 2, reverse_images);
	assert(reverse && reverse == other_reverse);
	assert(pg_evidence_context_map(reverse) == pg_evidence_context_map(other_reverse));
	assert(pg_evidence_premise(reverse, 0) == destination);
	assert(pg_evidence_premise(other_reverse, 0) == other_destination);
	reconstruct_derivation(&typing, reverse);
	reconstruct_derivation(&typing, other_reverse);
	const struct pg_evidence *other_extension = pg_prove_context_extension(&typing, other_destination,
		pg_evidence_context(extended_destination)->binder, pg_context_declared_input(&typing, extended_destination));
	assert(other_extension == extended_destination);
	const struct pg_evidence *other_projection = pg_prove_substitution_projection(&typing, other_destination, other_extension);
	assert(other_projection == projection_map);
	assert(pg_evidence_context_map(other_projection) == pg_evidence_context_map(projection_map));
	assert(pg_evidence_premise(other_projection, 0) == other_destination);
	assert(pg_evidence_premise(other_projection, 1) == other_extension);
	const struct pg_context_map *shared_projection = pg_evidence_context_map(projection_map);
	assert(!pg_substitution_image_at(&typing, projection_map, shared_projection->count));
	assert(!pg_substitution_image_at(&typing, destination, 0));
	assert(!pg_substitution_image_at(&typing, NULL, 0));
	struct pg_graph image_storage = {0};
	const struct pg_evidence *const *projection_images = pg_substitution_images(&typing, projection_map, &image_storage);
	assert(projection_images);
	for (size_t i = 0; i < shared_projection->count; ++i) {
		const struct pg_evidence *image = pg_substitution_image_at(&typing, other_projection, i);
		assert(pg_evidence_subject(image) == shared_projection->images[i]);
		assert(pg_evidence_rule(image) == PG_VARIABLE);
		assert(pg_evidence_context(image) == pg_evidence_context(other_extension));
		assert(image == pg_substitution_image_at(&typing, projection_map, i));
		assert(projection_images[i] == pg_substitution_image_at(&typing, projection_map, i));
	}
	pg_graph_destroy(&image_storage);
	size_t repeated_proofs = typing.proofs.count, repeated_maps = typing.context_maps.count;
	for (size_t i = 0; i < 100; ++i) {
		assert(pg_prove_substitution_projection(&typing, destination, extended_destination) == projection_map);
		assert(pg_prove_substitution_projection(&typing, other_destination, other_extension) == other_projection);
	}
	assert(typing.proofs.count == repeated_proofs && typing.context_maps.count == repeated_maps);
	assert(!pg_prove_substitution_projection(&typing, extended_destination, destination));
	assert(!pg_prove_substitution_projection(&typing, source, extended_destination));
	reconstruct_derivation(&typing, other_projection);
	/* General introduction and projection share their map, not their proof. */
	for (size_t first = 0; first < 2; ++first) {
		const struct pg_evidence *target = pg_prove_context_extension(&typing, destination,
			pg_binder(graph), pg_prove_classifier(&typing, destination, destination_y));
		const struct pg_evidence *vars[] = {
			pg_prove_variable(&typing, target, b), pg_prove_variable(&typing, target, y)};
		const struct pg_evidence *ordinary = first
			? pg_prove_substitution(&typing, destination, target, 2, vars) : NULL;
		const struct pg_evidence *projection = pg_prove_substitution_projection(&typing, destination, target);
		assert(projection);
		if (!first) ordinary = pg_prove_substitution(&typing, destination, target, 2, vars);
		assert(projection != ordinary);
		assert(pg_evidence_context_map(projection) == pg_evidence_context_map(ordinary));
		assert(pg_evidence_premise_count(projection) == 2);
		assert(pg_evidence_premise(projection, 0) == destination);
		assert(pg_evidence_premise(projection, 1) == target);
		assert(pg_substitution_image_at(&typing, projection, 0) == vars[0]);
		assert(pg_substitution_image_at(&typing, projection, 1) == vars[1]);
		reconstruct_derivation(&typing, projection);
		reconstruct_derivation(&typing, ordinary);
	}
	struct pg_occurrence_action *projection_action = pg_occurrence_action_request(&typing,
		pg_evidence_context_map(projection_map), pg_evidence_subject(reindexed_return));
	size_t projection_substitutions = typing.substitutions.jobs.count;
	size_t projection_proofs = typing.proofs.count;
	assert(pg_occurrence_action_advance(projection_action, 0) == PG_SUBSTITUTION_PENDING);
	assert(pg_occurrence_action_advance(projection_action, 1) == PG_SUBSTITUTION_DONE);
	assert(pg_occurrence_action_result(projection_action) == pg_evidence_subject(projected));
	assert(typing.substitutions.jobs.count == projection_substitutions && typing.proofs.count == projection_proofs);
	assert(pg_evidence_subject(pg_prove_reindex(&typing, projection_map, reindexed_return)) == pg_evidence_subject(projected));
	assert(pg_occurrence_unproject(&typing, pg_evidence_subject(projected), pg_evidence_context(destination)) ==
		pg_evidence_subject(reindexed_return));
	assert(!pg_occurrence_unproject(&typing, pg_evidence_subject(projected), NULL));
	assert(!pg_occurrence_unproject(&typing, pg_evidence_subject(projected), pg_evidence_context(source)));
	const struct pg_occurrence *changed_boundary = pg_occurrence_boundary(&typing,
		pg_evidence_subject(projected), PG_JUDGEMENT_COMPUTATION, pg_evidence_classifier(universe));
	assert(changed_boundary && !pg_occurrence_unproject(&typing, changed_boundary, pg_evidence_context(destination)));
	size_t unprojected_subjects = typing.occurrences.count, unprojected_proofs = typing.proofs.count;
	for (size_t i = 0; i < 100; ++i)
		assert(pg_occurrence_unproject(&typing, pg_evidence_subject(projected), pg_evidence_context(destination)) ==
			pg_evidence_subject(reindexed_return));
	assert(typing.occurrences.count == unprojected_subjects && typing.proofs.count == unprojected_proofs);
	const struct pg_evidence *new_scope = pg_prove_context_extension(&typing, extended_destination,
		pg_binder(graph), pg_prove_projection(&typing, extended_destination,
			pg_prove_classifier(&typing, destination, destination_y)));
	assert(new_scope);
	const struct pg_context_map *new_projection = pg_context_map_projection(&typing,
		pg_evidence_context(destination), pg_evidence_context(new_scope));
	const struct pg_occurrence *new_projected = pg_occurrence_projection(&typing,
		new_projection, mapped_suspended);
	assert(new_projected && !pg_evidence_for_subject(&typing, new_projected, NULL));
	const struct pg_evidence *new_projected_proof = pg_prove_structural_subject(&typing, new_projected);
	assert(new_projected_proof && pg_evidence_subject(new_projected_proof) == new_projected);
	assert(pg_evidence_context_map(pg_evidence_premise(new_projected_proof, 0)) == new_projection);
	/* Raw nested lifts may use a preceding, still-unchecked destination as
	 * their source. Checking the outer map first loses that dependency. */
	for (uint64_t chunk = 1; chunk <= 64; chunk *= 64) {
		const struct pg_object *local = pg_binder(graph);
		const struct pg_evidence *scope = pg_prove_context_extension(&typing, source, local,
			pg_prove_classifier(&typing, source, source_x));
		const struct pg_occurrence *nested = pg_evidence_subject(pg_prove_return(&typing,
			pg_prove_variable(&typing, scope, local)));
		const struct pg_context *extension = pg_evidence_context(scope);
		const struct pg_context_map *prefix = map;
		size_t proof_count = typing.proofs.count;
		for (size_t depth = 0; depth < 128; ++depth) {
			struct pg_context_lift *lift = pg_context_lift_request(&typing, prefix, extension, pg_binder(graph));
			while (pg_context_lift_advance(lift, chunk) == PG_SUBSTITUTION_PENDING) {}
			const struct pg_context_map *lifted = pg_context_lift_result(lift);
			assert(lifted);
			struct pg_occurrence_action *action = pg_occurrence_action_request(&typing, lifted, nested);
			while (pg_occurrence_action_advance(action, chunk) == PG_SUBSTITUTION_PENDING) {}
			nested = pg_occurrence_action_result(action);
			assert(nested && !pg_evidence_for_subject(&typing, nested, NULL));
			extension = lifted->destination;
			prefix = pg_context_map_projection(&typing, extension->parent, extension->parent);
		}
		assert(typing.proofs.count == proof_count);
		const struct pg_evidence *checked = pg_prove_structural_subject(&typing, nested);
		assert(checked && pg_evidence_subject(checked) == nested);
		assert(pg_evidence_context(checked) == extension);
		assert(pg_evidence_classifier(checked) == pg_return_type(graph, pg_reference(graph, b)));
		reconstruct_derivation(&typing, checked);
		proof_count = typing.proofs.count;
		assert(pg_prove_structural_subject(&typing, nested) == checked);
		assert(typing.proofs.count == proof_count);
	}
	extracted = pg_prove_return_value(&typing, projected);
	assert(extracted && pg_evidence_context(extracted) == pg_evidence_context(extended_destination));
	assert(pg_evidence_subject(extracted)->core == pg_reference(graph, y));
	assert(!pg_evidence_subject(extracted)->operand_count);
	assert(!pg_occurrence_projection(&typing, map, pg_evidence_subject(returned)));
	const struct pg_evidence *extended_map = pg_prove_substitution_compose(&typing, sigma,
		pg_prove_substitution_projection(&typing, destination, extended_destination));
	assert(extended_map);
	{
		struct pg_typed_query *origin = pg_construction_origin_request(&typing, projected);
		struct pg_typed_query *inner_origin = pg_construction_origin_request(&typing, reindexed_return);
		assert(origin && inner_origin && !pg_typed_query_advance(origin, 0));
		assert(pg_typed_query_role(origin)->size <= 2 * sizeof(void *));
		assert(!pg_construction_origin_environment(origin));
		assert(pg_construction_origin_request(&typing, alternate_return) == inner_origin);
		assert(!pg_typed_query_advance(inner_origin, 1));
		uint64_t steps = 0;
		while (!pg_typed_query_advance(origin, 1)) {
			assert(pg_typed_query_steps(origin) == ++steps);
			assert(steps < 100);
		}
		assert(pg_typed_query_result(origin) == returned);
		struct pg_typing_wait *free_waits = typing.free_waits;
		assert(free_wait_count(&typing));
		assert(pg_typed_query_advance(inner_origin, 0) == 1);
		assert(typing.free_waits == free_waits);
		assert(pg_typed_query_result(inner_origin) == returned);
		assert(pg_evidence_context_map(pg_construction_origin_environment(origin)) == pg_evidence_context_map(extended_map));
		assert(pg_evidence_context_map(pg_construction_origin_environment(inner_origin)) == map);
		steps = pg_typed_query_steps(origin);
		size_t queries = typing.typed_queries.count, proofs = typing.proofs.count;
		const struct pg_evidence *environment = NULL;
		assert(pg_prove_construction_origin(&typing, projected, &environment) == returned);
		assert(environment == pg_construction_origin_environment(origin));
		assert(pg_typed_query_steps(origin) == steps && typing.typed_queries.count == queries && typing.proofs.count == proofs);
		assert(!pg_construction_origin_request(NULL, returned));
		assert(!pg_construction_origin_request(&typing, NULL));
		assert(!pg_construction_origin_request(&typing, empty));
		assert(!pg_construction_origin_environment(pg_return_body_request(&typing, returned)));
	}
	assert(pg_prove_substitution_rebase(&typing, destination, extended_map) == sigma);
	size_t image_proofs = typing.proofs.count, image_terms = graph->terms.count;
	assert(pg_substitution_image(&typing, sigma, a) == destination_b);
	assert(pg_substitution_image(&typing, sigma, x) == destination_y);
	assert(!pg_substitution_image(&typing, closed, a));
	assert(!pg_substitution_image(&typing, sigma, NULL));
	assert(!pg_substitution_image(&typing, source, a));
	assert(!pg_substitution_image(&typing, NULL, a));
	assert(typing.proofs.count == image_proofs && graph->terms.count == image_terms);
	/* Telescope instantiation and the flat input API have one authority. */
	const struct pg_evidence *type_pair = pg_prove_substitution_pair(&typing, closed, a_scope, destination_b);
	assert(type_pair);
	/* An unchanged destination preserves the exact typed image, including
	 * its explicit classifier formation and alternative conversion receipt. */
	const struct pg_evidence *formed_universe = pg_prove_universe(&typing, destination, 1);
	const struct pg_term *universe_core = pg_evidence_subject(formed_universe)->core;
	const struct pg_evidence *converted_b = pg_prove_conversion(&typing, destination_b, formed_universe,
		pg_conversion_substitution(&typing.substitutions, universe_core, universe_core, universe_core, 0, NULL, NULL));
	assert(converted_b && pg_evidence_subject(converted_b) != pg_evidence_subject(destination_b));
	const struct pg_evidence *converted_prefix = pg_prove_substitution_pair(&typing, closed, a_scope, converted_b);
	const struct pg_evidence *converted_pair = pg_prove_substitution_pair(&typing, converted_prefix, source, destination_y);
	assert(converted_pair && pg_substitution_image_at(&typing, converted_pair, 0) == converted_b);
	assert(pg_evidence_context_map(converted_pair)->images[0] == pg_evidence_subject(converted_b));
	const struct pg_occurrence *next_image = pg_evidence_subject(destination_y);
	size_t construction_proofs = typing.proofs.count;
	const struct pg_context_map *converted_map = pg_context_map_extend(&typing,
		pg_evidence_context_map(converted_prefix), pg_evidence_context(source),
		pg_evidence_context(destination), 1, &next_image);
	assert(converted_map == pg_evidence_context_map(converted_pair));
	assert(typing.proofs.count == construction_proofs);
	assert(pg_context_map_extend(&typing, converted_map, converted_map->source,
		converted_map->destination, 0, NULL) == converted_map);
	assert(!pg_context_map_extend(&typing, converted_map, converted_map->source,
		pg_evidence_context(b_scope), 0, NULL));
	assert(!pg_context_map_extend(&typing, converted_map, pg_evidence_context(a_scope),
		converted_map->destination, 0, NULL));
	assert(!pg_context_map_extend(&typing, converted_map, converted_map->source,
		converted_map->destination, 1, NULL));
	const struct pg_evidence *converted_images[] = {converted_b, destination_y};
	assert(pg_evidence_context_map(pg_prove_substitution(&typing, source, destination, 2, converted_images)) == converted_map);
	reconstruct_derivation(&typing, converted_pair);
	const struct pg_evidence *u0 = pg_prove_universe(&typing, empty, 0);
	const struct pg_evidence *shifted_type = pg_prove_reindex(&typing, closed, u0);
	const struct pg_evidence *type_value = pg_prove_type_value(&typing, shifted_type);
	const struct pg_evidence *type_values = pg_prove_substitution_pair(&typing, closed, a_scope, type_value);
	const struct pg_evidence *rebased_values = pg_prove_substitution_rebase(&typing, empty, type_values);
	assert(rebased_values);
	const struct pg_evidence *rebased_type = pg_substitution_image(&typing, rebased_values, a);
	assert(pg_evidence_judgement(rebased_type) == PG_JUDGEMENT_VALUE);
	assert(pg_evidence_subject(rebased_type)->core == pg_evidence_subject(u0)->core);
	const struct pg_evidence *roundtrip = pg_prove_type_value(&typing, pg_prove_value_type(&typing, type_value));
	const struct pg_evidence *roundtrip_values = pg_prove_substitution_pair(&typing, closed, a_scope, roundtrip);
	assert(pg_prove_substitution_rebase(&typing, empty, roundtrip_values));
	reconstruct_derivation(&typing, rebased_values);
	/* A captured Lambda keeps its substituted type argument; a removed free
	 * argument cannot be justified merely by the Lambda's erased shape. */
	const struct pg_evidence *function = pg_prove_abstract(&typing, a_scope, source, returned);
	const struct pg_evidence *suspended = pg_prove_thunk(&typing, function);
	const struct pg_object *function_binder = pg_binder(graph);
	const struct pg_evidence *function_scope = pg_prove_context_extension(&typing, a_scope, function_binder,
		pg_prove_classifier(&typing, a_scope, suspended));
	const struct pg_evidence *function_values = pg_prove_substitution_pair(&typing, type_pair,
		function_scope, pg_prove_reindex(&typing, type_pair, suspended));
	const struct pg_evidence *function_image = pg_substitution_image(&typing, function_values, function_binder);
	const struct pg_evidence *function_variable = pg_prove_variable(&typing, function_scope, function_binder);
	action = pg_occurrence_action_request(&typing, pg_evidence_context_map(function_values),
		pg_evidence_subject(function_variable));
	while (pg_occurrence_action_advance(action, 1) == PG_SUBSTITUTION_PENDING) {}
	const struct pg_occurrence *function_subject = pg_occurrence_action_result(action);
	assert(function_subject && !pg_evidence_for_subject(&typing, function_subject, NULL));
	const struct pg_evidence *mapped_function = pg_prove_structural_subject(&typing, function_subject);
	assert(mapped_function == pg_prove_reindex(&typing, function_values, function_variable));
	assert(mapped_function && pg_evidence_subject(mapped_function)->core == pg_evidence_subject(function_image)->core);
	assert(pg_evidence_classifier(mapped_function) != pg_evidence_classifier(function_image));
	assert(pg_alpha_equal(pg_evidence_classifier(mapped_function), pg_evidence_classifier(function_image)) == 1);
	assert(function_subject->map == pg_evidence_context_map(function_values));
	assert(function_subject->origin == pg_evidence_subject(function_variable));
	/* The typed action itself creates no evidence, and completed work is reused. */
	const struct pg_context_map *function_map = pg_evidence_context_map(type_pair);
	size_t before_action = typing.proofs.count;
	action = pg_occurrence_action_request(&typing, function_map, pg_evidence_subject(function));
	assert(action && pg_occurrence_action_advance(action, 0) == PG_SUBSTITUTION_PENDING);
	while (pg_occurrence_action_advance(action, 1) == PG_SUBSTITUTION_PENDING) {}
	const struct pg_occurrence *mapped_lambda = pg_occurrence_action_result(action);
	assert(mapped_lambda && mapped_lambda->origin == pg_evidence_subject(function));
	assert(mapped_lambda->map == function_map && mapped_lambda->operand_count == 0);
	assert(mapped_lambda->context == function_map->destination && typing.proofs.count == before_action);
	assert(mapped_lambda->core->kind == PG_LAMBDA);
	assert(mapped_lambda->core->as.lambda.binder != x);
	struct pg_occurrence_input *under_map = pg_occurrence_input_mapped_request(&typing,
		pg_evidence_subject(function), 0, function_map);
	while (pg_occurrence_input_advance(under_map, 1) == PG_INPUT_PENDING) {}
	const struct pg_occurrence *under_body = pg_occurrence_input_result(under_map);
	assert(under_body && under_body->context->parent == function_map->destination);
	assert(!pg_context_lookup(function_map->destination, under_body->context->binder));
	assert(pg_alpha_equal(pg_lambda(graph, under_body->context->binder, under_body->core), mapped_lambda->core) == 1);
	assert(typing.proofs.count == before_action);
	assert(pg_occurrence_input_mapped_request(&typing, pg_evidence_subject(function), 0, function_map) == under_map);
	const struct pg_context_map *body_map = pg_context_map_lift(&typing, function_map,
		pg_evidence_context(source), mapped_lambda->core->as.lambda.binder);
	assert(body_map && body_map->source == pg_evidence_context(source));
	assert(body_map->destination->parent == mapped_lambda->context);
	assert(body_map->destination->judgement == PG_JUDGEMENT_VALUE);
	assert(body_map->destination->declared_type == pg_reference(graph, b));
	/* Lifting is the projected prefix followed by the fresh variable image. */
	const struct pg_context_map *body_projection = pg_context_map_projection(&typing,
		function_map->destination, body_map->destination);
	const struct pg_occurrence **lift_occurrences = pg_alloc(graph, body_map->count * sizeof(*lift_occurrences));
	assert(lift_occurrences && body_map->count == function_map->count + 1);
	for (size_t i = 0; i < function_map->count; ++i)
		lift_occurrences[i] = pg_occurrence_projection(&typing, body_projection, function_map->images[i]);
	lift_occurrences[function_map->count] = pg_occurrence(&typing, PG_JUDGEMENT_VALUE, body_map->destination,
		pg_reference(graph, body_map->destination->binder), body_map->destination->declared_type, NULL, 0, NULL);
	assert(pg_context_map(&typing, body_map->source, body_map->destination, body_map->count, lift_occurrences) == body_map);
	struct pg_occurrence_action *body_action = pg_occurrence_action_request(&typing, body_map, pg_evidence_subject(returned));
	while (pg_occurrence_action_advance(body_action, 1) == PG_SUBSTITUTION_PENDING) {}
	const struct pg_occurrence *mapped_body = pg_occurrence_action_result(body_action);
	assert(mapped_body && mapped_body->core == mapped_lambda->core->as.lambda.body);
	assert(mapped_body->context == body_map->destination && typing.proofs.count == before_action);
	input = pg_occurrence_input_request(&typing, mapped_lambda, 0);
	while (pg_occurrence_input_advance(input, 1) == PG_INPUT_PENDING) {}
	assert(pg_occurrence_input_result(input) == mapped_body);
	assert(typing.proofs.count == before_action);
	assert(body_map == pg_context_map_lift(&typing, function_map, pg_evidence_context(source), mapped_lambda->core->as.lambda.binder));
	assert(!pg_context_map_lift(&typing, function_map, pg_evidence_context(destination), y));
	assert(!pg_context_map_lift(&typing, function_map, pg_evidence_context(source), b));
	action_steps = pg_occurrence_action_steps(action);
	assert(pg_occurrence_action_advance(action, 64) == PG_SUBSTITUTION_DONE);
	assert(pg_occurrence_action_steps(action) == action_steps);
	assert(pg_evidence_subject(pg_prove_reindex(&typing, type_pair, function)) == mapped_lambda);
	input = pg_occurrence_input_request(&typing, function_subject, 0);
	while (pg_occurrence_input_advance(input, 1) == PG_INPUT_PENDING) {}
	struct pg_occurrence_input *image_input = pg_occurrence_input_request(&typing, pg_evidence_subject(function_image), 0);
	while (pg_occurrence_input_advance(image_input, 1) == PG_INPUT_PENDING) {}
	assert(pg_occurrence_input_result(input) && pg_occurrence_input_result(input) == pg_occurrence_input_result(image_input));
	/* Open projected scopes without reusing a binder already in the context. */
	const struct pg_evidence *shadowed = pg_prove_projection(&typing, source, function);
	input = pg_occurrence_input_request(&typing, pg_evidence_subject(shadowed), 0);
	input_proofs = typing.proofs.count;
	while (pg_occurrence_input_advance(input, 1) == PG_INPUT_PENDING) {}
	const struct pg_occurrence *opened_body = pg_occurrence_input_result(input);
	assert(opened_body && opened_body->context->parent == pg_evidence_context(source));
	assert(opened_body->context->binder != x);
	assert(!pg_context_lookup(pg_evidence_context(source), opened_body->context->binder));
	assert(pg_alpha_equal(pg_lambda(graph, opened_body->context->binder, opened_body->core),
		pg_evidence_subject(shadowed)->core) == 1);
	assert(typing.proofs.count == input_proofs);
	const struct pg_evidence *pi = pg_prove_classifier(&typing, a_scope, function);
	const struct pg_evidence *mapped_pi = pg_prove_reindex(&typing, type_pair, pi);
	/* Classifier recovery resumes the same typed edge query used by views,
	 * including its substitution work, rather than copying a map stack. */
	struct pg_occurrence_input *type_input = pg_occurrence_type_request(&typing, mapped_lambda);
	uint64_t type_steps = pg_occurrence_input_steps(type_input);
	const struct pg_evidence *classifier_function = pg_prove_reindex(&typing, type_pair, function);
	struct pg_typed_query *classifier_work = pg_classifier_request(&typing, destination, classifier_function);
	assert(classifier_work && !pg_typed_query_advance(classifier_work, 0));
	assert(pg_classifier_request(&typing, destination, classifier_function) == classifier_work);
	assert(pg_occurrence_input_steps(type_input) == type_steps);
	size_t classifier_calls = 0;
	while (!pg_typed_query_advance(classifier_work, 1)) {
		assert(pg_occurrence_input_steps(type_input) <= type_steps + 1);
		type_steps = pg_occurrence_input_steps(type_input);
		assert(++classifier_calls < 10000);
	}
	assert(pg_typed_query_result(classifier_work) == mapped_pi);
	assert(pg_occurrence_input_result(type_input) == pg_evidence_subject(mapped_pi));
	uint64_t classifier_steps = pg_typed_query_steps(classifier_work);
	type_steps = pg_occurrence_input_steps(type_input);
	input_proofs = typing.proofs.count;
	assert(pg_prove_classifier(&typing, destination, classifier_function) == mapped_pi);
	assert(pg_typed_query_steps(classifier_work) == classifier_steps);
	assert(pg_occurrence_input_steps(type_input) == type_steps && typing.proofs.count == input_proofs);
	const struct pg_term *pi_domain, *pi_codomain;
	const struct pg_object *pi_binder;
	assert(mapped_pi && pg_pi_view(pg_evidence_subject(mapped_pi)->core, &pi_domain, &pi_binder, &pi_codomain));
	input = pg_occurrence_input_request(&typing, pg_evidence_subject(mapped_pi), 1);
	input_proofs = typing.proofs.count;
	assert(pg_occurrence_input_advance(input, 0) == PG_INPUT_PENDING);
	while (pg_occurrence_input_advance(input, 1) == PG_INPUT_PENDING) {}
	const struct pg_occurrence *typed_codomain = pg_occurrence_input_result(input);
	assert(typed_codomain && typed_codomain->context->parent == pg_evidence_context(destination));
	assert(typed_codomain->context->binder == pi_binder);
	assert(pg_alpha_equal(typed_codomain->core, pi_codomain) == 1);
	assert(typing.proofs.count == input_proofs);
	struct pg_occurrence_action *instantiation = pg_occurrence_instantiate_request(&typing,
		typed_codomain, pg_evidence_subject(destination_y));
	assert(instantiation && pg_occurrence_action_advance(instantiation, 0) == PG_SUBSTITUTION_PENDING);
	while (pg_occurrence_action_advance(instantiation, 1) == PG_SUBSTITUTION_PENDING) {}
	assert(pg_occurrence_action_result(instantiation));
	assert(typing.proofs.count == input_proofs);
	/* Instantiation extends the identity prefix, with no extra projection. */
	const struct pg_context_map *identity_prefix = pg_context_map_projection(&typing,
		typed_codomain->context->parent, typed_codomain->context->parent);
	const struct pg_occurrence **pair_images = pg_alloc(graph, (identity_prefix->count + 1) * sizeof(*pair_images));
	assert(pair_images);
	for (size_t i = 0; i < identity_prefix->count; ++i) pair_images[i] = identity_prefix->images[i];
	pair_images[identity_prefix->count] = pg_evidence_subject(destination_y);
	const struct pg_context_map *pair_map = pg_context_map(&typing, typed_codomain->context,
		identity_prefix->destination, identity_prefix->count + 1, pair_images);
	assert(pair_map && pg_occurrence_action_request(&typing, pair_map, typed_codomain) == instantiation);
	assert(typing.proofs.count == input_proofs);
	assert(!pg_occurrence_instantiate_request(&typing, typed_codomain, pg_evidence_subject(source_x)));
	const struct pg_evidence *applied_codomain = pg_prove_pi_codomain(&typing, mapped_pi, destination_y);
	const struct pg_occurrence *applied_type = pg_evidence_subject(applied_codomain);
	assert(applied_type && applied_type->origin == pg_evidence_subject(mapped_pi) && applied_type->selection == 2);
	assert(applied_type->operand_count == 1 && applied_type->operands[0] == pg_evidence_subject(destination_y));
	assert(pg_alpha_equal(applied_type->core, pg_occurrence_action_result(instantiation)->core) == 1);
	assert(applied_type->context == pg_occurrence_action_result(instantiation)->context);
	const struct pg_evidence *returned_type = pg_prove_return_content(&typing, applied_codomain);
	assert(returned_type && pg_evidence_subject(returned_type)->core == pg_reference(graph, b));
	assert(pg_evidence_context(returned_type) == pg_evidence_context(destination));
	reconstruct_derivation(&typing, applied_codomain);
	assert(pg_occurrence_instantiate_request(&typing, typed_codomain,
		pg_evidence_subject(destination_y)) == instantiation);
	const struct pg_evidence *rebased_function = pg_prove_substitution_rebase(&typing, b_scope, function_values);
	assert(rebased_function);
	assert(pg_evidence_judgement(pg_substitution_image(&typing, rebased_function, function_binder)) == PG_JUDGEMENT_VALUE);
	assert(!pg_prove_substitution_rebase(&typing, empty, function_values));
	reconstruct_derivation(&typing, rebased_function);
	const struct pg_evidence *sigma_pair = pg_prove_substitution_pair(&typing, type_pair, source, destination_y);
	assert(sigma_pair != sigma && pg_evidence_context_map(sigma_pair) == map);
	assert(pg_evidence_premise(sigma_pair, 2) == type_pair);
	assert(!pg_prove_substitution_pair(&typing, closed, source, destination_y));
	assert(!pg_prove_substitution_pair(&typing, type_pair, source, destination_b));
	assert(!pg_prove_substitution_pair(&typing, type_pair, source, source_x));
	assert(!pg_prove_substitution_pair(&typing, type_pair, source,
		pg_prove_return(&typing, destination_y)));
	assert(!pg_prove_substitution_pair(&typing, type_pair, source, NULL));
	assert(!pg_prove_substitution_pair(&typing, source, source, destination_y));
	const struct pg_evidence *fb = pg_prove_return_type(&typing, destination_b);
	const struct pg_evidence *pattern_type = pg_prove_pattern_type(&typing, empty, sigma, fb);
	assert(pattern_type && pg_evidence_context(pattern_type) == pg_evidence_context(source));
	assert(pg_evidence_subject(pattern_type)->core == pg_return_type(graph, pg_reference(graph, a)));
	reconstruct_derivation(&typing, pattern_type);
	assert(!pg_prove_pattern_type(&typing, empty, sigma, destination_y));
	assert(!pg_prove_pattern_type(&typing, source, sigma, fb));
	assert(!pg_prove_pattern_type(&typing, empty, NULL, fb));
	assert(pg_prove_pattern_type(&typing, empty, sigma, fb) == pattern_type);
	assert(!pg_prove_pattern_type(NULL, empty, sigma, fb));
	const struct pg_evidence *one_variable_pattern = pg_prove_substitution_pair(&typing, closed, a_scope, destination_b);
	pattern_type = pg_prove_pattern_type(&typing, empty, one_variable_pattern, fb);
	assert(pattern_type && pg_evidence_context(pattern_type) == pg_evidence_context(a_scope));
	assert(pg_evidence_subject(pattern_type)->core == pg_return_type(graph, pg_reference(graph, a)));
	/* Omitting the type variable cannot justify a result that still uses it. */
	assert(!pg_prove_pattern_type(&typing, empty, closed, fb));
	const struct pg_evidence *duplicate_scope = pg_prove_context_extension(&typing, a_scope,
		pg_binder(graph), pg_prove_projection(&typing, a_scope, universe));
	const struct pg_evidence *duplicate = pg_prove_substitution_pair(&typing,
		one_variable_pattern, duplicate_scope, destination_b);
	assert(duplicate && !pg_prove_pattern_type(&typing, empty, duplicate, fb));
	const struct pg_evidence *universe_value = pg_prove_type_value(&typing,
		pg_prove_universe(&typing, empty, 0));
	const struct pg_evidence *nonvariable = pg_prove_substitution_pair(&typing,
		pg_prove_substitution_projection(&typing, empty, empty), a_scope, universe_value);
	/* A closed result can ignore a nonvariable image; it is not inverted. */
	pattern_type = pg_prove_pattern_type(&typing, empty, nonvariable,
		pg_prove_return_type(&typing, universe_value));
	assert(nonvariable && pattern_type);
	assert(pg_evidence_subject(pattern_type)->core == pg_return_type(graph,
		pg_evidence_subject(universe_value)->core));
	reconstruct_derivation(&typing, pattern_type);
	const struct pg_object *extra = pg_binder(graph), *index = pg_binder(graph);
	const struct pg_evidence *prefix_universe = pg_prove_projection(&typing, a_scope, universe);
	const struct pg_evidence *extra_scope = pg_prove_context_extension(&typing, a_scope, extra, prefix_universe);
	const struct pg_evidence *index_scope = pg_prove_context_extension(&typing, a_scope, index, prefix_universe);
	const struct pg_evidence *extra_value = pg_prove_variable(&typing, extra_scope, extra);
	const struct pg_evidence *fixed_prefix = pg_prove_substitution_pair(&typing,
		pg_prove_substitution_projection(&typing, a_scope, extra_scope), index_scope, extra_value);
	const struct pg_evidence *fextra = pg_prove_return_type(&typing, extra_value);
	pattern_type = pg_prove_pattern_type(&typing, a_scope, fixed_prefix, fextra);
	assert(pattern_type && pg_evidence_subject(pattern_type)->core == pg_return_type(graph, pg_reference(graph, index)));
	const struct pg_evidence *swapped_images[] = {extra_value, pg_prove_variable(&typing, extra_scope, a)};
	const struct pg_evidence *swapped = pg_prove_substitution(&typing, index_scope, extra_scope, 2, swapped_images);
	assert(swapped);
	assert(!pg_prove_pattern_type(&typing, a_scope, swapped, fextra));
	pattern_type = pg_prove_pattern_type(&typing, empty, swapped, fextra);
	assert(pattern_type && pg_evidence_subject(pattern_type)->core == pg_return_type(graph, pg_reference(graph, a)));
	const struct pg_object *c = pg_binder(graph), *z = pg_binder(graph);
	const struct pg_evidence *c_scope = pg_prove_context_extension(&typing, empty, c, universe);
	const struct pg_evidence *c_type = pg_prove_variable(&typing, c_scope, c);
	const struct pg_evidence *third = pg_prove_context_extension(&typing, c_scope, z, c_type);
	const struct pg_evidence *second_images[] = {
		pg_prove_variable(&typing, third, c), pg_prove_variable(&typing, third, z)
	};
	const struct pg_evidence *tau = pg_prove_substitution(&typing, destination, third, 2, second_images);
	struct pg_typed_query *composition = pg_substitution_compose_request(&typing, sigma, tau);
	assert(composition && pg_substitution_compose_request(&typing, sigma, tau) == composition);
	assert(!pg_typed_query_advance(composition, 0) && !pg_typed_query_steps(composition));
	assert(!pg_typed_query_result(composition));
	uint64_t composition_steps = 0;
	while (!pg_typed_query_advance(composition, 1)) {
		assert(pg_typed_query_steps(composition) == ++composition_steps);
		assert(composition_steps < 10000);
	}
	const struct pg_evidence *composite = pg_typed_query_result(composition);
	assert(composite);
	composition_steps = pg_typed_query_steps(composition);
	assert(pg_prove_substitution_compose(&typing, sigma, tau) == composite);
	assert(pg_typed_query_advance(composition, 64) == 1 && pg_typed_query_steps(composition) == composition_steps);
	const struct pg_evidence *empty_map = pg_prove_substitution(&typing, empty, empty, 0, NULL);
	assert(empty_map && pg_prove_substitution_compose(&typing, empty_map, empty_map) == empty_map);
	assert(pg_prove_substitution_compose(&typing,
		pg_prove_substitution_projection(&typing, source, source), sigma) == sigma);
	assert(pg_prove_substitution_compose(&typing, sigma,
		pg_prove_substitution_projection(&typing, destination, destination)) == sigma);
	for (size_t i = 0; i < 2; ++i)
		assert(pg_substitution_image_at(&typing, composite, i) == second_images[i]);
	assert(!pg_prove_substitution_compose(&typing, tau, sigma));
	const struct pg_evidence *once = pg_prove_reindex(&typing, composite, returned);
	const struct pg_evidence *twice = pg_prove_reindex(&typing, tau, reindexed_return);
	assert(once && twice);
	assert(pg_evidence_subject(once)->core == pg_evidence_subject(twice)->core);
	assert(pg_evidence_classifier(once) == pg_evidence_classifier(twice));
	const struct pg_object *p = pg_binder(graph), *q = pg_binder(graph);
	const struct pg_evidence *a_in_source = pg_prove_variable(&typing, source, a);
	const struct pg_evidence *source_extension = pg_prove_context_extension(&typing, source, p, a_in_source);
	const struct pg_evidence *inner_projection = pg_prove_substitution_projection(&typing, a_scope, source);
	const struct pg_evidence *outer_projection = pg_prove_substitution_projection(&typing, source, source_extension);
	const struct pg_evidence *direct_projection = pg_prove_substitution_projection(&typing, a_scope, source_extension);
	assert(inner_projection && outer_projection && direct_projection);
	size_t composition_actions = typing.occurrence_actions.count, composition_proofs = typing.proofs.count;
	assert(pg_prove_substitution_compose(&typing, inner_projection, outer_projection) == direct_projection);
	assert(typing.occurrence_actions.count == composition_actions && typing.proofs.count == composition_proofs);
	assert(pg_evidence_premise(direct_projection, 0) == a_scope);
	assert(pg_evidence_premise(direct_projection, 1) == source_extension);
	reconstruct_derivation(&typing, direct_projection);
	assert(!pg_prove_substitution_compose(&typing, outer_projection, inner_projection));
	/* The same image terms do not turn another derivation into a projection. */
	const struct pg_evidence *explicit_projection = pg_prove_substitution(&typing,
		a_scope, source, 1, &a_in_source);
	const struct pg_evidence *explicit_composite = pg_prove_substitution_compose(&typing,
		explicit_projection, outer_projection);
	assert(explicit_composite && explicit_composite != direct_projection);
	assert(pg_evidence_context_map(explicit_composite) == pg_evidence_context_map(direct_projection));
	reconstruct_derivation(&typing, explicit_composite);
	/* Restriction shares typed images despite different prefix receipts. */
	const struct pg_evidence *alternate_prefix = pg_prove_substitution(&typing,
		a_scope, destination, 1, &alternate_b);
	assert(alternate_prefix);
	const struct pg_evidence *restricted = pg_prove_substitution_compose(&typing, inner_projection, alternate);
	assert(restricted && pg_evidence_context_map(restricted) == pg_evidence_context_map(alternate_prefix));
	composition_actions = typing.occurrence_actions.count;
	composition_proofs = typing.proofs.count;
	assert(pg_prove_substitution_compose(&typing, inner_projection, alternate) == restricted);
	assert(typing.occurrence_actions.count == composition_actions && typing.proofs.count == composition_proofs);
	assert(pg_evidence_subject(pg_substitution_image_at(&typing, alternate_prefix, 0)) == pg_evidence_subject(alternate_b));
	reconstruct_derivation(&typing, alternate_prefix);
	const struct pg_evidence *nested_alternate = pg_prove_substitution_pair(&typing,
		alternate_prefix, source, destination_y);
	assert(nested_alternate && pg_evidence_context_map(nested_alternate) == map);
	assert(pg_prove_substitution_compose(&typing, inner_projection, nested_alternate) == restricted);
	assert(pg_prove_substitution_compose(&typing,
		pg_prove_substitution_projection(&typing, source, source), alternate) == sigma);
	assert(pg_prove_substitution_compose(&typing,
		pg_prove_substitution_projection(&typing, empty, source), alternate) == closed);
	assert(!pg_prove_substitution_compose(&typing, NULL, alternate));
	assert(!pg_prove_substitution_compose(&typing, inner_projection, NULL));
	assert(!pg_prove_substitution_compose(&typing, source, alternate));
	assert(!pg_prove_substitution_compose(&typing, inner_projection, destination));
	struct pg_typing foreign_typing;
	assert(!pg_typing_init(&foreign_typing, graph));
	assert(!pg_prove_substitution_compose(&foreign_typing, inner_projection, alternate));
	assert(!pg_substitution_image_at(&foreign_typing, alternate, 0));
	struct pg_graph foreign_scratch = {0};
	assert(!pg_substitution_images(&foreign_typing, alternate, &foreign_scratch));
	assert(!foreign_scratch.blocks);
	assert(!pg_substitution_images(&typing, alternate, NULL));
	assert(!pg_substitution_images(&typing, empty_map, NULL));
	pg_typing_destroy(&foreign_typing);
	const struct pg_evidence *lifted = pg_prove_substitution_lift(&typing, sigma, source_extension, q);
	assert(lifted && pg_evidence_context(lifted)->declared_type == pg_reference(graph, b));
	const struct pg_evidence *lifted_alternate = pg_prove_substitution_lift(&typing, nested_alternate, source_extension, q);
	const struct pg_evidence *lifted_b = pg_prove_projection(&typing,
		pg_evidence_premise(lifted_alternate, 1), alternate_b);
	const struct pg_evidence *lifted_prefix = pg_prove_substitution(&typing, a_scope,
		pg_evidence_premise(lifted_alternate, 1), 1, &lifted_b);
	assert(lifted_alternate && lifted_prefix);
	assert(pg_prove_substitution_compose(&typing, direct_projection, lifted_alternate) == lifted_prefix);
	composition_actions = typing.occurrence_actions.count;
	composition_proofs = typing.proofs.count;
	for (size_t repeat = 0; repeat < 16; ++repeat) {
		assert(pg_prove_substitution_compose(&typing, inner_projection, alternate) == restricted);
		assert(pg_prove_substitution_compose(&typing, direct_projection, lifted_alternate) == lifted_prefix);
	}
	assert(typing.occurrence_actions.count == composition_actions && typing.proofs.count == composition_proofs);
	const struct pg_evidence *source_p = pg_prove_variable(&typing, source_extension, p);
	const struct pg_evidence *lifted_p = pg_prove_reindex(&typing, lifted, source_p);
	assert(lifted_p && pg_evidence_subject(lifted_p)->core == pg_reference(graph, q));
	assert(pg_evidence_classifier(lifted_p) == pg_reference(graph, b));
	const struct pg_evidence *source_x_extended = pg_prove_variable(&typing, source_extension, x);
	const struct pg_evidence *lifted_x = pg_prove_reindex(&typing, lifted, source_x_extended);
	assert(lifted_x && pg_evidence_subject(lifted_x)->core == pg_reference(graph, y));
	assert(!pg_prove_substitution_lift(&typing, sigma, source_extension, y));
	assert(!pg_prove_substitution_lift(&typing, sigma, destination, q));
	/* A completed lift must not admit another scope or an occupied binder. */
	size_t lift_count = typing.context_lifts.count, lift_proofs = typing.proofs.count;
	for (size_t i = 0; i < 100; ++i) {
		assert(pg_prove_substitution_lift(&typing, sigma, source_extension, q) == lifted);
		assert(!pg_prove_substitution_lift(&typing, sigma, source_extension, y));
		assert(!pg_prove_substitution_lift(&typing, sigma, destination, q));
		assert(!pg_prove_substitution_lift(&typing, sigma, source_extension, NULL));
	}
	assert(typing.context_lifts.count == lift_count && typing.proofs.count == lift_proofs);
	/* A descriptive lift is checked by the same rule as an explicit lift. */
	const struct pg_object *fresh = pg_binder(graph);
	const struct pg_context_map *raw_lift = pg_context_map_lift(&typing,
		pg_evidence_context_map(sigma), pg_evidence_context(source_extension), fresh);
	assert(raw_lift);
	const struct pg_evidence *checked = pg_prove_context_map(&typing, raw_lift);
	assert(checked && pg_evidence_context_map(checked) == raw_lift);
	assert(pg_prove_substitution_lift(&typing, sigma, source_extension, fresh) == checked);
	const struct pg_occurrence *free_image = raw_lift->images[1];
	assert(pg_occurrence_unproject(&typing, free_image, raw_lift->destination) == free_image);
	assert(pg_occurrence_unproject(&typing, free_image, pg_evidence_context(destination)) ==
		pg_evidence_subject(destination_y));
	assert(!pg_occurrence_unproject(&typing, raw_lift->images[2], pg_evidence_context(destination)));
	/* A valid map need not have been produced by a retained lift request.
	 * Only an unchecked destination needs context formation; a checked one
	 * reuses the prefix evidence without speculative structural lifting. */
	for (unsigned known = 0; known < 2; ++known) {
		const struct pg_context *described_scope = pg_context_bind(&typing, pg_evidence_context(destination),
			pg_binder(graph), pg_reference(graph, b), PG_JUDGEMENT_VALUE);
		if (known) assert(pg_evidence_context(pg_prove_context_extension(&typing, destination,
			described_scope->binder, pg_prove_classifier(&typing, destination, destination_y))) == described_scope);
		const struct pg_context_map *described_projection = pg_context_map_projection(&typing,
			pg_evidence_context(destination), described_scope);
		const struct pg_occurrence *described_images[] = {
			pg_occurrence_projection(&typing, described_projection, pg_evidence_subject(destination_b)),
			pg_occurrence_projection(&typing, described_projection, pg_evidence_subject(destination_y)),
			pg_occurrence(&typing, PG_JUDGEMENT_VALUE, described_scope,
				pg_reference(graph, described_scope->binder), described_scope->declared_type, NULL, 0, NULL)
		};
		size_t before_described_lift = typing.context_lifts.count, before_described_proofs = typing.proofs.count;
		const struct pg_context_map *described_map = pg_context_map(&typing,
			pg_evidence_context(source_extension), described_scope, 3, described_images);
		assert(described_map && typing.context_lifts.count == before_described_lift);
		assert(typing.proofs.count == before_described_proofs);
		const struct pg_evidence *described = pg_prove_context_map(&typing, described_map);
		assert(described && pg_evidence_context_map(described) == described_map);
		assert(pg_evidence_context(pg_evidence_premise(described, 1)) == described_scope);
		if (known) assert(typing.context_lifts.count == before_described_lift);
		const struct pg_evidence *selected = pg_prove_substitution_lift(&typing,
			sigma, source_extension, described_scope->binder);
		assert(selected && pg_evidence_context_map(selected) == pg_evidence_context_map(described));
		assert(pg_evidence_subject(pg_context_declared_input(&typing, pg_evidence_premise(selected, 1))) ==
			pg_evidence_subject(pg_prove_reindex(&typing, sigma, pg_context_declared_input(&typing, source_extension))));
		if (!known) assert(selected == described);
		reconstruct_derivation(&typing, described);
		assert(!pg_prove_context_map(NULL, described_map));
	}
	const struct pg_occurrence *wrong_variable = pg_occurrence_boundary(&typing,
		free_image, PG_JUDGEMENT_VALUE, pg_evidence_subject(universe)->core);
	assert(wrong_variable && !pg_occurrence_unproject(&typing, wrong_variable, pg_evidence_context(destination)));
	const struct pg_context *wrong_scope = pg_context_bind(&typing, pg_evidence_context(destination),
		pg_binder(graph), pg_evidence_subject(universe)->core, PG_JUDGEMENT_VALUE);
	const struct pg_context_map *weakening = pg_context_map_projection(&typing, pg_evidence_context(destination), wrong_scope);
	const struct pg_occurrence *wrong_images[] = {
		pg_occurrence_projection(&typing, weakening, pg_evidence_subject(destination_b)),
		pg_occurrence_projection(&typing, weakening, pg_evidence_subject(destination_y)),
		pg_occurrence(&typing, PG_JUDGEMENT_VALUE, wrong_scope,
			pg_reference(graph, wrong_scope->binder), wrong_scope->declared_type, NULL, 0, NULL)
	};
	const struct pg_context_map *wrong_lift = pg_context_map(&typing,
		pg_evidence_context(source_extension), wrong_scope, 3, wrong_images);
	assert(wrong_lift && !pg_prove_context_map(&typing, wrong_lift));
	assert(pg_evidence_context(pg_prove_context_extension(&typing, destination, wrong_scope->binder,
		pg_prove_projection(&typing, destination, universe))) == wrong_scope);
	lift_count = typing.context_lifts.count;
	assert(!pg_prove_context_map(&typing, wrong_lift));
	assert(typing.context_lifts.count == lift_count);
	size_t lifted_proofs = typing.proofs.count, lifted_subjects = typing.occurrences.count;
	assert(pg_prove_context_map(&typing, raw_lift) == checked);
	assert(typing.proofs.count == lifted_proofs && typing.occurrences.count == lifted_subjects);
	const struct pg_evidence *a_extended = pg_prove_variable(&typing, source_extension, a);
	const struct pg_evidence *fa_extended = pg_prove_return_type(&typing, a_extended);
	const struct pg_evidence *paired = pg_prove_substitution_pair(&typing, sigma, source_extension, destination_y);
	assert(paired);
	assert(pg_prove_substitution_extend(&typing, sigma, source_extension, 1, &destination_y) == paired);
	assert(!pg_prove_substitution_extend(&typing, sigma, source_extension, 0, NULL));
	const struct pg_evidence *lift_images[] = {
		pg_substitution_image_at(&typing, lifted, 0), pg_substitution_image_at(&typing, lifted, 1),
		pg_substitution_image_at(&typing, lifted, 2)
	};
	const struct pg_evidence *flat_lift = pg_prove_substitution(&typing, source_extension, pg_evidence_premise(lifted, 1), 3, lift_images);
	assert(flat_lift != lifted && pg_evidence_context_map(flat_lift) == pg_evidence_context_map(lifted));
	const struct pg_evidence *fa_instance = pg_prove_reindex(&typing, paired, fa_extended);
	assert(fa_instance && pg_evidence_judgement(fa_instance) == PG_JUDGEMENT_COMPUTATION_TYPE);
	assert(pg_evidence_subject(fa_instance)->core == pg_return_type(graph, pg_reference(graph, b)));
	const struct pg_evidence *ufa_extended = pg_prove_thunk_type(&typing, fa_extended);
	const struct pg_evidence *ufa_instance = pg_prove_reindex(&typing, paired, ufa_extended);
	assert(ufa_instance && pg_evidence_judgement(ufa_instance) == PG_JUDGEMENT_VALUE_TYPE);
	assert(pg_evidence_subject(ufa_instance)->core == pg_thunk_type(graph, pg_evidence_subject(fa_instance)->core));
	const struct pg_evidence *source_pi = pg_prove_pi(&typing, source_extension, fa_extended);
	assert(pg_occurrence_scoped_input(pg_evidence_subject(source_pi), 1) == pg_evidence_subject(fa_extended));
	assert(pg_evidence_subject(source_pi)->operands[0] == pg_evidence_subject(pg_prove_value_type(&typing, a_in_source)));
	const struct pg_evidence *source_lambda = pg_prove_lambda(&typing, source_pi,
		pg_prove_return(&typing, source_p));
	assert(source_lambda);
	const struct pg_evidence *same_images[] = {a_in_source, source_x};
	const struct pg_evidence *same_scope = pg_prove_substitution(&typing, source, source, 2, same_images);
	assert(same_scope);
	size_t unchanged_terms = graph->terms.count;
	const struct pg_evidence *unchanged_lambda = pg_prove_reindex(&typing, same_scope, source_lambda);
	assert(unchanged_lambda && pg_evidence_rule(unchanged_lambda) == PG_REINDEX);
	assert(pg_evidence_subject(unchanged_lambda) == pg_evidence_subject(source_lambda));
	assert(pg_evidence_classifier(unchanged_lambda) == pg_evidence_classifier(source_lambda));
	assert(pg_evidence_premise(unchanged_lambda, 0) == same_scope);
	assert(pg_evidence_premise(unchanged_lambda, 1) == source_lambda);
	assert(graph->terms.count == unchanged_terms);
	pending_proofs = typing.proofs.count;
	split = pg_occurrence_action_request(&typing, map, pg_evidence_subject(source_lambda));
	assert(pg_occurrence_action_advance(split, 1) == PG_SUBSTITUTION_PENDING);
	assert(!pg_occurrence_action_result(split));
	assert(typing.proofs.count == pending_proofs);
	assert(pg_occurrence_action_request(&typing, map, pg_evidence_subject(source_lambda)) == split);
	const struct pg_evidence *moved_lambda = pg_prove_reindex(&typing, sigma, source_lambda);
	assert(pg_occurrence_action_advance(split, 0) == PG_SUBSTITUTION_DONE);
	assert(pg_occurrence_action_result(split) == pg_evidence_subject(moved_lambda));
	assert(pg_evidence_subject(moved_lambda)->annotation);
	assert(pg_evidence_subject(moved_lambda)->annotation == pg_reference(graph, b));
	const struct pg_evidence *moved_pi = pg_prove_reindex(&typing, sigma, source_pi);
	assert(!pg_occurrence_scoped_input(pg_evidence_subject(moved_pi), 1));
	const struct pg_evidence *codomain = pg_prove_pi_codomain(&typing, moved_pi, destination_y);
	assert(codomain && pg_evidence_subject(codomain)->core == pg_return_type(graph, pg_reference(graph, b)));
	assert(pg_evidence_classifier(codomain) == pg_evidence_classifier(moved_pi));
	assert(!pg_prove_pi_codomain(&typing, moved_pi, destination_b));
	assert(!pg_prove_pi_codomain(&typing, moved_pi, source_x));
	assert(!pg_prove_pi_codomain(&typing, source_x, destination_y));
	const struct pg_evidence *source_upi = pg_prove_thunk_type(&typing, source_pi);
	const struct pg_evidence *moved_upi = pg_prove_reindex(&typing, sigma, source_upi);
	const struct pg_evidence *content = pg_prove_thunk_content(&typing, moved_upi);
	assert(content && pg_alpha_equal(pg_evidence_subject(content)->core, pg_evidence_subject(moved_pi)->core) == 1);
	assert(!pg_prove_thunk_content(&typing, moved_pi));
	assert(!pg_prove_thunk_content(&typing, universe));
	const struct pg_object *f = pg_binder(graph), *g = pg_binder(graph);
	const struct pg_evidence *function_context = pg_prove_context_extension(&typing, source, f, source_upi);
	const struct pg_evidence *function_lift = pg_prove_substitution_lift(&typing, sigma, function_context, g);
	assert(function_lift);
	const struct pg_evidence *alternate_lift = pg_prove_substitution_lift(&typing, alternate, function_context, g);
	assert(alternate_lift && alternate_lift != function_lift);
	assert(pg_evidence_context_map(alternate_lift) == pg_evidence_context_map(function_lift));
	assert(pg_evidence_subject(pg_substitution_image_at(&typing, alternate_lift, 0)) ==
		pg_evidence_context_map(alternate_lift)->images[0]);
	assert(pg_evidence_premise(alternate_lift, 2) != pg_evidence_premise(function_lift, 2));
	reconstruct_derivation(&typing, alternate_lift);
	const struct pg_evidence *fresh_alternate_lift = pg_prove_substitution_lift(&typing,
		alternate, function_context, pg_binder(graph));
	assert(fresh_alternate_lift && pg_prove_context_map(&typing,
		pg_evidence_context_map(fresh_alternate_lift)) == fresh_alternate_lift);
	/* Image checking follows the retained typed map in a fresh destination. */
	assert(pg_evidence_subject(pg_substitution_image_at(&typing, fresh_alternate_lift, 0)) ==
		pg_evidence_context_map(fresh_alternate_lift)->images[0]);
	/* Extending an accepted map must not freshen Pi binders in its prefix. */
	const struct pg_evidence *function_destination = pg_evidence_premise(function_lift, 1);
	const struct pg_evidence *extended_universe = pg_prove_projection(&typing, function_context, universe);
	const struct pg_evidence *last_context = pg_prove_context_extension(&typing,
		function_context, pg_binder(graph), extended_universe);
	const struct pg_evidence *last_image = pg_prove_variable(&typing, function_destination, b);
	const struct pg_evidence *expected_last = pg_prove_reindex(&typing, function_lift, extended_universe);
	assert(last_context && last_image && expected_last);
	size_t prefix_terms = graph->terms.count, prefix_proofs = typing.proofs.count;
	const struct pg_evidence *last_pair = pg_prove_substitution_pair(&typing, function_lift, last_context, last_image);
	assert(last_pair);
	assert(graph->terms.count == prefix_terms);
	assert(typing.proofs.count == prefix_proofs + 1);
	const struct pg_evidence *last_images[] = {
		pg_substitution_image_at(&typing, function_lift, 0), pg_substitution_image_at(&typing, function_lift, 1),
		pg_substitution_image_at(&typing, function_lift, 2), last_image
	};
	const struct pg_evidence *flat_last = pg_prove_substitution(&typing, last_context, function_destination, 4, last_images);
	assert(flat_last != last_pair && pg_evidence_context_map(flat_last) == pg_evidence_context_map(last_pair));
	assert(pg_substitution_image_at(&typing, last_pair, 2) == pg_substitution_image_at(&typing, function_lift, 2));
	size_t term_count = graph->terms.count;
	size_t proof_count = typing.proofs.count;
	for (size_t i = 0; i < 100; ++i) {
		assert(pg_prove_substitution_pair(&typing, type_pair, source, destination_y) == sigma_pair);
		assert(pg_prove_substitution_pair(&typing, sigma, source_extension, destination_y) == paired);
		assert(pg_prove_reindex(&typing, sigma, source_pi) == moved_pi);
		assert(pg_prove_reindex(&typing, sigma, source_upi) == moved_upi);
		assert(pg_prove_substitution_lift(&typing, sigma, function_context, g) == function_lift);
	}
	assert(graph->terms.count == term_count);
	assert(typing.proofs.count == proof_count);
	const struct pg_evidence *records[] = {sigma, paired, moved_pi, moved_upi, content, codomain, function_lift, last_pair};
	for (size_t i = 0; i < sizeof(records) / sizeof(*records); ++i)
		reconstruct_derivation(&typing, records[i]);
	/* Each extension retains one prefix edge, even across long telescopes.
	 * Image lookup does not reconstruct that receipt chain. */
	const struct pg_evidence *dag = alternate, *dag_scope = source;
	for (size_t i = 0; i < 128; ++i) {
		dag_scope = pg_prove_context_extension(&typing, dag_scope, pg_binder(graph),
			pg_prove_projection(&typing, dag_scope, universe));
		const struct pg_evidence *prefix = dag;
		size_t before = typing.proofs.count;
		dag = pg_prove_substitution_pair(&typing, prefix, dag_scope, destination_b);
		assert(dag && typing.proofs.count == before + 1);
		assert(pg_evidence_premise_count(dag) == 4 && pg_evidence_premise(dag, 2) == prefix);
		assert(pg_prove_substitution_pair(&typing, prefix, dag_scope, destination_b) == dag);
	}
	assert(pg_substitution_image_at(&typing, dag, 0) == destination_b);
	assert(pg_substitution_image_at(&typing, dag, 1) == destination_y);
	assert(pg_substitution_image_at(&typing, dag, 129) == destination_b);
	assert(!pg_substitution_image_at(&typing, dag, 130));
	assert(!pg_substitution_image_at(&typing, dag, SIZE_MAX));
	struct pg_graph scratch = {0};
	proof_count = typing.proofs.count;
	const struct pg_evidence *const *same_scope_images = pg_substitution_images(&typing, dag, &scratch);
	assert(same_scope_images && same_scope_images[0] == destination_b && same_scope_images[1] == destination_y);
	for (size_t i = 2; i < 130; ++i) assert(same_scope_images[i] == destination_b);
	assert(typing.proofs.count == proof_count);
	pg_graph_destroy(&scratch);
	const struct pg_evidence *destinations[64];
	for (size_t i = 0; i < 64; ++i) {
		dag_scope = pg_prove_context_extension(&typing, dag_scope, pg_binder(graph),
			pg_prove_projection(&typing, dag_scope, universe));
		const struct pg_evidence *prefix = dag;
		dag = pg_prove_substitution_lift(&typing, prefix, dag_scope, pg_binder(graph));
		assert(dag && pg_evidence_premise_count(dag) == 4 && pg_evidence_premise(dag, 2) == prefix);
		destinations[i] = pg_evidence_premise(dag, 1);
	}
	/* Lookup must work before the old prefix-history receipt is constructed. */
	const struct pg_evidence *typed_image = pg_substitution_image_at(&typing, dag, 0);
	assert(pg_evidence_subject(typed_image) == pg_evidence_context_map(dag)->images[0]);
	const struct pg_evidence *expected_image = alternate_b;
	for (size_t i = 0; i < 64; ++i)
		expected_image = pg_prove_projection(&typing, destinations[i], expected_image);
	assert(pg_substitution_image_at(&typing, dag, 0) == typed_image);
	assert(pg_evidence_subject(typed_image) == pg_evidence_subject(expected_image));
	assert(pg_evidence_subject(expected_image) == pg_evidence_context_map(dag)->images[0]);
	const struct pg_evidence *const *dag_images = pg_substitution_images(&typing, dag, &scratch);
	assert(dag_images && pg_evidence_subject(dag_images[0]) == pg_evidence_subject(expected_image));
	proof_count = typing.proofs.count;
	for (size_t i = 0; i < pg_evidence_context_map(dag)->count; ++i) {
		assert(pg_evidence_subject(dag_images[i]) == pg_evidence_context_map(dag)->images[i]);
		assert(dag_images[i] == pg_substitution_image_at(&typing, dag, i));
	}
	assert(typing.proofs.count == proof_count);
	pg_graph_destroy(&scratch);
	reconstruct_derivation(&typing, dag);
	assert(!pg_prove_substitution_extension(&typing, dag_scope, source, dag, 0, (struct pg_evidence_inputs){.owner = NULL}));
	assert(!pg_prove_substitution_extension(&typing, source, destination, source, 0, (struct pg_evidence_inputs){.owner = NULL}));
	assert(!pg_prove_substitution_extension(&typing, source, destination, dag, 0, (struct pg_evidence_inputs){.owner = NULL}));
	/* Missing mapped origins still need ordered checking, even when most
	 * structural requests can use already accepted prerequisites directly. */
	const struct pg_evidence *chain_scope = empty;
	const struct pg_evidence *chain_root = pg_prove_return(&typing,
		pg_prove_type_value(&typing, pg_prove_universe(&typing, empty, 0)));
	const struct pg_occurrence *chain = pg_evidence_subject(chain_root);
	for (size_t i = 0; i < 16; ++i) {
		chain_scope = pg_prove_context_extension(&typing, chain_scope, pg_binder(graph),
			pg_prove_universe(&typing, chain_scope, 0));
		chain = pg_occurrence_weaken(&typing, pg_evidence_context(chain_scope), chain);
		assert(chain && !pg_evidence_for_subject(&typing, chain, NULL));
	}
	const struct pg_evidence *chain_proof = pg_prove_structural_subject(&typing, chain);
	assert(chain_proof && pg_evidence_subject(chain_proof) == chain);
	reconstruct_derivation(&typing, chain_proof);
	proof_count = typing.proofs.count;
	assert(pg_prove_structural_subject(&typing, chain) == chain_proof);
	assert(!pg_prove_structural_subject(&typing, pg_occurrence_boundary(&typing,
		chain, PG_JUDGEMENT_COMPUTATION, pg_universe(graph, 4))));
	assert(typing.proofs.count == proof_count);
	pg_typing_destroy(&typing);
	for (size_t n = 0; n < 7; ++n)
		for (size_t i = 0; i < 2; ++i)
			assert(pg_evidence_premise(mapped_receipts[n], i) == mapped_inputs[n][i]);
	for (size_t n = 0; n < 8; ++n)
		for (size_t i = 0; i < map_arities[n]; ++i)
			assert(pg_evidence_premise(map_receipts[n], i) == map_inputs[n][i]);
	puts("typed substitution: dependent declarations, simultaneous images and shared premise DAG passed");
}

static void family_instance_test(struct pg_graph *graph)
{
	struct pg_typing typing;
	assert(pg_typing_init(&typing, graph) == 0);
	const struct pg_evidence *empty = pg_prove_empty_context(&typing);
	const struct pg_evidence *u1 = pg_prove_universe(&typing, empty, 1);
	const struct pg_evidence *u0 = pg_prove_universe(&typing, empty, 0);
	const struct pg_evidence *indices = pg_prove_context_extension(&typing, empty, pg_binder(graph), u0);
	const struct pg_object *f = pg_binder(graph), *g = pg_binder(graph);
	const struct pg_evidence *family_scope = pg_prove_family_context_extension(&typing, empty, f,
		indices, pg_prove_universe(&typing, indices, 0));
	assert(family_scope && pg_evidence_context(family_scope)->judgement == PG_JUDGEMENT_TYPE_FAMILY);
	const struct pg_evidence *family_variable = pg_prove_variable(&typing, family_scope, f);
	assert(pg_evidence_judgement(family_variable) == PG_JUDGEMENT_TYPE_FAMILY);
	const struct pg_evidence *family_pi = pg_prove_pi(&typing, family_scope,
		pg_prove_return_type(&typing, pg_prove_universe(&typing, family_scope, 0)));
	assert(family_pi && pg_evidence_subject(family_pi)->operands[0] ==
		pg_evidence_subject(pg_prove_universe(&typing, indices, 0)));
	assert(pg_evidence_subject(family_pi)->operand_count == 3);
	assert(pg_evidence_subject(family_pi)->operands[2] == pg_evidence_subject(u0));
	/* Same raw telescope, but a deliberately larger selected domain bound.
	 * The Pi must retain that formation, not the first context admission. */
	const struct pg_evidence *wide_scope = pg_prove_context_extension(&typing, empty, pg_binder(graph),
		pg_prove_universe(&typing, empty, 3));
	const struct pg_evidence *wide_pi = pg_prove_pi(&typing, wide_scope,
		pg_prove_return_type(&typing, pg_prove_projection(&typing, wide_scope, u0)));
	const struct pg_evidence *wide_domain = pg_prove_return_content(&typing,
		pg_prove_pi_constant_codomain(&typing, wide_pi));
	const struct pg_evidence *wide_indices = pg_prove_context_extension(&typing, empty,
		pg_evidence_context(indices)->binder, wide_domain);
	assert(wide_indices != indices && pg_evidence_context(wide_indices) == pg_evidence_context(indices));
	const struct pg_evidence *wide_family = pg_prove_family_context_extension(&typing, empty, f,
		wide_indices, pg_prove_universe(&typing, wide_indices, 0));
	assert(wide_family != family_scope && pg_evidence_context(wide_family) == pg_evidence_context(family_scope));
	const struct pg_evidence *wide_family_pi = pg_prove_pi(&typing, wide_family,
		pg_prove_return_type(&typing, pg_prove_universe(&typing, wide_family, 0)));
	assert(wide_family_pi && pg_evidence_subject(wide_family_pi)->core == pg_evidence_subject(family_pi)->core);
	assert(pg_evidence_classifier(wide_family_pi) == pg_universe(graph, 4));
	assert(pg_evidence_classifier(family_pi) == pg_universe(graph, 1));
	assert(pg_evidence_subject(wide_family_pi)->operands[2] == pg_evidence_subject(wide_domain));
	reconstruct_derivation(&typing, wide_family_pi);
	const struct pg_evidence *logical = pg_prove_family_abstraction(&typing, family_scope,
		pg_prove_universe(&typing, family_scope, 0));
	const struct pg_evidence *wide_logical = pg_prove_family_abstraction(&typing, wide_family,
		pg_prove_universe(&typing, wide_family, 0));
	assert(logical && wide_logical && pg_evidence_subject(logical) != pg_evidence_subject(wide_logical));
	assert(pg_evidence_subject(logical)->core == pg_evidence_subject(wide_logical)->core);
	assert(pg_evidence_classifier(logical) == pg_evidence_classifier(wide_logical));
	assert(pg_evidence_subject(wide_logical)->operands[2] == pg_evidence_subject(wide_domain));
	reconstruct_derivation(&typing, wide_logical);
	const struct pg_evidence *logical_variants[] = {logical, wide_logical};
	const struct pg_evidence *scope_variants[] = {family_scope, wide_family};
	const struct pg_evidence *parameter_ambient = pg_prove_context_extension(&typing, empty, pg_binder(graph), u0);
	for (size_t i = 0; i < 2; ++i) {
		struct pg_typed_query *query = pg_family_parameter_request(&typing, logical_variants[i], 0);
		assert(query && !pg_typed_query_advance(query, 0));
		while (!pg_typed_query_advance(query, 1)) assert(pg_typed_query_steps(query) < 10000);
		assert(pg_typed_query_result(query) == scope_variants[i]);
		const struct pg_evidence *mapped = pg_prove_projection(&typing, parameter_ambient, logical_variants[i]);
		query = pg_family_parameter_request(&typing, mapped, 0);
		while (!pg_typed_query_advance(query, 1)) assert(pg_typed_query_steps(query) < 10000);
		const struct pg_evidence *selected = pg_typed_query_result(query);
		assert(selected && pg_evidence_rule(selected) == PG_CONTEXT_FAMILY_EXTEND);
		const struct pg_evidence *selected_domain = pg_context_declared_input(&typing,
			pg_context_indices_input(&typing, selected));
		assert(pg_evidence_classifier(selected_domain) == pg_universe(graph, i ? 4 : 1));
		const struct pg_evidence *variable = pg_prove_variable(&typing, scope_variants[i], f);
		const struct pg_evidence *destination = pg_prove_context_extension(&typing,
			scope_variants[i], pg_binder(graph), pg_prove_universe(&typing, scope_variants[i], 0));
		const struct pg_evidence *map = pg_prove_substitution_projection(&typing, scope_variants[i], destination);
		const struct pg_evidence *variable_forms[] = {variable,
			pg_prove_projection(&typing, destination, variable), pg_prove_reindex(&typing, map, variable)};
		for (size_t j = 0; j < 3; ++j) {
			query = pg_family_parameter_request(&typing, variable_forms[j], 0);
			while (!pg_typed_query_advance(query, 1)) assert(pg_typed_query_steps(query) < 10000);
			selected = pg_typed_query_result(query);
			assert(selected);
			selected_domain = pg_context_declared_input(&typing, selected);
			assert(pg_evidence_classifier(selected_domain) == pg_universe(graph, i ? 4 : 1));
		}
	}
	/* Formation choice is input to lifting, not a property of raw Context
	 * identity. Exercise both admission orders and nested family indices. */
	const struct pg_object *nested_binder = pg_binder(graph);
	const struct pg_evidence *variants[3][2] = {{indices, wide_indices}, {family_scope, wide_family}, {
		pg_prove_family_context_extension(&typing, empty, nested_binder, family_scope,
			pg_prove_universe(&typing, family_scope, 0)),
		pg_prove_family_context_extension(&typing, empty, nested_binder, wide_family,
			pg_prove_universe(&typing, wide_family, 0))}};
	const struct pg_evidence *identity_map = pg_prove_substitution_projection(&typing, empty, empty);
	for (size_t kind = 0; kind < 3; ++kind) for (size_t first = 0; first < 2; ++first) {
		const struct pg_object *binder = pg_binder(graph);
		const struct pg_evidence *maps[2], *destinations[2];
		struct pg_typed_query *queries[2];
		for (size_t i = 0; i < 2; ++i) {
			queries[i] = pg_substitution_lift_request(&typing, identity_map, variants[kind][i], binder);
			assert(queries[i] && !pg_typed_query_advance(queries[i], 0) && !pg_typed_query_steps(queries[i]));
		}
		assert(queries[0] != queries[1]);
		for (size_t step = 0; step < 2; ++step) {
			size_t i = first ^ step;
			if (!step) assert(!pg_typed_query_advance(queries[i ^ 1], 1));
			while (!pg_typed_query_advance(queries[i], first ? 64 : 1))
				assert(pg_typed_query_steps(queries[i]) < 1000);
			maps[i] = pg_typed_query_result(queries[i]);
			assert(maps[i]);
			destinations[i] = pg_evidence_premise(maps[i], 1);
			const struct pg_evidence *pi = pg_prove_pi(&typing, destinations[i],
				pg_prove_return_type(&typing, pg_prove_universe(&typing, destinations[i], 0)));
			assert(pi && pg_evidence_classifier(pi) == pg_universe(graph, i ? 4 : 1));
			reconstruct_derivation(&typing, maps[i]);
		}
		assert(pg_evidence_context_map(maps[0]) == pg_evidence_context_map(maps[1]));
		assert(pg_evidence_scope(destinations[0]) != pg_evidence_scope(destinations[1]));
		size_t proofs = typing.proofs.count, scopes = typing.scopes.count;
		size_t terms = graph->terms.count, occurrences = typing.occurrences.count;
		size_t requests = typing.typed_queries.count;
		uint64_t steps[] = {pg_typed_query_steps(queries[0]), pg_typed_query_steps(queries[1])};
		for (size_t i = 0; i < 16; ++i)
			assert(pg_prove_substitution_lift(&typing, identity_map, variants[kind][i % 2], binder) == maps[i % 2]);
		assert(typing.proofs.count == proofs && typing.scopes.count == scopes);
		assert(graph->terms.count == terms && typing.occurrences.count == occurrences);
		assert(typing.typed_queries.count == requests);
		assert(pg_typed_query_steps(queries[0]) == steps[0] && pg_typed_query_steps(queries[1]) == steps[1]);
	}
	const struct pg_context_map *empty_map = pg_context_map_projection(&typing, NULL, NULL);
	size_t evidence_before_lift = typing.proofs.count;
	const struct pg_context_map *lift = pg_context_map_lift(&typing, empty_map, pg_evidence_context(family_scope), g);
	assert(lift && lift->destination->judgement == PG_JUDGEMENT_TYPE_FAMILY);
	assert(lift->images[0]->judgement == PG_JUDGEMENT_TYPE_FAMILY);
	assert(lift->images[0]->core == pg_reference(graph, g));
	assert(pg_alpha_equal(lift->destination->declared_type, pg_evidence_context(family_scope)->declared_type) == 1);
	assert(typing.proofs.count == evidence_before_lift);
	const struct pg_evidence *checked_lift = pg_prove_substitution_lift(&typing,
		pg_prove_substitution_projection(&typing, empty, empty), family_scope, g);
	/* Both layers use one signature telescope, including its binder pointers. */
	assert(checked_lift && pg_evidence_context(checked_lift)->binder == g);
	assert(pg_evidence_context(checked_lift)->judgement == PG_JUDGEMENT_TYPE_FAMILY);
	assert(pg_alpha_equal(pg_evidence_context(checked_lift)->declared_type, lift->destination->declared_type) == 1);
	assert(pg_evidence_context_map(checked_lift) == lift);
	const struct pg_evidence *checked_wide_lift = pg_prove_substitution_lift(&typing,
		pg_prove_substitution_projection(&typing, empty, empty), wide_family, g);
	assert(checked_wide_lift && pg_evidence_context_map(checked_wide_lift) == lift);
	const struct pg_evidence *lifted_wide_indices = pg_context_indices_input(&typing,
		pg_evidence_premise(checked_wide_lift, 1));
	assert(pg_evidence_classifier(pg_context_declared_input(&typing, lifted_wide_indices)) ==
		pg_evidence_classifier(wide_domain));
	assert(pg_evidence_context(family_scope)->indices == pg_evidence_context(indices));
	const struct pg_evidence *outer = pg_prove_family_context_extension(&typing, empty, pg_binder(graph),
		family_scope, pg_prove_universe(&typing, family_scope, 0));
	const struct pg_context_map *prefix_map = pg_context_map_projection(&typing, NULL, pg_evidence_context(indices));
	const struct pg_object *outer_binder = pg_binder(graph);
	evidence_before_lift = typing.proofs.count;
	struct pg_context_lift *nested_work = pg_context_lift_request(&typing, prefix_map, pg_evidence_context(outer), outer_binder);
	size_t before_steps = graph->terms.count;
	assert(nested_work && pg_context_lift_advance(nested_work, 0) == PG_SUBSTITUTION_PENDING);
	assert(graph->terms.count == before_steps && !pg_context_lift_steps(nested_work));
	size_t free_before = free_wait_count(&typing);
	struct pg_context_lift *inner_work = pg_context_lift_request(&typing, prefix_map,
		pg_evidence_context(family_scope), f);
	assert(pg_context_lift_advance(inner_work, 1) == PG_SUBSTITUTION_PENDING);
	while (pg_context_lift_advance(nested_work, 1) == PG_SUBSTITUTION_PENDING)
		assert(pg_context_lift_steps(nested_work) < 1000);
	assert(free_wait_count(&typing) == (free_before > 3 ? free_before : 3));
	struct pg_typing_wait *free_waits = typing.free_waits;
	assert(pg_context_lift_advance(inner_work, 0) == PG_SUBSTITUTION_DONE);
	assert(typing.free_waits == free_waits);
	const struct pg_context_map *nested_lift = pg_context_lift_result(nested_work);
	assert(nested_lift && typing.proofs.count == evidence_before_lift);
	const struct pg_context *nested = nested_lift->destination->indices;
	assert(nested && nested->indices && nested->indices->parent == pg_evidence_context(indices));
	assert(nested->indices->binder != pg_evidence_context(indices)->binder);
	const struct pg_evidence *nested_checked = pg_prove_context_map(&typing, nested_lift);
	assert(nested_checked && pg_evidence_context_map(nested_checked) == nested_lift);
	size_t terms_after_lift = graph->terms.count, proofs_after_lift = typing.proofs.count;
	uint64_t completed_steps = pg_context_lift_steps(nested_work);
	for (size_t i = 0; i < 10; ++i) {
		assert(pg_context_map_lift(&typing, prefix_map, pg_evidence_context(outer), outer_binder) == nested_lift);
		assert(pg_prove_context_map(&typing, nested_lift) == nested_checked);
		assert(pg_context_lift_request(&typing, prefix_map, pg_evidence_context(outer), outer_binder) == nested_work);
		assert(pg_context_lift_steps(nested_work) == completed_steps);
	}
	assert(graph->terms.count == terms_after_lift && typing.proofs.count == proofs_after_lift);
	reconstruct_derivation(&typing, nested_checked);
	struct pg_occurrence_input *family_body = pg_occurrence_input_mapped_request(&typing,
		pg_evidence_subject(family_pi), 1, prefix_map);
	evidence_before_lift = typing.proofs.count;
	while (pg_occurrence_input_advance(family_body, 1) == PG_INPUT_PENDING) {}
	const struct pg_occurrence *body_input = pg_occurrence_input_result(family_body);
	assert(body_input && body_input->context->parent == pg_evidence_context(indices));
	assert(typing.proofs.count == evidence_before_lift);
	assert(pg_prove_structural_subject(&typing, body_input));
	struct pg_occurrence_input *terminal_input = pg_occurrence_input_mapped_request(&typing,
		pg_evidence_subject(family_pi), 0, prefix_map);
	while (pg_occurrence_input_advance(terminal_input, 1) == PG_INPUT_PENDING) {}
	assert(pg_occurrence_input_result(terminal_input));
	assert(pg_occurrence_input_result(terminal_input)->context == body_input->context->indices);
	/* Independent consumers in either order share the allocation chosen by
	 * the same lift, including when one is still pending at the collision. */
	const struct pg_evidence *nested_pi = pg_prove_pi(&typing, outer,
		pg_prove_return_type(&typing, pg_prove_universe(&typing, outer, 0)));
	const struct pg_evidence *nested_logical = pg_prove_family_abstraction(&typing, outer,
		pg_prove_universe(&typing, outer, 0));
	const struct pg_evidence *bindings[] = {family_pi, nested_pi, logical, nested_logical};
	for (size_t variant = 0; variant < 8; ++variant) {
		size_t reverse = variant % 2;
		const struct pg_occurrence *pi_input = pg_evidence_subject(bindings[variant / 2]);
		size_t body_index = pi_input->judgement == PG_JUDGEMENT_TYPE_FAMILY ? 0 : 1;
		const struct pg_evidence *target_scope = pg_prove_context_extension(&typing, indices, pg_binder(graph),
			pg_prove_universe(&typing, indices, 0));
		const struct pg_context_map *base = pg_context_map_projection(&typing, NULL, pg_evidence_context(target_scope));
		struct pg_occurrence_input *requests[] = {
			pg_occurrence_input_mapped_request(&typing, pi_input, 1 - body_index, base),
			pg_occurrence_input_mapped_request(&typing, pi_input, body_index, base)
		};
		size_t before = typing.context_lifts.count;
		for (size_t step = 0; typing.context_lifts.count == before; ++step) {
			assert(step < 32);
			assert(pg_occurrence_input_advance(requests[reverse], 1) == PG_INPUT_PENDING);
		}
		while (pg_occurrence_input_advance(requests[!reverse], 1) == PG_INPUT_PENDING) {}
		while (pg_occurrence_input_advance(requests[reverse], 1) == PG_INPUT_PENDING) {}
		const struct pg_occurrence *terminal = pg_occurrence_input_result(requests[0]);
		const struct pg_occurrence *body = pg_occurrence_input_result(requests[1]);
		assert(terminal && body && terminal->context == body->context->indices);
		size_t contexts = typing.contexts.count, lifts = typing.context_lifts.count;
		assert(pg_occurrence_input_mapped_request(&typing, pi_input, 1 - body_index, base) == requests[0]);
		assert(pg_occurrence_input_advance(requests[0], 0) == PG_INPUT_READY);
		assert(typing.contexts.count == contexts && typing.context_lifts.count == lifts);
	}
	for (size_t i = 2; i < pg_evidence_subject(family_pi)->operand_count; ++i) {
		struct pg_occurrence_input *input = pg_occurrence_input_mapped_request(&typing,
			pg_evidence_subject(family_pi), i, prefix_map);
		evidence_before_lift = typing.proofs.count;
		while (pg_occurrence_input_advance(input, 1) == PG_INPUT_PENDING) {}
		assert(pg_occurrence_input_result(input));
		assert(pg_occurrence_input_result(input)->classifier == pg_evidence_subject(family_pi)->operands[i]->classifier);
		assert(typing.proofs.count == evidence_before_lift);
		assert(pg_occurrence_input_advance(input, 0) == PG_INPUT_READY);
	}
	struct pg_context invalid = *pg_evidence_context(family_scope);
	invalid.declared_type = pg_pi(graph, pg_evidence_subject(u0)->core, pg_binder(graph), pg_evidence_subject(u0)->core);
	const struct pg_context *wrong_signature = pg_context_intern(&typing, &invalid);
	assert(wrong_signature && !pg_context_lift_request(&typing, empty_map, wrong_signature, pg_binder(graph)));
	invalid.judgement = PG_JUDGEMENT_VALUE;
	assert(!pg_context_intern(&typing, &invalid));
	/* Every signature-local binder collides with the destination. The map
	 * checker must follow nested signature actions without another lift walk. */
	const struct pg_evidence *deep = family_scope, *ambient = empty;
	for (size_t i = 0; i < 64; ++i) {
		ambient = pg_prove_context_extension(&typing, ambient, pg_evidence_context(deep)->binder,
			pg_prove_universe(&typing, ambient, 0));
		deep = pg_prove_family_context_extension(&typing, empty, pg_binder(graph), deep,
			pg_prove_universe(&typing, deep, 0));
		assert(deep && ambient);
	}
	const struct pg_context_map *deep_base = pg_context_map_projection(&typing, NULL, pg_evidence_context(ambient));
	const struct pg_context_map *deep_map = pg_context_map_lift(&typing, deep_base, pg_evidence_context(deep), pg_binder(graph));
	const struct pg_evidence *deep_checked = pg_prove_context_map(&typing, deep_map);
	assert(deep_checked && pg_evidence_context_map(deep_checked) == deep_map);
	size_t checked_count = typing.proofs.count;
	assert(pg_prove_context_map(&typing, deep_map) == deep_checked && typing.proofs.count == checked_count);
	const struct pg_evidence *ambient_identity = pg_prove_substitution_projection(&typing, ambient, ambient);
	assert(ambient_identity && typing.proofs.count == checked_count + 1);
	/* Reading the canonical map does not eagerly create variable proofs. */
	assert(pg_evidence_context_map(ambient_identity)->count == 64);
	for (size_t i = 0; i < 64; ++i) assert(pg_substitution_image_at(&typing, ambient_identity, i));
	const struct pg_object *extra_binder = pg_binder(graph);
	const struct pg_evidence *extra_scope = pg_prove_context_extension(&typing, ambient, extra_binder,
		pg_prove_universe(&typing, ambient, 0));
	const struct pg_context_map *extra_map = pg_context_map_lift(&typing,
		pg_evidence_context_map(ambient_identity), pg_evidence_context(extra_scope), extra_binder);
	checked_count = typing.proofs.count;
	const struct pg_evidence *extra_checked = pg_prove_context_map(&typing, extra_map);
	assert(extra_checked && extra_checked == pg_prove_substitution_lift(&typing,
		ambient_identity, extra_scope, extra_binder));
	/* Structural lookup and explicit lifting use the same checked prefix,
	 * not competing variable/projection proofs for every prefix image. */
	assert(typing.proofs.count - checked_count <= 64 + 4);
	/* An already checked destination needs only checked images, not a proof
	 * of their strengthened prefix or a speculative signature lifting. */
	const struct pg_evidence *plain_source = pg_prove_context_extension(&typing, indices, pg_binder(graph),
		pg_prove_universe(&typing, indices, 0));
	const struct pg_object *a = pg_binder(graph), *b = pg_binder(graph);
	const struct pg_evidence *plain_prefix = pg_prove_context_extension(&typing, empty, a, u0);
	const struct pg_evidence *plain_destination = pg_prove_context_extension(&typing, plain_prefix, b,
		pg_prove_universe(&typing, plain_prefix, 0));
	const struct pg_occurrence *plain_images[] = {
		pg_evidence_subject(pg_prove_variable(&typing, plain_destination, a)),
		pg_evidence_subject(pg_prove_variable(&typing, plain_destination, b))
	};
	const struct pg_context_map *plain_map = pg_context_map(&typing,
		pg_evidence_context(plain_source), pg_evidence_context(plain_destination), 2, plain_images);
	size_t lift_count = typing.context_lifts.count;
	assert(pg_prove_context_map(&typing, plain_map));
	assert(typing.context_lifts.count == lift_count);
	const struct pg_evidence *value = pg_prove_type_value(&typing, u0);
	const struct pg_object *left = pg_binder(graph), *right = pg_binder(graph);
	const struct pg_evidence *left_scope = pg_prove_context_extension(&typing, empty, left, u1);
	const struct pg_evidence *boundary = pg_prove_context_extension(&typing, left_scope, right,
		pg_prove_projection(&typing, left_scope, u1));
	const struct pg_evidence *families[] = {
		pg_prove_value_type(&typing, pg_prove_variable(&typing, boundary, left)),
		pg_prove_value_type(&typing, pg_prove_variable(&typing, boundary, right))
	};
	const struct pg_evidence *sigma = pg_prove_substitution(&typing, empty, empty, 0, NULL);
	sigma = pg_prove_substitution_pair(&typing, sigma, left_scope, value);
	sigma = pg_prove_substitution_pair(&typing, sigma, boundary, value);
	assert(sigma);
	const struct pg_evidence *instances[2];
	for (size_t i = 0; i < 2; ++i) {
		instances[i] = pg_prove_reindex(&typing, sigma, families[i]);
		assert(instances[i]);
		assert(pg_evidence_judgement(instances[i]) == PG_JUDGEMENT_VALUE_TYPE);
		assert(pg_evidence_subject(instances[i])->core == pg_evidence_subject(u0)->core);
		assert(pg_evidence_premise(instances[i], 0) == sigma);
		assert(pg_evidence_premise(instances[i], 1) == families[i]);
	}
	/* Equal instances do not erase which family was selected. These are ordinary
	 * formations, not a certificate that either family is an Identity action. */
	assert(instances[0] != instances[1]);
	const struct pg_object *z = pg_binder(graph);
	const struct pg_evidence *target = pg_prove_context_extension(&typing, empty, z, u0);
	const struct pg_evidence *tau = pg_prove_substitution(&typing, empty, target, 0, NULL);
	const struct pg_evidence *composite = pg_prove_substitution_compose(&typing, sigma, tau);
	const struct pg_evidence *family = pg_prove_projection(&typing, boundary, u1);
	const struct pg_evidence *term = pg_prove_variable(&typing, boundary, left);
	const struct pg_evidence *action = pg_prove_family_action(&typing, family, term, sigma, sigma, 0, NULL);
	reconstruct_derivation(&typing, action);
	reconstruct_derivation(&typing, pg_evidence_premise(action, 0));
	const struct pg_evidence *u2 = pg_prove_universe(&typing, empty, 2);
	const struct pg_evidence *reflexivity = pg_prove_reflexivity(&typing, u2, pg_prove_type_value(&typing, u1));
	reconstruct_derivation(&typing, reflexivity);
	reconstruct_derivation(&typing, pg_evidence_for_subject(&typing, pg_evidence_subject(reflexivity)->type, NULL));
	for (unsigned side = PG_IDENTITY_RIGHT; side <= PG_IDENTITY_LEFT; ++side) {
		const struct pg_evidence *transport = pg_prove_identity_transport(&typing, reflexivity, value, side);
		const struct pg_evidence *lift = pg_prove_identity_lift(&typing, reflexivity, value, side);
		reconstruct_derivation(&typing, transport);
		reconstruct_derivation(&typing, pg_evidence_for_subject(&typing, pg_evidence_subject(transport)->type, NULL));
		reconstruct_derivation(&typing, lift);
		reconstruct_derivation(&typing, pg_evidence_for_subject(&typing, pg_evidence_subject(lift)->type, NULL));
		struct pg_derivation_parameters parameters;
		assert(pg_derivation_parameters(transport, &parameters) == 0);
		const struct pg_evidence *wrong_target = pg_prove_identity_endpoint_type(&typing,
			reflexivity, side == PG_IDENTITY_RIGHT ? PG_IDENTITY_LEFT_TYPE : PG_IDENTITY_RIGHT_TYPE);
		const struct pg_evidence *wrong[] = {wrong_target, reflexivity, value};
		/* Equal typed endpoints need no receipt-specific directional history. */
		assert(pg_evidence_subject(wrong_target) == pg_evidence_subject(transport)->type);
		assert(pg_prove_derivation(&typing, PG_IDENTITY_TRANSPORT, &parameters, 3, wrong) == transport);
	}
	for (size_t i = 0; i < 2; ++i) {
		const struct pg_evidence *direct = pg_prove_reindex(&typing, composite, families[i]);
		const struct pg_evidence *iterated = pg_prove_reindex(&typing, tau, instances[i]);
		assert(direct && iterated);
		assert(pg_evidence_subject(direct)->core == pg_evidence_subject(iterated)->core);
		assert(pg_evidence_classifier(direct) == pg_evidence_classifier(iterated));
		assert(pg_evidence_premise(iterated, 1) == instances[i]);
	}
	pg_typing_destroy(&typing);
	puts("family instances: chosen formation survives equal endpoints and iterated context action");
}

static void typed_restriction_test(struct pg_graph *graph)
{
	struct pg_typing typing;
	struct pg_dimensions dimensions;
	assert(pg_typing_init(&typing, graph) == 0);
	assert(pg_dimensions_init(&dimensions, graph) == 0);
	const struct pg_dimension_map *identity = pg_dimension_identity(&dimensions, 2);
	const struct pg_binding_cube *a_cube = pg_binding_cube(&dimensions, 2);
	const struct pg_binding_cube *x_cube = pg_binding_cube(&dimensions, 2);
	const struct pg_binding_face *a = pg_binding_face(&dimensions, a_cube, identity);
	const struct pg_binding_face *x = pg_binding_face(&dimensions, x_cube, identity);
	const struct pg_evidence *empty = pg_prove_empty_context(&typing);
	const struct pg_evidence *universe = pg_prove_universe(&typing, empty, 0);
	const struct pg_evidence *a_context = pg_prove_context_extension(&typing, empty, &a->variable, universe);
	const struct pg_evidence *a_type = pg_prove_variable(&typing, a_context, &a->variable);
	const struct pg_evidence *source = pg_prove_context_extension(&typing, a_context, &x->variable, a_type);
	const struct pg_evidence *source_x = pg_prove_variable(&typing, source, &x->variable);
	const struct pg_binding_face *bindings[] = {a, x};
	struct pg_coordinate edge_coordinates[] = {{PG_AXIS, 0}, {PG_ENDPOINT_ZERO, 0}};
	struct pg_coordinate vertex_coordinates[] = {{PG_ENDPOINT_ONE, 0}};
	const struct pg_dimension_map *edge = pg_dimension_map(&dimensions, 1, 2, edge_coordinates);
	const struct pg_dimension_map *vertex = pg_dimension_map(&dimensions, 0, 1, vertex_coordinates);
	const struct pg_evidence *edge_substitution = pg_context_restrict(&typing, &dimensions, source, edge, 2, bindings);
	assert(edge_substitution);
	const struct pg_binding_face *edge_a = pg_binding_restrict(&dimensions, a, edge);
	const struct pg_binding_face *edge_x = pg_binding_restrict(&dimensions, x, edge);
	const struct pg_evidence *edge_context = pg_evidence_premise(edge_substitution, 1);
	assert(pg_evidence_context(edge_context)->binder == &edge_x->variable);
	assert(pg_evidence_context(edge_context)->declared_type == pg_reference(graph, &edge_a->variable));
	const struct pg_evidence *edge_term = pg_prove_reindex(&typing, edge_substitution, source_x);
	assert(edge_term && pg_evidence_subject(edge_term)->core == pg_reference(graph, &edge_x->variable));
	assert(pg_evidence_classifier(edge_term) == pg_reference(graph, &edge_a->variable));
	const struct pg_binding_face *edge_bindings[] = {edge_a, edge_x};
	const struct pg_evidence *vertex_substitution = pg_context_restrict(&typing, &dimensions, edge_context, vertex, 2, edge_bindings);
	const struct pg_dimension_map *composite = pg_dimension_compose(&dimensions, edge, vertex);
	const struct pg_evidence *direct = pg_context_restrict(&typing, &dimensions, source, composite, 2, bindings);
	assert(vertex_substitution && direct);
	assert(pg_evidence_context(vertex_substitution) == pg_evidence_context(direct));
	const struct pg_evidence *twice = pg_prove_reindex(&typing, vertex_substitution, edge_term);
	const struct pg_evidence *once = pg_prove_reindex(&typing, direct, source_x);
	assert(once && twice && pg_evidence_subject(once)->core == pg_evidence_subject(twice)->core);
	assert(pg_evidence_classifier(once) == pg_evidence_classifier(twice));
	const struct pg_evidence *identity_substitution = pg_context_restrict(&typing, &dimensions, source, identity, 2, bindings);
	const struct pg_evidence *domain = pg_prove_variable(&typing, source, &a->variable);
	const struct pg_object *y = pg_binder(graph);
	const struct pg_evidence *body_context = pg_prove_context_extension(&typing, source, y, domain);
	const struct pg_evidence *body = pg_prove_return(&typing,
		pg_prove_variable(&typing, body_context, y));
	const struct pg_evidence *codomain = pg_prove_classifier(&typing, body_context, body);
	const struct pg_evidence *pi = pg_prove_pi(&typing, body_context, codomain);
	const struct pg_evidence *function = pg_prove_lambda(&typing, pi, body);
	const struct pg_evidence *application = pg_prove_application(&typing, function, source_x);
	assert(function && application);
	const struct pg_evidence *restricted_function = pg_prove_reindex(&typing, direct, function);
	const struct pg_evidence *restricted_application = pg_prove_reindex(&typing, direct, application);
	const struct pg_evidence *rebuilt_application = pg_prove_application(&typing, restricted_function, once);
	assert(restricted_application && rebuilt_application);
	assert(pg_alpha_equal(pg_evidence_subject(restricted_application)->core,
		pg_evidence_subject(rebuilt_application)->core) == 1);
	assert(pg_evidence_classifier(restricted_application) == pg_evidence_classifier(rebuilt_application));
	const struct pg_evidence *vertex_context = pg_evidence_premise(direct, 1);
	const struct pg_evidence *restricted_formation = pg_prove_classifier(&typing,
		vertex_context, restricted_application);
	assert(restricted_formation && pg_evidence_subject(restricted_formation)->core == pg_evidence_classifier(restricted_application));
	const struct pg_evidence *twice_function = pg_prove_reindex(&typing, vertex_substitution,
		pg_prove_reindex(&typing, edge_substitution, function));
	assert(twice_function);
	assert(pg_alpha_equal(pg_evidence_subject(twice_function)->core,
		pg_evidence_subject(restricted_function)->core) == 1);
	assert(pg_alpha_equal(pg_evidence_classifier(twice_function), pg_evidence_classifier(restricted_function)) == 1);
	/* Restrict the independently derived beta result, then compare execution.
	 * No Identity witness is inferred from this metatheoretic fixture. */
	const struct pg_evidence *beta_result = pg_prove_return(&typing, source_x);
	const struct pg_evidence *restricted_result = pg_prove_reindex(&typing, direct, beta_result);
	struct pg_eval machine;
	pg_computation_eval_init(&machine, graph, pg_evidence_subject(restricted_application)->core);
	assert(pg_eval_advance(&machine, 100) == PG_EVAL_WHNF);
	assert(pg_eval_readback(&machine, graph) == pg_evidence_subject(restricted_result)->core);
	assert(pg_evidence_classifier(restricted_result) == pg_evidence_classifier(restricted_application));
	pg_eval_destroy(&machine);
	const struct pg_evidence *total = pg_prove_return_contract(&typing, PG_TOTALITY_TOTAL, source_x);
	const struct pg_evidence *pure_value = pg_prove_total_pure_value(&typing, total);
	const struct pg_evidence *direct_value = pg_prove_reindex(&typing, direct, pure_value);
	const struct pg_evidence *twice_value = pg_prove_reindex(&typing, vertex_substitution,
		pg_prove_reindex(&typing, edge_substitution, pure_value));
	const struct pg_evidence *rebuilt_value = pg_prove_total_pure_value(&typing,
		pg_prove_reindex(&typing, direct, total));
	assert(direct_value && twice_value && rebuilt_value);
	assert(pg_alpha_equal(pg_evidence_subject(direct_value)->core, pg_evidence_subject(twice_value)->core) == 1);
	assert(pg_alpha_equal(pg_evidence_subject(direct_value)->core, pg_evidence_subject(rebuilt_value)->core) == 1);
	assert(pg_evidence_classifier(direct_value) == pg_evidence_classifier(rebuilt_value));
	pg_computation_eval_init(&machine, graph, pg_evidence_subject(direct_value)->core);
	assert(pg_eval_advance(&machine, 100) == PG_EVAL_WHNF);
	assert(pg_eval_readback(&machine, graph) == pg_evidence_subject(once)->core);
	pg_eval_destroy(&machine);
	assert(identity_substitution && pg_evidence_context(identity_substitution) == pg_evidence_context(source));
	assert(!pg_context_restrict(&typing, &dimensions, source, edge, 1, bindings));
	assert(!pg_context_restrict(&typing, &dimensions, source, edge, 2, edge_bindings));
	assert(!pg_context_restrict(&typing, &dimensions, source, vertex, 2, bindings));
	const struct pg_dimension_map *degeneracy = pg_dimension_map(&dimensions, 1, 0, NULL);
	assert(degeneracy && !pg_context_restrict(&typing, &dimensions, empty, degeneracy, 0, NULL));
	assert(pg_context_restrict(&typing, &dimensions, empty, vertex, 0, NULL));
	const struct pg_coordinate duplicated_axes[] = {{PG_AXIS, 0}, {PG_AXIS, 0}};
	const struct pg_dimension_map invalid_face = {2, 2, duplicated_axes};
	assert(!pg_context_restrict(&typing, &dimensions, source, &invalid_face, 2, bindings));
	pg_dimensions_destroy(&dimensions);
	pg_typing_destroy(&typing);
	puts("typed restriction: dependent context faces preserve classifiers and compose without new Identity axioms");
}

static const struct pg_term *request_whnf(struct pg_graph *graph,
	const struct pg_term *term, uint64_t chunk)
{
	struct pg_eval machine;
	pg_computation_eval_init(&machine, graph, term);
	while (pg_eval_advance(&machine, chunk) == PG_EVAL_PENDING) assert(machine.steps < 10000);
	assert(machine.status == PG_EVAL_WHNF);
	const struct pg_term *result = pg_eval_readback(&machine, graph);
	assert(result);
	pg_eval_destroy(&machine);
	return result;
}

static void fold_association_test(struct pg_graph *graph)
{
	static const struct pg_object_class operation_class = {"association-operation"};
	static const struct pg_object first = {PG_SEMANTIC_OBJECT, &operation_class};
	static const struct pg_object second = {PG_SEMANTIC_OBJECT, &operation_class};
	const struct pg_object *m = pg_binder(graph), *x = pg_binder(graph), *h = pg_binder(graph);
	const struct pg_term *vm = pg_reference(graph, m), *vx = pg_reference(graph, x);
	const struct pg_term *ret = pg_reference(graph, &pg_return_operation);
	const struct pg_term *answer = pg_reference(graph, pg_binder(graph));
	const struct pg_term *unit = pg_lambda(graph, x, pg_application(graph, ret, vx));
	const struct pg_term *k = pg_lambda(graph, x, pg_computation_request(graph, &second, vx, unit));
	const struct pg_term *last = pg_lambda(graph, x, pg_application(graph, ret, answer));
	const struct pg_term *left = pg_computation_fold(graph, pg_computation_fold(graph, vm, k, 0, NULL),
		pg_reference(graph, h), 0, NULL);
	const struct pg_term *composed = pg_lambda(graph, x,
		pg_computation_fold(graph, pg_application(graph, k, vx), last, 0, NULL));
	const struct pg_term *right = pg_computation_fold(graph, vm, composed, 0, NULL);
	left = pg_application(graph, pg_lambda(graph, h, left), last);
	struct pg_whnf_work work;
	struct pg_conversion comparison;
	assert(!pg_whnf_work_init(&work, graph));
	assert(!pg_conversion_init(&comparison, &work, left, right));
	assert(pg_conversion_advance(&comparison, 10000) == PG_CONVERSION_EQUAL);
	pg_conversion_destroy(&comparison);
	for (uint64_t chunk = 1; chunk <= 64; chunk *= 8) {
		const struct pg_term *normal = request_whnf(graph, left, chunk);
		assert(pg_alpha_equal(normal, request_whnf(graph, right, chunk)) == 1);
		const struct pg_term *request = pg_computation_request(graph, &first, answer, unit);
		const struct pg_term *applied = pg_application(graph, pg_lambda(graph, m, left), request);
		const struct pg_term *payload, *resume;
		const struct pg_object *label;
		const struct pg_term *result = request_whnf(graph, applied, chunk);
		assert(pg_computation_request_view(result, &label, &payload, &resume));
		assert(label == &first && payload == answer);
		result = request_whnf(graph, pg_application(graph, resume, answer), chunk);
		assert(pg_computation_request_view(result, &label, &payload, &resume));
		assert(label == &second && payload == answer);
		result = request_whnf(graph, pg_application(graph, resume, answer), chunk);
		assert(result == pg_application(graph, ret, answer));
	}
	const struct pg_object *z = pg_binder(graph);
	const struct pg_term *quoted_x = pg_application(graph, pg_reference(graph, &pg_thunk_operation), vx);
	const struct pg_term *pure_k = pg_lambda(graph, x, pg_application(graph, ret, quoted_x));
	const struct pg_term *function_last = pg_lambda(graph, x,
		pg_lambda(graph, z, pg_application(graph, ret, vx)));
	const struct pg_term *self = pg_lambda(graph, x, pg_application(graph, vx, vx));
	const struct pg_term *omega = pg_application(graph, self, self);
	const struct pg_term *applied_left = pg_application(graph, pg_computation_fold(graph,
		pg_computation_fold(graph, vm, pure_k, 0, NULL), function_last, 0, NULL), omega);
	const struct pg_term *applied_right = pg_application(graph, pg_computation_fold(graph, vm,
		pg_lambda(graph, x, pg_computation_fold(graph,
			pg_application(graph, pure_k, vx), function_last, 0, NULL)), 0, NULL), omega);
	assert(!pg_conversion_init(&comparison, &work, applied_left, applied_right));
	assert(pg_conversion_advance(&comparison, 10000) == PG_CONVERSION_EQUAL);
	pg_conversion_destroy(&comparison);
	const struct pg_term *closed = pg_application(graph, pg_lambda(graph, m, applied_left),
		pg_application(graph, ret, answer));
	assert(request_whnf(graph, closed, 1) == pg_application(graph, ret,
		pg_application(graph, pg_reference(graph, &pg_thunk_operation), answer)));
	/* Result extraction is not a license to discard an effectful input:
	 * q(bind(request, const(return a))) differs from q(const(return a)(q request)). */
	const struct pg_term *request = pg_computation_request(graph, &first, answer, unit);
	const struct pg_term *identity = pg_lambda(graph, x, vx);
	const struct pg_term *observed = pg_computation_fold(graph,
		pg_computation_fold(graph, request, last, 0, NULL), identity, 0, NULL);
	const struct pg_term *discarded = pg_computation_fold(graph,
		pg_application(graph, last, pg_computation_fold(graph, request, identity, 0, NULL)), identity, 0, NULL);
	assert(!pg_conversion_init(&comparison, &work, observed, discarded));
	assert(pg_conversion_advance(&comparison, 10000) == PG_CONVERSION_DIFFERENT);
	pg_conversion_destroy(&comparison);
	pg_whnf_work_destroy(&work);
	puts("fold association: neutral inputs, captured continuations, operation order and extraction boundary passed");
}

struct fold_test_inputs {
	const struct pg_object *labels[2];
	const struct pg_term *bodies[2];
};

static struct pg_operation_clause fold_test_clause(const void *owner, size_t i)
{
	const struct fold_test_inputs *inputs = owner;
	assert(i < 2);
	return (struct pg_operation_clause){inputs->labels[i], inputs->bodies[i]};
}

static void request_forwarding_test(struct pg_graph *graph)
{
	static const struct pg_object_class operation_class = {"test-operation"};
	static const struct pg_object first = {PG_SEMANTIC_OBJECT, &operation_class};
	static const struct pg_object second = {PG_SEMANTIC_OBJECT, &operation_class};
	const struct pg_object *x = pg_binder(graph), *y = pg_binder(graph), *r = pg_binder(graph);
	const struct pg_term *vx = pg_reference(graph, x), *vy = pg_reference(graph, y);
	const struct pg_term *ret = pg_reference(graph, &pg_return_operation);
	const struct pg_term *fold = pg_reference(graph, &pg_fold_operation);
	const struct pg_term *self = pg_lambda(graph, x, pg_application(graph, vx, vx));
	const struct pg_term *omega = pg_application(graph, self, self);
	const struct pg_term *inner = pg_computation_request(graph, &second, vx,
		pg_lambda(graph, y, pg_application(graph, ret, vx)));
	const struct pg_term *resume = pg_lambda(graph, x, inner);
	const struct pg_term *request = pg_computation_request(graph, &first, omega, resume);
	assert(request && request == pg_computation_request(graph, &first, omega, resume));
	assert(!strcmp(pg_computation_name(&pg_request_operation), "kernel/request/v1"));
	assert(pg_computation_resolve("kernel/request/v1") == &pg_request_operation);
	const struct pg_object *label = NULL;
	const struct pg_term *payload = NULL, *continuation = NULL;
	assert(pg_computation_request_view(request, &label, &payload, &continuation));
	assert(label == &first && payload == omega && continuation == resume);
	assert(!pg_computation_request(graph, x, vx, ret));
	assert(!pg_computation_request_view(pg_application(graph, request, vx), &label, &payload, &continuation));
	assert(label == &first && payload == omega && continuation == resume);
	assert(request_whnf(graph, request, 1) == request);
	/* Captured R must survive forwarding; neither the payload nor R is run
	 * while the request is exposed. The two labels share a class, not identity. */
	const struct pg_term *return_r = pg_lambda(graph, y, pg_application(graph, ret, pg_reference(graph, r)));
	const struct pg_term *body = pg_application(graph, pg_application(graph, fold, request), return_r);
	const struct pg_term *source = pg_application(graph, pg_lambda(graph, r, body), vy);
	const struct pg_term *expected = request_whnf(graph, source, 10000);
	assert(pg_alpha_equal(expected, request_whnf(graph, source, 1)) == 1);
	assert(pg_computation_request_view(expected, &label, &payload, &continuation));
	assert(label == &first && pg_alpha_equal(payload, omega) == 1);
	const struct pg_term *next = request_whnf(graph, pg_application(graph, continuation, vx), 1);
	assert(pg_computation_request_view(next, &label, &payload, &continuation));
	assert(label == &second && payload == vx);
	const struct pg_term *result = request_whnf(graph, pg_application(graph, continuation, vy), 1);
	assert(result == pg_application(graph, ret, vy));
	const struct pg_term *diverging_return = pg_application(graph, pg_application(graph, fold, request), omega);
	assert(pg_computation_request_view(request_whnf(graph, diverging_return, 1), &label, &payload, &continuation));
	assert(label == &first && pg_alpha_equal(payload, omega) == 1);
	struct pg_eval machine;
	pg_eval_init(&machine, body);
	assert(pg_eval_advance(&machine, 1000) == PG_EVAL_WHNF);
	assert(pg_eval_readback(&machine, graph) == body);
	pg_eval_destroy(&machine);
	pg_computation_eval_init(&machine, graph, source);
	while (pg_eval_advance(&machine, 1) == PG_EVAL_PENDING) {
		assert(machine.steps < 10000);
		assert(pg_alpha_equal(expected, request_whnf(graph, pg_eval_readback(&machine, graph), 10000)) == 1);
	}
	assert(machine.status == PG_EVAL_WHNF);
	pg_eval_destroy(&machine);
	puts("requests: inert pointer labels, zero-clause forwarding, captured continuations and split resume passed");
	/* Clauses receive a suspended deep continuation; label order is arbitrary. */
	const struct pg_term *force = pg_reference(graph, &pg_force_operation);
	const struct pg_term *invoke = pg_application(graph, force, pg_reference(graph, r));
	const struct pg_term *first_clause = pg_lambda(graph, x, pg_lambda(graph, r,
		pg_application(graph, invoke, vy)));
	const struct pg_term *second_clause = pg_lambda(graph, x, pg_lambda(graph, r,
		pg_application(graph, invoke, vx)));
	struct pg_operation_clause clauses[] = {{&second, second_clause}, {&first, first_clause}};
	const struct pg_term *handled = pg_computation_fold(graph, request, ret, 2, clauses);
	assert(handled && handled == pg_computation_fold(graph, request, ret, 2, clauses));
	struct fold_test_inputs borrowed = {{&second, &first}, {second_clause, first_clause}};
	size_t before_terms = graph->terms.count, before_objects = graph->objects.count;
	assert(handled == pg_computation_fold_inputs(graph, request, ret, 2, &borrowed, fold_test_clause));
	assert(graph->terms.count == before_terms && graph->objects.count == before_objects);
	assert(pg_computation_fold_inputs(graph, request, return_r, 0, NULL, NULL) == body);
	assert(!pg_computation_fold_inputs(graph, request, ret, 2, &borrowed, NULL));
	assert(!pg_computation_fold_inputs(graph, request, ret, SIZE_MAX, &borrowed, fold_test_clause));
	borrowed.bodies[1] = NULL;
	assert(!pg_computation_fold_inputs(graph, request, ret, 2, &borrowed, fold_test_clause));
	borrowed.bodies[1] = first_clause;
	borrowed.labels[1] = x;
	assert(!pg_computation_fold_inputs(graph, request, ret, 2, &borrowed, fold_test_clause));
	borrowed.labels[1] = &second;
	assert(!pg_computation_fold_inputs(graph, request, ret, 2, &borrowed, fold_test_clause));
	assert(graph->terms.count == before_terms && graph->objects.count == before_objects);
	/* Core retains neither the borrowed owner nor its reader. */
	memset(&borrowed, 0, sizeof(borrowed));
	assert(pg_computation_fold(graph, request, return_r, 0, NULL) == body);
	assert(request_whnf(graph, handled, 1) == pg_application(graph, ret, vy));
	assert(request_whnf(graph, handled, 10000) == pg_application(graph, ret, vy));
	size_t fold_demands = 0;
	const struct pg_eval_continuation *fold_continuation = pg_computation_continuation_resolve("computation/fold_answer/v2");
	pg_computation_eval_init(&machine, graph, handled);
	while (pg_eval_advance(&machine, 1) == PG_EVAL_PENDING) {
		for (const struct pg_eval_frame *frame = machine.frames; frame; frame = frame->parent) {
			if (frame->continuation != fold_continuation && frame->continuation !=
				pg_computation_continuation_resolve("computation/fold_head/v1")) continue;
			assert(!frame->state && frame->caller.term->kind == PG_REFERENCE);
			++fold_demands;
		}
		assert(machine.steps < 10000);
		assert(request_whnf(graph, pg_eval_readback(&machine, graph), 10000) == pg_application(graph, ret, vy));
	}
	assert(machine.status == PG_EVAL_WHNF);
	assert(fold_demands);
	pg_eval_destroy(&machine);
	size_t owners = graph->objects.count;
	struct pg_operation_clause duplicate[] = {{&first, first_clause}, {&first, second_clause}};
	assert(!pg_computation_fold(graph, request, ret, 2, duplicate));
	assert(graph->objects.count == owners);
	/* A simultaneous swap must not recapture a request emitted by its clause. */
	clauses[0].body = pg_lambda(graph, x, pg_lambda(graph, r,
		pg_computation_request(graph, &first, vx, ret)));
	clauses[1].body = pg_lambda(graph, x, pg_lambda(graph, r,
		pg_computation_request(graph, &second, vx, ret)));
	const struct pg_object *inputs[] = {&first, &second};
	const struct pg_object *outputs[] = {&second, &first};
	for (size_t i = 0; i < 2; ++i) {
		const struct pg_term *input = pg_computation_request(graph, inputs[i], vy, ret);
		const struct pg_term *swapped = request_whnf(graph, pg_computation_fold(graph, input, ret, 2, clauses), 1);
		assert(pg_computation_request_view(swapped, &label, &payload, &continuation));
		assert(label == outputs[i] && payload == vy);
	}
	assert(graph->objects.count == owners);
	static const struct pg_object third = {PG_SEMANTIC_OBJECT, &operation_class};
	const struct pg_term *unhandled = pg_computation_request(graph, &third, vx,
		pg_lambda(graph, r, pg_computation_request(graph, &first, vy, ret)));
	const struct pg_term *forwarded = request_whnf(graph, pg_computation_fold(graph, unhandled, ret, 2, clauses), 1);
	assert(pg_computation_request_view(forwarded, &label, &payload, &continuation));
	assert(label == &third && payload == vx);
	forwarded = request_whnf(graph, pg_application(graph, continuation, vy), 1);
	assert(pg_computation_request_view(forwarded, &label, &payload, &continuation));
	assert(label == &second && payload == vy);
	/* Resume the same k twice. Expose both observable requests, not a cached
	 * receipt of an earlier invocation. An unused divergent clause stays inert. */
	const struct pg_term *reply1 = pg_reference(graph, pg_binder(graph));
	const struct pg_term *reply2 = pg_reference(graph, pg_binder(graph));
	const struct pg_term *twice = pg_computation_fold(graph,
		pg_application(graph, invoke, reply1),
		pg_lambda(graph, pg_binder(graph), pg_application(graph, invoke, reply2)), 0, NULL);
	clauses[0].body = omega;
	clauses[1].body = pg_lambda(graph, x, pg_lambda(graph, r, twice));
	const struct pg_term *trace_return = pg_lambda(graph, x, pg_computation_request(graph, &third, vx, ret));
	const struct pg_term *multi = pg_computation_fold(graph,
		pg_computation_request(graph, &first, vx, ret), trace_return, 2, clauses);
	multi = request_whnf(graph, multi, 1);
	assert(pg_computation_request_view(multi, &label, &payload, &continuation));
	assert(label == &third && payload == reply1);
	multi = request_whnf(graph, pg_application(graph, continuation, vx), 1);
	assert(pg_computation_request_view(multi, &label, &payload, &continuation));
	assert(label == &third && payload == reply2);
	assert(request_whnf(graph, pg_application(graph, continuation, vy), 1) == pg_application(graph, ret, vy));
	struct pg_operation_clause many[256];
	for (size_t i = 0; i < 256; ++i) {
		struct pg_object *object = pg_alloc(graph, sizeof(*object));
		assert(object);
		*object = (struct pg_object){PG_SEMANTIC_OBJECT, &operation_class};
		many[i] = (struct pg_operation_clause){object, omega};
	}
	many[255].body = pg_lambda(graph, x, pg_lambda(graph, r, pg_application(graph, ret, vx)));
	const struct pg_term *large = pg_computation_fold(graph,
		pg_computation_request(graph, many[255].label, vy, ret), ret, 256, many);
	pg_computation_eval_init(&machine, graph, large);
	for (;;) {
		size_t before = graph->terms.count;
		enum pg_eval_status status = pg_eval_advance(&machine, 1);
		assert(graph->terms.count - before <= 16);
		assert(machine.steps < 100000);
		if (status != PG_EVAL_PENDING) break;
	}
	assert(machine.status == PG_EVAL_WHNF);
	assert(pg_eval_readback(&machine, graph) == pg_application(graph, ret, vy));
	uint64_t large_steps = machine.steps;
	pg_eval_destroy(&machine);
	pg_computation_eval_init(&machine, graph, large);
	assert(pg_eval_advance(&machine, 100000) == PG_EVAL_WHNF);
	assert(machine.steps == large_steps);
	pg_eval_destroy(&machine);
	pg_computation_eval_init(&machine, graph, large);
	while (!machine.task) {
		assert(pg_eval_advance(&machine, 1) == PG_EVAL_PENDING);
		assert(machine.steps < large_steps);
	}
	assert(pg_eval_advance(&machine, 16) == PG_EVAL_PENDING);
	assert(machine.task && pg_alpha_equal(pg_eval_readback(&machine, graph), large) == 1);
	pg_eval_destroy(&machine);
	puts("fold clauses: simultaneous swaps, deep resumption, unhandled forwarding and exact layout reuse passed");
}

static void computation_execution_test(struct pg_graph *graph)
{
	const struct pg_term *force = pg_reference(graph, &pg_force_operation);
	const struct pg_term *thunk = pg_reference(graph, &pg_thunk_operation);
	const struct pg_term *ret = pg_reference(graph, &pg_return_operation);
	const struct pg_object *x = pg_binder(graph);
	const struct pg_term *vx = pg_reference(graph, x);
	const struct pg_term *identity = pg_lambda(graph, x, vx);
	const struct pg_term *returned = pg_application(graph, ret, vx);
	const struct pg_term *quoted = pg_application(graph, thunk, returned);
	const struct pg_term *delayed_argument = pg_application(graph, identity, quoted);
	const struct pg_term *input = pg_application(graph, force, delayed_argument);
	struct pg_eval beta, semantic;
	pg_eval_init(&beta, input);
	assert(pg_eval_advance(&beta, 100) == PG_EVAL_WHNF);
	assert(pg_eval_readback(&beta, graph) == input);
	pg_eval_destroy(&beta);
	pg_computation_eval_init(&semantic, graph, input);
	while (pg_eval_advance(&semantic, 1) == PG_EVAL_PENDING) {
		const struct pg_term *pending = pg_eval_readback(&semantic, graph);
		assert(pending);
		struct pg_eval resumed;
		pg_computation_eval_init(&resumed, graph, pending);
		assert(pg_eval_advance(&resumed, 100) == PG_EVAL_WHNF);
		assert(pg_eval_readback(&resumed, graph) == returned);
		pg_eval_destroy(&resumed);
	}
	assert(semantic.status == PG_EVAL_WHNF);
	assert(pg_eval_readback(&semantic, graph) == returned);
	uint64_t split_steps = semantic.steps;
	pg_eval_destroy(&semantic);
	pg_computation_eval_init(&semantic, graph, input);
	assert(pg_eval_advance(&semantic, 100) == PG_EVAL_WHNF);
	assert(semantic.steps == split_steps);
	pg_eval_destroy(&semantic);
	const struct pg_term *neutral = pg_application(graph, force, pg_application(graph, identity, vx));
	pg_computation_eval_init(&semantic, graph, neutral);
	assert(pg_eval_advance(&semantic, 100) == PG_EVAL_WHNF);
	assert(pg_eval_readback(&semantic, graph) == pg_application(graph, force, vx));
	pg_eval_destroy(&semantic);
	const struct pg_term *self = pg_lambda(graph, x, pg_application(graph, vx, vx));
	const struct pg_term *omega = pg_application(graph, self, self);
	const struct pg_term *quoted_omega = pg_application(graph, thunk, omega);
	pg_computation_eval_init(&semantic, graph, quoted_omega);
	assert(pg_eval_advance(&semantic, 10) == PG_EVAL_WHNF);
	assert(pg_eval_readback(&semantic, graph) == quoted_omega);
	pg_eval_destroy(&semantic);
	pg_computation_eval_init(&semantic, graph, pg_application(graph, force, quoted_omega));
	assert(pg_eval_advance(&semantic, 100) == PG_EVAL_PENDING);
	pg_eval_destroy(&semantic);
	/* Releasing a function preserves the arguments waiting outside FORCE. */
	const struct pg_term *call = pg_application(graph,
		pg_application(graph, force, pg_application(graph, thunk, identity)), returned);
	pg_computation_eval_init(&semantic, graph, call);
	assert(pg_eval_advance(&semantic, 100) == PG_EVAL_WHNF);
	assert(pg_eval_readback(&semantic, graph) == returned);
	pg_eval_destroy(&semantic);
	/* Nested demands and a captured thunk body share the lexical evaluator. */
	const struct pg_term *inner = pg_application(graph, force, pg_application(graph, thunk, quoted));
	const struct pg_term *nested = pg_application(graph, force, inner);
	pg_computation_eval_init(&semantic, graph, nested);
	assert(pg_eval_advance(&semantic, 100) == PG_EVAL_WHNF);
	assert(pg_eval_readback(&semantic, graph) == returned);
	pg_eval_destroy(&semantic);
	const struct pg_term *capture = pg_application(graph, pg_lambda(graph, x, pg_application(graph, force, quoted)), identity);
	pg_computation_eval_init(&semantic, graph, capture);
	assert(pg_eval_advance(&semantic, 100) == PG_EVAL_WHNF);
	assert(pg_alpha_equal(pg_eval_readback(&semantic, graph), pg_application(graph, ret, identity)) == 1);
	pg_eval_destroy(&semantic);
	const struct pg_term *fold = pg_reference(graph, &pg_fold_operation);
	const struct pg_term *continuation = pg_lambda(graph, x, pg_application(graph, ret, vx));
	const struct pg_term *sequence = pg_application(graph, pg_application(graph, fold, returned), continuation);
	pg_computation_eval_init(&semantic, graph, sequence);
	unsigned ticks = 0;
	while (pg_eval_advance(&semantic, 1) == PG_EVAL_PENDING) {
		assert(++ticks < 100);
		struct pg_eval restart;
		pg_computation_eval_init(&restart, graph, pg_eval_readback(&semantic, graph));
		assert(pg_eval_advance(&restart, 100) == PG_EVAL_WHNF);
		assert(pg_eval_readback(&restart, graph) == returned);
		pg_eval_destroy(&restart);
	}
	assert(pg_eval_readback(&semantic, graph) == returned);
	pg_eval_destroy(&semantic);
	const struct pg_term *blocked = pg_application(graph, pg_application(graph, fold, vx), continuation);
	pg_computation_eval_init(&semantic, graph, blocked);
	assert(pg_eval_advance(&semantic, 100) == PG_EVAL_WHNF);
	assert(pg_eval_readback(&semantic, graph) == vx);
	pg_eval_destroy(&semantic);
	const struct pg_term *diverging = pg_application(graph, pg_application(graph, fold, omega), continuation);
	pg_computation_eval_init(&semantic, graph, diverging);
	assert(pg_eval_advance(&semantic, 100) == PG_EVAL_PENDING);
	pg_eval_destroy(&semantic);
	/* Right-unit removal under a thunk must not run its suspended source. */
	const struct pg_term *eta = pg_application(graph, thunk, pg_application(graph, force, vx));
	const struct pg_term *quoted_fold = pg_application(graph, thunk, diverging);
	const struct pg_term *composite = pg_application(graph, thunk,
		pg_application(graph, pg_application(graph, fold, pg_application(graph, force, vx)), continuation));
	const struct pg_term *inputs[] = {eta, quoted_fold, composite,
		pg_application(graph, pg_lambda(graph, x, composite), quoted_omega)};
	const struct pg_term *outputs[] = {vx, quoted_omega, vx, quoted_omega};
	for (size_t i = 0; i < 4; ++i) {
		pg_computation_eval_init(&semantic, graph, inputs[i]);
		while (pg_eval_advance(&semantic, 1) == PG_EVAL_PENDING) assert(semantic.steps < 100);
		assert(semantic.status == PG_EVAL_WHNF);
		assert(pg_alpha_equal(pg_eval_readback(&semantic, graph), outputs[i]) == 1);
		uint64_t steps = semantic.steps;
		pg_eval_destroy(&semantic);
		pg_computation_eval_init(&semantic, graph, inputs[i]);
		assert(pg_eval_advance(&semantic, 100) == PG_EVAL_WHNF && semantic.steps == steps);
		pg_eval_destroy(&semantic);
	}
	const struct pg_term *eta_bodies[] = {eta, blocked, composite};
	const struct pg_term *left = pg_reference(graph, pg_binder(graph));
	const struct pg_term *right = pg_reference(graph, pg_binder(graph));
	const struct pg_term *path = pg_reference(graph, pg_binder(graph));
	for (size_t i = 0; i < 3; ++i) {
		const struct pg_term *action = pg_identity_apply(graph, pg_lambda(graph, x, eta_bodies[i]), left, right, path);
		pg_computation_eval_init(&semantic, graph, action);
		assert(pg_eval_advance(&semantic, 1000) == PG_EVAL_WHNF);
		assert(pg_eval_readback(&semantic, graph) == path);
		pg_eval_destroy(&semantic);
	}
	pg_eval_init(&beta, eta);
	assert(pg_eval_advance(&beta, 100) == PG_EVAL_WHNF && pg_eval_readback(&beta, graph) == eta);
	pg_eval_destroy(&beta);
	/* Neither a constant-return clause nor a divergent callee is the unit. */
	const struct pg_term *other = pg_reference(graph, pg_binder(graph));
	const struct pg_term *callees[] = {pg_lambda(graph, x, pg_application(graph, ret, other)), omega};
	for (size_t i = 0; i < 2; ++i) {
		const struct pg_term *term = pg_application(graph, pg_application(graph, fold, vx), callees[i]);
		pg_computation_eval_init(&semantic, graph, term);
		assert(pg_eval_advance(&semantic, 100) == PG_EVAL_WHNF);
		assert(pg_eval_readback(&semantic, graph) == term);
		pg_eval_destroy(&semantic);
		term = pg_application(graph, thunk, term);
		pg_computation_eval_init(&semantic, graph, term);
		assert(pg_eval_advance(&semantic, 100) == PG_EVAL_WHNF && pg_eval_readback(&semantic, graph) == term);
		pg_eval_destroy(&semantic);
	}
	puts("computation execution: force/thunk, fold, captured environments, neutral demands and split budgets passed");
}

static size_t demand_resumes;
static const struct pg_object_class demand_class = {"test-demand"};
static const struct pg_object demand_operation = {PG_SEMANTIC_OBJECT, &demand_class};

static int demand_answer(struct pg_eval *machine, const struct pg_term *answer, const void *state);
static const struct pg_eval_continuation demand_answer_continuation = {
	"tests/core/demand_answer/v1", demand_answer
};

static int demand_answer(struct pg_eval *machine, const struct pg_term *answer, const void *state)
{
	assert(state == &demand_operation);
	const struct pg_closure *argument = pg_eval_argument(machine, 63);
	assert(argument && !argument->environment && argument->term == answer);
	++demand_resumes;
	return 1;
}

static int demand_dispatch(struct pg_eval *machine)
{
	if (machine->current.term->as.reference != &demand_operation) return 1;
	return pg_eval_demand(machine, 63, &demand_answer_continuation, &demand_operation);
}

static const struct pg_argument *auxiliary_arguments;
static const struct pg_term *auxiliary_source;

static int auxiliary_answer(struct pg_eval *machine, const struct pg_term *answer, const void *state);
static const struct pg_eval_continuation auxiliary_answer_continuation = {
	"tests/core/auxiliary_answer/v1", auxiliary_answer
};

static int auxiliary_answer(struct pg_eval *machine, const struct pg_term *answer, const void *state)
{
	assert(state == auxiliary_source);
	assert(machine->arguments == auxiliary_arguments);
	assert(pg_eval_argument(machine, 0)->term == auxiliary_source);
	++demand_resumes;
	return pg_eval_enter(machine, (struct pg_closure){answer, NULL}, 1);
}

static int auxiliary_dispatch(struct pg_eval *machine)
{
	if (machine->current.term->as.reference != &demand_operation) return 1;
	auxiliary_arguments = machine->arguments;
	auxiliary_source = pg_eval_argument(machine, 0)->term;
	return pg_eval_demand_closure(machine, *pg_eval_argument(machine, 0), &auxiliary_answer_continuation, auxiliary_source);
}

static size_t check_demand_prefix(const struct pg_eval_frame *frame)
{
	const struct pg_argument *original = frame->arguments, *copy = frame->first, *last = NULL;
	size_t copied = 0;
	while (copy && copy != frame->cursor) {
		assert(++copied < 64);
		assert(original && copy && original != copy);
		assert(original != frame->target);
		assert(original->value.term == copy->value.term);
		assert(original->value.environment == copy->value.environment);
		last = copy;
		original = original->next;
		copy = copy->next;
	}
	assert(original == frame->cursor && last == frame->last);
	if (copied) {
		assert(frame->answer.done);
		assert(copy == frame->cursor);
	} else assert(!frame->first && !frame->last);
	if (!frame->target) assert(!copied);
	return copied;
}

static void auxiliary_demand_test(struct pg_graph *graph)
{
	const struct pg_object *x = pg_binder(graph), *y = pg_binder(graph);
	const struct pg_term *vx = pg_reference(graph, x), *vy = pg_reference(graph, y);
	const struct pg_term *source = pg_application(graph, pg_lambda(graph, x, vx), vy);
	const struct pg_term *input = pg_application(graph,
		pg_application(graph, pg_reference(graph, &demand_operation), source), vx);
	const struct pg_term *expected = pg_application(graph, vy, vx);
	struct pg_eval full;
	pg_eval_init(&full, input);
	full.output = graph; full.dispatch = auxiliary_dispatch;
	demand_resumes = 0;
	assert(pg_eval_advance(&full, 1000) == PG_EVAL_WHNF && demand_resumes == 1);
	assert(pg_eval_readback(&full, graph) == expected);
	uint64_t steps = full.steps;
	pg_eval_destroy(&full);
	for (uint64_t cut = 0; cut < steps; ++cut) {
		struct pg_eval split;
		pg_eval_init(&split, input);
		split.output = graph; split.dispatch = auxiliary_dispatch;
		demand_resumes = 0;
		assert(pg_eval_advance(&split, cut) == PG_EVAL_PENDING);
		if (split.frames) {
			assert(pg_eval_readback(&split, graph) == input);
			check_demand_prefix(split.frames);
		}
		assert(pg_eval_advance(&split, 1000) == PG_EVAL_WHNF && demand_resumes == 1);
		assert(split.steps == steps && pg_eval_readback(&split, graph) == expected);
		pg_eval_destroy(&split);
	}
	puts("auxiliary demand: unchanged caller arguments, pending readback and every split budget passed");
}

struct deferred_test_work {
	size_t remaining;
	int fail;
	const struct pg_term *answer;
};
static size_t deferred_destroyed, deferred_resumed;

static int deferred_poll(void *opaque)
{
	struct deferred_test_work *work = opaque;
	if (--work->remaining) return 0;
	return work->fail ? -1 : 1;
}

static int deferred_resume(struct pg_eval *machine, void *opaque)
{
	struct deferred_test_work *work = opaque;
	assert(!machine->task);
	++deferred_resumed;
	return pg_eval_enter(machine, (struct pg_closure){work->answer, NULL}, 0);
}

static void deferred_destroy(void *opaque)
{
	assert(opaque);
	++deferred_destroyed;
}

static const struct pg_eval_work_operation deferred_operation = {
	deferred_poll, deferred_resume, deferred_destroy, NULL
};

static void deferred_work_test(struct pg_graph *graph)
{
	const struct pg_term *input = pg_reference(graph, pg_binder(graph));
	const struct pg_term *answer = pg_reference(graph, pg_binder(graph));
	for (size_t cut = 0; cut < 5; ++cut) {
		for (int cancel = 0; cancel < 2; ++cancel) {
			struct pg_eval machine;
			pg_eval_init(&machine, input);
			struct deferred_test_work work = {5, 0, answer};
			deferred_destroyed = deferred_resumed = 0;
			assert(pg_eval_defer(&machine, &deferred_operation, &work) == 0);
			assert(pg_eval_defer(&machine, &deferred_operation, &work) == -1);
			assert(pg_eval_advance(&machine, cut) == PG_EVAL_PENDING);
			assert(work.remaining == 5 - cut && machine.steps == cut);
			assert(pg_eval_readback(&machine, graph) == input);
			assert(!deferred_destroyed && !deferred_resumed);
			if (!cancel) {
				assert(pg_eval_advance(&machine, 10) == PG_EVAL_WHNF);
				assert(machine.steps == 6 && deferred_resumed == 1);
				assert(deferred_destroyed == 1 && pg_eval_readback(&machine, graph) == answer);
			}
			pg_eval_destroy(&machine);
			assert(deferred_destroyed == 1);
		}
	}
	struct pg_eval machine;
	pg_eval_init(&machine, input);
	struct deferred_test_work failure = {1, 1, answer};
	deferred_destroyed = deferred_resumed = 0;
	assert(pg_eval_defer(&machine, &deferred_operation, &failure) == 0);
	assert(pg_eval_advance(&machine, 1) == PG_EVAL_ERROR);
	assert(deferred_destroyed == 1 && !deferred_resumed);
	pg_eval_destroy(&machine);
	assert(deferred_destroyed == 1);
	const struct pg_eval_work_operation incomplete[] = {
		{NULL, deferred_resume, deferred_destroy, NULL},
		{deferred_poll, NULL, deferred_destroy, NULL},
		{deferred_poll, deferred_resume, NULL, NULL}
	};
	pg_eval_init(&machine, input);
	deferred_destroyed = deferred_resumed = 0;
	for (size_t i = 0; i < sizeof(incomplete) / sizeof(*incomplete); ++i)
		assert(pg_eval_defer(&machine, &incomplete[i], &failure) == -1);
	assert(pg_eval_defer(&machine, NULL, &failure) == -1);
	assert(pg_eval_defer(&machine, &deferred_operation, NULL) == -1);
	assert(!machine.task && !machine.steps && failure.remaining == 0);
	pg_eval_destroy(&machine);
	assert(!deferred_destroyed && !deferred_resumed);
	/* Sharing the algorithm must not share invocation progress or answers. */
	struct pg_eval other;
	pg_eval_init(&machine, input);
	pg_eval_init(&other, input);
	struct deferred_test_work first = {1, 0, answer}, second = {3, 0, input};
	assert(pg_eval_defer(&machine, &deferred_operation, &first) == 0);
	assert(pg_eval_defer(&other, &deferred_operation, &second) == 0);
	assert(pg_eval_advance(&other, 1) == PG_EVAL_PENDING);
	assert(second.remaining == 2 && first.remaining == 1);
	assert(pg_eval_advance(&machine, 2) == PG_EVAL_WHNF);
	assert(pg_eval_readback(&machine, graph) == answer && second.remaining == 2);
	pg_eval_destroy(&machine);
	assert(deferred_destroyed == 1 && deferred_resumed == 1);
	assert(pg_eval_advance(&other, 3) == PG_EVAL_WHNF);
	assert(pg_eval_readback(&other, graph) == input && other.steps == 4);
	pg_eval_destroy(&other);
	assert(deferred_destroyed == 2 && deferred_resumed == 2);
	puts("deferred pure work: exact fuel, split resume, pending readback, cancellation and failure cleanup passed");
}

// Test-only legacy policy: keep every original eager-demand assertion while
// the independent performance head test checks the selected lazy policy.
static int materialized_force_dispatch(struct pg_eval *machine)
{
	if (machine->current.term->kind == PG_REFERENCE
		&& machine->current.term->as.reference == &pg_force_operation
		&& pg_eval_argument(machine, 0))
		return pg_eval_demand(machine, 0,
			pg_computation_continuation_resolve("computation/force_answer/v1"), NULL);
	return pg_pure_policy.dispatch(machine);
}

static void materialized_force_init(struct pg_eval *machine,
	struct pg_graph *graph, const struct pg_term *term)
{
	pg_computation_eval_init(machine, graph, term);
	machine->dispatch = materialized_force_dispatch;
}

static void demand_budget_test(struct pg_graph *graph)
{
	const size_t depth = 5000;
	const struct pg_object *x = pg_binder(graph), *y = pg_binder(graph);
	const struct pg_term *vx = pg_reference(graph, x), *vy = pg_reference(graph, y);
	const struct pg_term *deep = vx, *expected = vy;
	for (size_t i = 0; i < depth; ++i) {
		deep = pg_application(graph, deep, deep);
		expected = pg_application(graph, expected, expected);
	}
	const struct pg_term *quoted = pg_application(graph, pg_reference(graph, &pg_thunk_operation),
		pg_lambda(graph, y, deep));
	const struct pg_term *input = pg_application(graph, pg_lambda(graph, x,
		pg_application(graph, pg_reference(graph, &pg_force_operation), quoted)), vy);
	struct pg_eval split, whole;
	materialized_force_init(&split, graph, input);
	assert(pg_eval_advance(&split, 100) == PG_EVAL_PENDING);
	assert(split.frames && split.head_ready);
	/* Explicit diagnostic readback may discard work, but must preserve meaning. */
	const struct pg_term *residual = pg_eval_readback(&split, graph);
	materialized_force_init(&whole, graph, residual);
	assert(pg_eval_advance(&whole, UINT64_MAX) == PG_EVAL_WHNF);
	const struct pg_term *result = pg_eval_readback(&whole, graph);
	assert(result->kind == PG_LAMBDA && result->as.lambda.binder != y);
	assert(result->as.lambda.body == expected);
	pg_eval_destroy(&whole);
	while (split.status == PG_EVAL_PENDING) {
		uint64_t steps = split.steps;
		pg_eval_advance(&split, 7);
		assert(split.steps - steps <= 7 && split.steps < 20 * depth);
	}
	assert(split.status == PG_EVAL_WHNF && split.steps > depth);
	result = pg_eval_readback(&split, graph);
	assert(result->kind == PG_LAMBDA && result->as.lambda.binder != y);
	assert(result->as.lambda.body == expected);
	materialized_force_init(&whole, graph, input);
	assert(pg_eval_advance(&whole, UINT64_MAX) == PG_EVAL_WHNF);
	assert(whole.steps == split.steps);
	assert(pg_alpha_equal(pg_eval_readback(&whole, graph), result) == 1);
	pg_eval_destroy(&whole);
	pg_eval_destroy(&split);
	materialized_force_init(&split, graph, input);
	assert(pg_eval_advance(&split, 100) == PG_EVAL_PENDING);
	pg_eval_destroy(&split); /* Release suspended demand traversal, not just frames. */
	struct pg_whnf_work work;
	assert(pg_whnf_work_init(&work, graph) == 0);
	struct pg_whnf_job *job = pg_whnf_request(&work, &pg_pure_policy, input);
	assert(pg_whnf_advance(job, 100) == PG_EVAL_PENDING);
	assert(!pg_whnf_result(job) && !pg_whnf_certificate(job));
	assert(pg_whnf_advance(job, UINT64_MAX) == PG_EVAL_WHNF);
	assert(pg_alpha_equal(pg_whnf_result(job), result) == 1);
	pg_whnf_work_destroy(&work);
	/* Copying the argument prefix must also suspend without calling resume. */
	input = expected = pg_reference(graph, &demand_operation);
	const struct pg_term *redex = pg_application(graph, pg_lambda(graph, x, vx), vy);
	for (size_t i = 0; i < 65; ++i) {
		input = pg_application(graph, input, i == 63 ? redex : vx);
		expected = pg_application(graph, expected, i == 63 ? vy : vx);
	}
	demand_resumes = 0;
	pg_eval_init(&split, input);
	split.output = graph; split.dispatch = demand_dispatch;
	while (!split.head_ready) {
		assert(pg_eval_advance(&split, 1) == PG_EVAL_PENDING);
		assert(split.steps < 100);
	}
	assert(pg_eval_advance(&split, 32) == PG_EVAL_PENDING && demand_resumes == 0);
	assert(pg_eval_readback(&split, graph) == expected);
	assert(pg_eval_advance(&split, UINT64_MAX) == PG_EVAL_WHNF && demand_resumes == 1);
	assert(pg_eval_readback(&split, graph) == expected);
	uint64_t steps = split.steps;
	assert(pg_eval_advance(&split, 100) == PG_EVAL_WHNF && split.steps == steps && demand_resumes == 1);
	pg_eval_destroy(&split);
	pg_eval_init(&split, input);
	split.output = graph; split.dispatch = demand_dispatch;
	while (!split.head_ready) assert(pg_eval_advance(&split, 1) == PG_EVAL_PENDING);
	assert(pg_eval_advance(&split, 32) == PG_EVAL_PENDING && demand_resumes == 1);
	pg_eval_destroy(&split);
	/* All prefix lengths are derived storage, not another source of values. */
	unsigned char seen_prefix[64] = {0};
	pg_eval_init(&split, input);
	split.output = graph; split.dispatch = demand_dispatch;
	while (split.status == PG_EVAL_PENDING) {
		assert(split.steps <= steps);
		if (split.frames) {
			seen_prefix[check_demand_prefix(split.frames)] = 1;
		}
		pg_eval_advance(&split, 1);
	}
	assert(split.status == PG_EVAL_WHNF && split.steps == steps);
	for (size_t i = 0; i < 64; ++i) assert(seen_prefix[i]);
	assert(pg_eval_readback(&split, graph) == expected);
	pg_eval_destroy(&split);
	puts("demand budget: shared materialization, capture, split fuel, prefix suspension and callback delivery passed");
}

static void classifiers_test(struct pg_graph *graph)
{
	const struct pg_term *u0 = pg_universe(graph, 0);
	const struct pg_term *u1 = pg_universe(graph, 1);
	assert(u0 && u1 && u0 != u1);
	assert(u0 == pg_universe(graph, 0));
	size_t objects = graph->objects.count, terms = graph->terms.count;
	assert(pg_universe(graph, 0) == u0 && pg_universe(graph, 1) == u1);
	assert(graph->objects.count == objects && graph->terms.count == terms);
	assert(pg_classifier_resolve(graph, "kernel/universe/0/v1") == u0->as.reference);
	{
		struct pg_graph other;
		assert(!pg_graph_init(&other));
		const struct pg_term *other_u0 = pg_universe(&other, 0);
		uint64_t other_level;
		assert(other_u0 && other_u0 != u0 && other_u0->as.reference != u0->as.reference);
		assert(pg_universe_level(other_u0, &other_level) && !other_level);
		pg_graph_destroy(&other);
	}
	uint64_t level;
	assert(pg_universe_level(u0, &level) && level == 0);
	assert(pg_universe_level(u1, &level) && level == 1);
	const struct pg_object *x = pg_binder(graph);
	const struct pg_object *y = pg_binder(graph);
	const struct pg_term *vx = pg_reference(graph, x);
	const struct pg_term *vy = pg_reference(graph, y);
	assert(!pg_universe_level(vx, &level));
	const struct pg_term *pi_x = pg_pi(graph, u0, x, vx);
	const struct pg_term *pi_y = pg_pi(graph, u0, y, vy);
	assert(pi_x && pi_y && pi_x != pi_y);
	assert(pi_x == pg_pi(graph, u0, x, vx));
	const struct pg_term *domain, *codomain;
	const struct pg_object *binder;
	assert(pg_pi_view(pi_x, &domain, &binder, &codomain));
	assert(domain == u0 && binder == x && codomain == vx);
	struct pg_binding_value argument = {binder, u1};
	assert(pg_term_substitute(graph, codomain, 1, &argument) == u1);
	assert(!pg_pi_view(u0, &domain, &binder, &codomain));
	assert(!pg_pi_view(pg_application(graph, pi_x, u0), &domain, &binder, &codomain));
	struct pg_whnf_work work;
	struct pg_conversion conversion;
	assert(pg_whnf_work_init(&work, graph) == 0);
	assert(pg_conversion_init(&conversion, &work, pi_x, pi_y) == 0);
	assert(pg_conversion_advance(&conversion, 100) == PG_CONVERSION_EQUAL);
	pg_conversion_destroy(&conversion);
	assert(pg_conversion_init(&conversion, &work, u0, u1) == 0);
	assert(pg_conversion_advance(&conversion, 100) == PG_CONVERSION_DIFFERENT);
	pg_conversion_destroy(&conversion);
	pg_whnf_work_destroy(&work);
	for (uint64_t i = 2; i < 1000; ++i) assert(pg_universe(graph, i));
	assert(pg_universe_level(pg_universe(graph, UINT64_MAX), &level));
	assert(level == UINT64_MAX);
	assert(u0 == pg_universe(graph, 0));
	assert(pg_universe_level(u0, &level) && level == 0);
	assert(!pg_universe(NULL, 0));
	assert(pg_universe(graph, 0) == u0);
	puts("classifiers: distinct universe levels and Pi spines reuse Core without typed Lambda tags");
}

static void restriction_test(struct pg_graph *graph)
{
	struct pg_dimensions dimensions;
	assert(pg_dimensions_init(&dimensions, graph) == 0);
	const struct pg_binding_cube *cube = pg_binding_cube(&dimensions, 2);
	const struct pg_dimension_map *identity = pg_dimension_identity(&dimensions, 2);
	const struct pg_binding_face *center = pg_binding_face(&dimensions, cube, identity);
	const struct pg_coordinate edge_coordinates[] = {{PG_AXIS, 0}, {PG_ENDPOINT_ZERO, 0}};
	const struct pg_dimension_map *edge_map = pg_dimension_map(&dimensions, 1, 2, edge_coordinates);
	const struct pg_coordinate zero_coordinate = {PG_ENDPOINT_ZERO, 0};
	const struct pg_dimension_map *zero = pg_dimension_map(&dimensions, 0, 1, &zero_coordinate);
	const struct pg_binding_face *edge = pg_binding_restrict(&dimensions, center, edge_map);
	const struct pg_binding_face *corner = pg_binding_restrict(&dimensions, edge, zero);
	assert(center && edge && corner);
	const struct pg_term *variable = pg_reference(graph, &center->variable);
	const struct pg_object *x = pg_binder(graph);
	const struct pg_term *vx = pg_reference(graph, x);
	const struct pg_term *lambda = pg_lambda(graph, x, pg_application(graph, vx, variable));
	assert(pg_term_restrict_bindings(&dimensions, lambda, identity, 1, &center) == lambda);
	const struct pg_term *edge_term = pg_term_restrict_bindings(&dimensions, lambda, edge_map, 1, &center);
	const struct pg_term *iterated = pg_term_restrict_bindings(&dimensions, edge_term, zero, 1, &edge);
	const struct pg_dimension_map *composite = pg_dimension_compose(&dimensions, edge_map, zero);
	const struct pg_term *direct = pg_term_restrict_bindings(&dimensions, lambda, composite, 1, &center);
	assert(iterated && direct && pg_alpha_equal(iterated, direct) == 1);
	assert(direct->as.lambda.body->as.application.argument == pg_reference(graph, &corner->variable));
	/* Restricting before or after beta yields the same free boundary cell. */
	const struct pg_term *redex = pg_application(graph, pg_lambda(graph, x, vx), variable);
	const struct pg_term *restricted = pg_term_restrict_bindings(&dimensions, redex, composite, 1, &center);
	assert(restricted && restricted->kind == PG_APPLICATION);
	struct pg_eval machine;
	pg_eval_init(&machine, restricted);
	assert(pg_eval_advance(&machine, 100) == PG_EVAL_WHNF);
	assert(pg_eval_readback(&machine, graph) == pg_term_restrict_bindings(&dimensions, variable, composite, 1, &center));
	pg_eval_destroy(&machine);
	/* A lambda-bound occurrence is not a free cube boundary occurrence. */
	const struct pg_term *bound = pg_lambda(graph, &center->variable, variable);
	assert(pg_alpha_equal(bound, pg_term_restrict_bindings(&dimensions, bound, composite, 1, &center)) == 1);
	assert(!pg_term_restrict_bindings(&dimensions, variable, zero, 1, &center));
	const struct pg_coordinate projection_coordinates[] = {{PG_AXIS, 0}};
	const struct pg_dimension_map *projection = pg_dimension_map(&dimensions, 2, 1, projection_coordinates);
	assert(!pg_term_restrict_bindings(&dimensions, variable, projection, 0, NULL));
	struct pg_dimension_map copied_identity = *identity;
	assert(pg_dimension_face(&dimensions, &copied_identity) == identity);
	assert(pg_binding_face(&dimensions, center->cube, &copied_identity) == center);
	assert(pg_term_restrict_bindings(&dimensions, variable, &copied_identity, 1, &center) == variable);
	const struct pg_coordinate repeated_axes[] = {{PG_AXIS, 0}, {PG_AXIS, 0}};
	const struct pg_dimension_map not_a_face = {2, 2, repeated_axes};
	assert(!pg_dimension_face(&dimensions, &not_a_face));
	assert(!pg_binding_face(&dimensions, center->cube, &not_a_face));
	assert(!pg_term_restrict_bindings(&dimensions, variable, &not_a_face, 0, NULL));
	assert(!pg_dimension_compose(&dimensions, &not_a_face, identity));
	pg_dimensions_destroy(&dimensions);
	puts("restriction: term faces compose and commute with beta without capturing bound variables");
}

static struct pg_reduced_binding conversion_binding(const void *owner, size_t i)
{
	return ((const struct pg_reduced_binding *)owner)[i];
}

static void conversion_test(struct pg_graph *graph)
{
	struct pg_whnf_work work;
	assert(pg_whnf_work_init(&work, graph) == 0);
	const struct pg_object *x = pg_binder(graph);
	const struct pg_object *y = pg_binder(graph);
	const struct pg_term *vx = pg_reference(graph, x);
	const struct pg_term *vy = pg_reference(graph, y);
	const struct pg_term *identity = pg_lambda(graph, x, vx);
	const struct pg_term *other_identity = pg_lambda(graph, y, vy);
	const struct pg_term *left = pg_lambda(graph, x, pg_application(graph, other_identity, vx));
	struct pg_comparison structural;
	assert(pg_comparison_init(&structural, left, identity, NULL, NULL) == 0);
	assert(pg_comparison_advance(&structural, 100) == PG_COMPARISON_DIFFERENT);
	pg_comparison_destroy(&structural);
	assert(pg_comparison_init(&structural, identity, pg_lambda(graph, y, vx), NULL, NULL) == 0);
	assert(pg_comparison_advance(&structural, 100) == PG_COMPARISON_DIFFERENT);
	pg_comparison_destroy(&structural);
	const struct pg_term *deep_left = vx, *deep_right = vy;
	for (size_t i = 0; i < 20000; ++i) {
		deep_left = pg_application(graph, deep_left, deep_left);
		deep_right = pg_application(graph, deep_right, deep_right);
	}
	deep_left = pg_lambda(graph, x, deep_left);
	deep_right = pg_lambda(graph, y, deep_right);
	struct pg_comparison whole;
	assert(pg_comparison_init(&structural, deep_left, deep_right, NULL, NULL) == 0);
	assert(pg_comparison_init(&whole, deep_left, deep_right, NULL, NULL) == 0);
	assert(pg_comparison_advance(&structural, 0) == PG_COMPARISON_PENDING);
	assert(pg_comparison_steps(&structural) == 0);
	while (pg_comparison_status(&structural) == PG_COMPARISON_PENDING) {
		uint64_t steps = pg_comparison_steps(&structural);
		pg_comparison_advance(&structural, 7);
		assert(pg_comparison_steps(&structural) - steps <= 7);
	}
	assert(pg_comparison_status(&structural) == PG_COMPARISON_EQUAL);
	assert(pg_comparison_advance(&whole, UINT64_MAX) == PG_COMPARISON_EQUAL);
	assert(pg_comparison_steps(&whole) == pg_comparison_steps(&structural));
	assert(pg_comparison_task_count(&structural) == 20002);
	pg_comparison_destroy(&structural);
	pg_comparison_destroy(&whole);
	assert(pg_alpha_equal(deep_left, deep_right) == 1);
	assert(pg_term_independent(deep_left, x) == 1);
	assert(pg_term_independent(deep_left->as.lambda.body, x) == 0);
	struct pg_conversion conversion;
	assert(pg_conversion_init(&conversion, &work, left, identity) == 0);
	assert(pg_conversion_advance(&conversion, 0) == PG_CONVERSION_PENDING);
	while (pg_conversion_advance(&conversion, 1) == PG_CONVERSION_PENDING) assert(pg_conversion_steps(&conversion) < 100);
	assert(pg_conversion_status(&conversion) == PG_CONVERSION_EQUAL);
	assert(left != identity);
	pg_conversion_destroy(&conversion);
	/* An identical body pointer does not identify a bound variable with a
	 * free variable on the opposite side. */
	assert(pg_conversion_init(&conversion, &work, identity, pg_lambda(graph, y, vx)) == 0);
	assert(pg_conversion_advance(&conversion, 100) == PG_CONVERSION_DIFFERENT);
	pg_conversion_destroy(&conversion);
	assert(pg_conversion_init(&conversion, &work, identity, other_identity) == 0);
	assert(pg_conversion_advance(&conversion, 100) == PG_CONVERSION_EQUAL);
	pg_conversion_destroy(&conversion);
	/* Alpha equality must not demand normalization of divergent subterms. */
	const struct pg_term *self_x = pg_lambda(graph, x, pg_application(graph, vx, vx));
	const struct pg_term *self_y = pg_lambda(graph, y, pg_application(graph, vy, vy));
	const struct pg_term *omega_x = pg_application(graph, self_x, self_x);
	const struct pg_term *omega_y = pg_application(graph, self_y, self_y);
	assert(omega_x != omega_y);
	assert(pg_conversion_init(&conversion, &work, omega_x, omega_y) == 0);
	assert(pg_conversion_advance(&conversion, 100) == PG_CONVERSION_EQUAL);
	assert(pg_whnf_steps(pg_whnf_request(&work, &pg_pure_policy, omega_x)) == 0);
	pg_conversion_destroy(&conversion);
	/* Compare a shared neutral callee before unfolding its quoted code, but
	 * retain normal-order beta when a visible Lambda erases its argument. */
	const struct pg_term *erase = pg_lambda(graph, x, vy);
	assert(!pg_conversion_init(&conversion, &work,
		pg_application(graph, erase, omega_x), pg_application(graph, erase, vx)));
	assert(pg_conversion_advance(&conversion, 1000) == PG_CONVERSION_EQUAL);
	assert(pg_whnf_steps(pg_whnf_request(&work, &pg_pure_policy, omega_x)) == 0);
	pg_conversion_destroy(&conversion);
	/* A false result index must not normalize a shared recursive domain.
	 * Both the weak and the stronger comparison preserve rigid congruence. */
	const struct pg_term *pi_left = pg_pi(graph, omega_x, x, vx);
	const struct pg_term *pi_right = pg_pi(graph, omega_x, x, vy);
	assert(!pg_conversion_init(&conversion, &work, pi_left, pi_right));
	assert(pg_conversion_advance(&conversion, 10000) == PG_CONVERSION_DIFFERENT);
	assert(!pg_conversion_certificate(&conversion));
	assert(pg_whnf_steps(pg_whnf_request(&work, &pg_pure_policy, omega_x)) == 0);
	pg_conversion_destroy(&conversion);
	/* Reduction elsewhere must still compare recursive subterms structurally,
	 * under the enclosing alpha map rather than an empty binding scope. */
	const struct pg_object *z = pg_binder(graph);
	const struct pg_term *pair = pg_reference(graph, pg_binder(graph));
	const struct pg_term *wrapped_y = pg_application(graph,
		pg_lambda(graph, z, pg_reference(graph, z)), vy);
	const struct pg_term *mixed_left = pg_lambda(graph, x,
		pg_application(graph, pg_application(graph, pair, vx), omega_x));
	const struct pg_term *mixed_right = pg_lambda(graph, y,
		pg_application(graph, pg_application(graph, pair, wrapped_y), omega_y));
	assert(!pg_alpha_equal(mixed_left, mixed_right));
	assert(pg_conversion_init(&conversion, &work, mixed_left, mixed_right) == 0);
	assert(pg_conversion_advance(&conversion, 1000) == PG_CONVERSION_EQUAL);
	assert(pg_whnf_steps(pg_whnf_request(&work, &pg_pure_policy, omega_x)) == 0);
	pg_conversion_destroy(&conversion);
	const struct pg_term *dag_x = vx;
	const struct pg_term *dag_y = vy;
	for (size_t i = 0; i < 40; ++i) {
		dag_x = pg_application(graph, dag_x, dag_x);
		dag_y = pg_application(graph, dag_y, dag_y);
	}
	assert(pg_conversion_init(&conversion, &work, pg_lambda(graph, x, dag_x), pg_lambda(graph, y, dag_y)) == 0);
	assert(pg_conversion_advance(&conversion, 10000) == PG_CONVERSION_EQUAL);
	assert(pg_conversion_task_count(&conversion) < 100);
	pg_conversion_destroy(&conversion);
	/* Distinct inputs that expose the exact same DAG need a bounded structural
	 * probe and one reduction task, not an expansion of the shared DAG. */
	const struct pg_term *beta_dag = pg_application(graph, identity, dag_x);
	assert(beta_dag != dag_x);
	assert(pg_conversion_init(&conversion, &work, beta_dag, dag_x) == 0);
	assert(pg_conversion_advance(&conversion, 10000) == PG_CONVERSION_EQUAL);
	assert(pg_conversion_task_count(&conversion) == 4);
	pg_conversion_destroy(&conversion);
	const struct pg_term *self = pg_lambda(graph, x, pg_application(graph, vx, vx));
	const struct pg_term *omega = pg_application(graph, self, self);
	assert(pg_conversion_init(&conversion, &work, omega, vy) == 0);
	assert(pg_conversion_advance(&conversion, 100) == PG_CONVERSION_PENDING);
	assert(pg_conversion_advance(&conversion, 100) == PG_CONVERSION_PENDING);
	pg_conversion_destroy(&conversion);
	assert(pg_conversion_init(&conversion, &work, omega, omega) == 0);
	assert(pg_conversion_advance(&conversion, 0) == PG_CONVERSION_EQUAL);
	pg_conversion_destroy(&conversion);
	/* Substitution congruence consumes issued pure receipts, never a claimed
	 * pair of endpoints or a result produced by an arbitrary runtime policy. */
	struct pg_substitution_work substitution;
	assert(!pg_substitution_work_init(&substitution, graph));
	const struct pg_term *redex = pg_application(graph, identity, vy);
	struct pg_nf_job *nf = pg_nf_request(&work, &pg_pure_policy, redex);
	assert(pg_nf_advance(nf, 10000) == PG_NF_DONE && pg_nf_result(nf) == vy);
	const struct pg_reduction_certificate *receipt = pg_nf_certificate(nf);
	struct pg_reduced_binding image = {{x, redex}, receipt};
	const struct pg_term *template = pg_application(graph, vx, vx);
	const struct pg_term *instance = pg_application(graph, redex, redex), *right = pg_application(graph, vy, vy);
	const struct pg_conversion_certificate *congruence = pg_conversion_substitution(&substitution, instance, right, template, 1, &image, conversion_binding);
	assert(congruence && pg_conversion_left(congruence) == instance && pg_conversion_right(congruence) == right);
	assert(!pg_conversion_substitution(&substitution, right, right, template, 1, &image, conversion_binding));
	assert(!pg_conversion_substitution(&substitution, instance, instance, template, 1, &image, conversion_binding));
	image.binding.value = vx;
	assert(!pg_conversion_substitution(&substitution, instance, right, template, 1, &image, conversion_binding));
	image.binding.value = redex;
	nf = pg_nf_request(&work, &pg_beta_policy, redex);
	assert(pg_nf_advance(nf, 10000) == PG_NF_DONE);
	image.reduction = pg_nf_certificate(nf);
	assert(!pg_conversion_substitution(&substitution, instance, right, template, 1, &image, conversion_binding));
	image.reduction = NULL;
	assert(pg_conversion_substitution(&substitution, instance, instance, template, 1, &image, conversion_binding));
	assert(!pg_conversion_substitution(&substitution, instance, right, template, 1, &image, NULL));
	image.binding.binder = NULL;
	assert(!pg_conversion_substitution(&substitution, instance, instance, template, 1, &image, conversion_binding));
	image.binding = (struct pg_binding_value){x, NULL};
	assert(!pg_conversion_substitution(&substitution, instance, instance, template, 1, &image, conversion_binding));
	assert(!pg_conversion_substitution(&substitution, instance, instance, template, SIZE_MAX, &image, conversion_binding));
	assert(pg_conversion_substitution(&substitution, identity, identity, identity, 0, NULL, NULL));
	/* Unchanged prefix and shadowed images remain ordered inputs; the reader
	 * does not survive checking, and every supplied receipt is validated. */
	struct pg_reduced_binding images[] = {
		{{y, vx}, NULL}, {{x, vx}, NULL}, {{x, redex}, receipt}};
	const struct pg_term *mixed = pg_application(graph, vx, vy);
	const struct pg_term *old_mixed = pg_application(graph, redex, vx);
	const struct pg_term *new_mixed = pg_application(graph, vy, vx);
	congruence = pg_conversion_substitution(&substitution, old_mixed, new_mixed, mixed, 3, images, conversion_binding);
	assert(congruence && pg_conversion_left(congruence) == old_mixed && pg_conversion_right(congruence) == new_mixed);
	images[0].binding.value = vy;
	assert(pg_conversion_right(congruence) == new_mixed);
	assert(!pg_conversion_substitution(&substitution, old_mixed, new_mixed, mixed, 3, images, conversion_binding));
	images[0].binding.value = vx;
	images[1].reduction = receipt;
	assert(!pg_conversion_substitution(&substitution, old_mixed, new_mixed, mixed, 3, images, conversion_binding));
	pg_substitution_work_destroy(&substitution);
	pg_whnf_work_destroy(&work);
	puts("conversion: explicit beta comparison, binder scope, shared DAG and pending divergence passed");
}

static int reduction_child(void *owner, const void *key, size_t index, const void **child)
{
	(void)owner;
	const struct pg_reduction_certificate *certificate = key;
	if (!index) {
		*child = pg_reduction_normality(certificate);
		return *child ? 1 : 2;
	}
	--index;
	const struct pg_reduction_phase *phase = pg_reduction_phases(certificate);
	for (size_t i = 0; phase && i < index / 3; ++i) phase = phase->previous;
	if (!phase) return 0;
	*child = index % 3 ? phase->children[index % 3 - 1] : phase->head;
	return *child ? 1 : 2;
}

static void nf_dependencies(struct pg_graph *graph, const struct pg_reduction_certificate *certificate)
{
	assert(pg_reduction_kind(certificate) == PG_REDUCTION_NF);
	const struct pg_reduction_certificate *normality = pg_reduction_normality(certificate);
	if (normality) {
		assert(!pg_reduction_phases(certificate));
		assert(pg_reduction_source(certificate) == pg_reduction_target(certificate));
		assert(pg_reduction_target(normality) == pg_reduction_source(certificate));
		assert(pg_reduction_kind(normality) == PG_REDUCTION_NF);
		assert(pg_reduction_policy(normality) == pg_reduction_policy(certificate));
		return;
	}
	const struct pg_term *expected = pg_reduction_target(certificate);
	size_t count = 0;
	for (const struct pg_reduction_phase *phase = pg_reduction_phases(certificate); phase; phase = phase->previous) {
		assert(++count < 1000 && phase->rebuilt == expected);
		assert(pg_reduction_kind(phase->head) == PG_REDUCTION_WHNF);
		assert(pg_reduction_policy(phase->head) == pg_reduction_policy(certificate));
		const struct pg_term *body = pg_reduction_target(phase->head);
		const struct pg_term *rebuilt = body;
		if (phase->children[0]) {
			const struct pg_reduction_certificate *left = phase->children[0];
			assert(pg_reduction_kind(left) == PG_REDUCTION_NF);
			assert(pg_reduction_policy(left) == pg_reduction_policy(certificate));
			if (body->kind == PG_LAMBDA) {
				assert(!phase->children[1] && pg_reduction_source(left) == body->as.lambda.body);
				rebuilt = pg_lambda(graph, body->as.lambda.binder, pg_reduction_target(left));
			} else {
				const struct pg_reduction_certificate *right = phase->children[1];
				assert(body->kind == PG_APPLICATION && right);
				assert(pg_reduction_source(left) == body->as.application.function);
				assert(pg_reduction_source(right) == body->as.application.argument);
				assert(pg_reduction_kind(right) == PG_REDUCTION_NF);
				assert(pg_reduction_policy(right) == pg_reduction_policy(certificate));
				rebuilt = pg_application(graph, pg_reduction_target(left), pg_reduction_target(right));
			}
		} else assert(!phase->children[1]);
		assert(rebuilt == phase->rebuilt);
		expected = pg_reduction_source(phase->head);
	}
	assert(count && expected == pg_reduction_source(certificate));
}

static void reduction_congruence_test(struct pg_graph *graph)
{
	const struct pg_object *binder = pg_binder(graph);
	const struct pg_term *x = pg_reference(graph, binder);
	const struct pg_term *y = pg_reference(graph, pg_binder(graph));
	const struct pg_term *lambda = pg_lambda(graph, binder, x);
	/* Synthetic premises test only the congruence rule, not leaf acceptance. */
	struct pg_reduction_certificate head = {.kind = PG_REDUCTION_WHNF,
		.policy = &pg_beta_policy, .source = lambda, .target = lambda};
	struct pg_reduction_certificate child = {.kind = PG_REDUCTION_NF,
		.policy = &pg_beta_policy, .source = x, .target = y};
	assert(pg_reduction_phase_rebuild(graph, NULL, &head, &child, NULL) == pg_lambda(graph, binder, y));
	assert(pg_reduction_phase_rebuild(graph, NULL, &head, NULL, NULL) == lambda);
	assert(!pg_reduction_prefix(graph, &head, NULL, NULL));
	assert(!pg_reduction_prefix(NULL, &head, &child, NULL));
	assert(!pg_reduction_prefix(graph, NULL, &child, NULL));
	assert(!pg_reduction_phase_rebuild(graph, NULL, &head, &child, &child));
	assert(!pg_reduction_phase_rebuild(graph, NULL, &head, NULL, &child));
	assert(!pg_reduction_phase_rebuild(graph, NULL, NULL, &child, NULL));
	struct pg_reduction_certificate bad = child;
	bad.kind = PG_REDUCTION_WHNF;
	assert(!pg_reduction_phase_rebuild(graph, NULL, &head, &bad, NULL));
	assert(!pg_reduction_prefix(graph, &head, &bad, NULL));
	bad = child;
	bad.policy = &pg_pure_policy;
	assert(!pg_reduction_phase_rebuild(graph, NULL, &head, &bad, NULL));
	assert(!pg_reduction_prefix(graph, &head, &bad, NULL));
	bad = child;
	bad.source = y;
	assert(!pg_reduction_phase_rebuild(graph, NULL, &head, &bad, NULL));
	assert(!pg_reduction_prefix(graph, &head, &bad, NULL));
	bad = child;
	bad.target = NULL;
	assert(!pg_reduction_phase_rebuild(graph, NULL, &head, &bad, NULL));
	bad = head;
	bad.kind = PG_REDUCTION_NF;
	assert(!pg_reduction_phase_rebuild(graph, NULL, &bad, NULL, NULL));
	bad = head;
	bad.policy = NULL;
	assert(!pg_reduction_phase_rebuild(graph, NULL, &bad, NULL, NULL));
	head.source = head.target = pg_application(graph, x, x);
	assert(pg_reduction_phase_rebuild(graph, NULL, &head, &child, &child) == pg_application(graph, y, y));
	assert(!pg_reduction_phase_rebuild(graph, NULL, &head, &child, NULL));
	bad = child;
	bad.source = y;
	assert(!pg_reduction_phase_rebuild(graph, NULL, &head, &child, &bad));
	assert(!pg_reduction_phase_rebuild(graph, NULL, &head, &bad, &child));
	bad = child;
	bad.policy = &pg_pure_policy;
	assert(!pg_reduction_phase_rebuild(graph, NULL, &head, &child, &bad));
	head.source = head.target = x;
	assert(pg_reduction_phase_rebuild(graph, NULL, &head, NULL, NULL) == x);
	assert(!pg_reduction_phase_rebuild(graph, NULL, &head, &child, NULL));
	struct pg_reduction_phase previous = {.head = &head, .rebuilt = x};
	assert(pg_reduction_phase_rebuild(graph, &previous, &head, NULL, NULL) == x);
	previous.rebuilt = y;
	assert(!pg_reduction_phase_rebuild(graph, &previous, &head, NULL, NULL));
	previous.rebuilt = x;
	bad = head;
	bad.policy = &pg_pure_policy;
	previous.head = &bad;
	assert(!pg_reduction_phase_rebuild(graph, &previous, &head, NULL, NULL));
	previous.head = NULL;
	assert(!pg_reduction_phase_rebuild(graph, &previous, &head, NULL, NULL));
	assert(pg_reduction_nf_terminal(NULL, &head));
	head.source = head.target = lambda;
	assert(!pg_reduction_nf_terminal(NULL, &head));
	previous = (struct pg_reduction_phase){.head = &head, .rebuilt = lambda, .children = {&child, NULL}};
	assert(pg_reduction_nf_terminal(&previous, &head));
	head.target = pg_lambda(graph, binder, y);
	assert(!pg_reduction_nf_terminal(&previous, &head));
	head.target = lambda;
	previous.children[0] = NULL;
	assert(!pg_reduction_nf_terminal(&previous, &head));
	puts("NF congruence: shared reconstruction rejects mismatched premise endpoints, kinds and policies");
}

static void normal_form_test(struct pg_graph *graph)
{
	struct pg_whnf_work split_work, whole_work;
	assert(pg_whnf_work_init(&split_work, graph) == 0);
	assert(pg_whnf_work_init(&whole_work, graph) == 0);
	const struct pg_object *x = pg_binder(graph), *u = pg_binder(graph);
	const struct pg_term *vx = pg_reference(graph, x), *vu = pg_reference(graph, u);
	const struct pg_term *identity = pg_lambda(graph, x, vx);
	const struct pg_term *delayed_unit = pg_lambda(graph, x, pg_application(graph,
		pg_reference(graph, &pg_return_operation), pg_application(graph, identity, vx)));
	const struct pg_term *term = pg_application(graph, pg_reference(graph, &pg_thunk_operation),
		pg_application(graph, pg_application(graph, pg_reference(graph, &pg_fold_operation),
			pg_application(graph, pg_reference(graph, &pg_force_operation), vu)), delayed_unit));
	struct pg_nf_job *split = pg_nf_request(&split_work, &pg_pure_policy, term);
	assert(split && pg_nf_request(&split_work, &pg_pure_policy, term) == split);
	assert(split_work.jobs.count == 0 && !pg_nf_result(split));
	assert(pg_nf_advance(split, 0) == PG_NF_PENDING && pg_nf_steps(split) == 0);
	assert(!pg_nf_certificate(split));
	const struct pg_reduction_certificate *prefix = NULL;
	assert(pg_nf_prefix_certificate(NULL, &prefix) == -1 && !prefix);
	assert(pg_nf_prefix_certificate(split, &prefix) == 0 && !prefix);
	assert(pg_nf_prefix_certificate(split, NULL) == -1);
	while (!prefix) {
		assert(pg_nf_status(split) == PG_NF_PENDING && pg_nf_steps(split) < 10000);
		pg_nf_advance(split, 1);
		assert(pg_nf_prefix_certificate(split, &prefix) >= 0);
	}
	assert(pg_nf_status(split) == PG_NF_PENDING && !pg_nf_certificate(split));
	assert(pg_reduction_kind(prefix) == PG_REDUCTION_PREFIX);
	assert(pg_reduction_source(prefix) == term && pg_reduction_target(prefix) != vu);
	assert(pg_reduction_head_congruence(prefix));
	assert(pg_reduction_find(&split_work, &pg_pure_policy, term, PG_REDUCTION_PREFIX) == prefix);
	assert(!pg_reduction_find(&split_work, &pg_beta_policy, term, PG_REDUCTION_PREFIX));
	assert(!pg_reduction_find(&split_work, &pg_pure_policy, term, PG_REDUCTION_NF));
	assert(pg_nf_remember(&split_work, prefix) == -1);
	uint64_t prefix_steps = pg_nf_steps(split);
	const struct pg_reduction_certificate *same_prefix = NULL;
	assert(pg_nf_prefix_certificate(split, &same_prefix) == 1 && same_prefix == prefix);
	assert(pg_nf_steps(split) == prefix_steps);
	while (pg_nf_status(split) == PG_NF_PENDING) {
		uint64_t steps = pg_nf_steps(split);
		pg_nf_advance(split, 1);
		assert(pg_nf_steps(split) == steps + 1 && steps < 10000);
	}
	assert(pg_nf_status(split) == PG_NF_DONE && pg_nf_result(split) == vu);
	assert(pg_reduction_source(pg_nf_certificate(split)) == term);
	assert(pg_reduction_target(pg_nf_certificate(split)) == vu);
	assert(pg_reduction_policy(pg_nf_certificate(split)) == &pg_pure_policy);
	nf_dependencies(graph, pg_nf_certificate(split));
	struct pg_nf_job *whole = pg_nf_request(&whole_work, &pg_pure_policy, term);
	assert(pg_nf_advance(whole, 10000) == PG_NF_DONE);
	assert(pg_nf_result(whole) == vu && pg_nf_steps(whole) == pg_nf_steps(split));
	assert(pg_nf_prefix_certificate(whole, &same_prefix) == 1);
	assert(pg_alpha_equal(pg_reduction_target(same_prefix), pg_reduction_target(prefix)) == 1);
	struct pg_whnf_job *prefix_head = pg_whnf_request(&whole_work, &pg_pure_policy, pg_reduction_target(prefix));
	assert(pg_whnf_advance(prefix_head, 10000) == PG_EVAL_WHNF && pg_whnf_result(prefix_head) == vu);
	size_t count = split_work.normal_forms.count, terms = graph->terms.count;
	uint64_t steps = pg_nf_steps(split);
	assert(pg_nf_advance(pg_nf_request(&split_work, &pg_pure_policy, term), 10000) == PG_NF_DONE);
	assert(pg_nf_steps(split) == steps && split_work.normal_forms.count == count && graph->terms.count == terms);
	struct pg_nf_job *beta = pg_nf_request(&split_work, &pg_beta_policy, term);
	assert(beta != split && pg_nf_advance(beta, 10000) == PG_NF_DONE);
	assert(pg_nf_result(beta) != vu);
	nf_dependencies(graph, pg_nf_certificate(beta));
	/* NF strengthens comparison, not the runtime WHNF strategy. */
	struct pg_whnf_job *weak = pg_whnf_request(&split_work, &pg_pure_policy, term);
	assert(pg_whnf_advance(weak, 10000) == PG_EVAL_WHNF && pg_whnf_result(weak) == term);
	struct pg_conversion conversion;
	assert(pg_conversion_init(&conversion, &whole_work, vu, term) == 0);
	assert(pg_conversion_advance(&conversion, 10000) == PG_CONVERSION_EQUAL);
	assert(pg_conversion_certificate(&conversion));
	uint64_t comparison_steps = pg_conversion_steps(&conversion);
	pg_conversion_destroy(&conversion);
	assert(pg_conversion_init(&conversion, &split_work, vu, term) == 0);
	while (pg_conversion_advance(&conversion, 1) == PG_CONVERSION_PENDING)
		assert(pg_conversion_steps(&conversion) <= comparison_steps);
	assert(pg_conversion_status(&conversion) == PG_CONVERSION_EQUAL);
	assert(pg_conversion_steps(&conversion) == comparison_steps);
	pg_conversion_destroy(&conversion);
	/* Rigid outer structure does not make its fields opaque: a field whose
	 * parent contracts only after child normalization still converts. */
	const struct pg_term *recursive_body = pg_lambda(graph, x, pg_application(graph, vx, vx));
	const struct pg_term *recursive = pg_application(graph, recursive_body, recursive_body);
	const struct pg_term *rigid_left = pg_pi(graph, recursive, x, vu);
	const struct pg_term *rigid_right = pg_pi(graph, recursive, x, term);
	assert(!pg_conversion_init(&conversion, &split_work, rigid_left, rigid_right));
	assert(pg_conversion_advance(&conversion, 10000) == PG_CONVERSION_EQUAL);
	assert(pg_conversion_certificate(&conversion));
	assert(pg_whnf_steps(pg_whnf_request(&split_work, &pg_pure_policy, recursive)) == 0);
	pg_conversion_destroy(&conversion);
	/* Interleaved requests reuse child progress, with no per-parent copy. */
	const struct pg_term *body = pg_application(graph, identity, vu);
	struct pg_nf_job *child = pg_nf_request(&split_work, &pg_beta_policy, body);
	assert(pg_nf_advance(child, 1) == PG_NF_PENDING);
	struct pg_nf_job *parent = pg_nf_request(&split_work, &pg_beta_policy, pg_lambda(graph, x, body));
	assert(pg_nf_advance(parent, 10000) == PG_NF_DONE);
	assert(pg_nf_status(child) == PG_NF_DONE && pg_nf_result(child) == vu);
	assert(pg_nf_result(parent) == pg_lambda(graph, x, vu));
	struct pg_nf_job *answer = pg_nf_request(&split_work, &pg_beta_policy, pg_nf_result(parent));
	assert(pg_nf_status(answer) == PG_NF_DONE && pg_nf_steps(answer) == 0);
	assert(pg_reduction_source(pg_nf_certificate(answer)) == pg_nf_result(parent));
	assert(pg_reduction_target(pg_nf_certificate(answer)) == pg_nf_result(parent));
	nf_dependencies(graph, pg_nf_certificate(parent));
	nf_dependencies(graph, pg_nf_certificate(answer));
	assert(pg_reduction_normality(pg_nf_certificate(answer)) == pg_nf_certificate(parent));
	assert(pg_nf_prefix_certificate(answer, &same_prefix) == 1);
	assert(pg_reduction_source(same_prefix) == pg_nf_result(parent));
	assert(pg_reduction_target(same_prefix) == pg_nf_result(parent));
	assert(pg_reduction_normality(same_prefix) == pg_nf_certificate(answer));
	assert(pg_nf_steps(answer) == 0 && pg_nf_remember(&split_work, same_prefix) == -1);
	const struct pg_reduction_phase *parent_phase = pg_reduction_phases(pg_nf_certificate(parent));
	assert(parent_phase->previous->children[0] == pg_nf_certificate(child));
	/* Demand the head before descending: a discarded divergent argument does
	 * not prevent normalization. Under a retained thunk it does remain pending. */
	const struct pg_term *self = pg_lambda(graph, x, pg_application(graph, vx, vx));
	const struct pg_term *omega = pg_application(graph, self, self);
	struct pg_nf_job *discarded = pg_nf_request(&split_work, &pg_pure_policy,
		pg_application(graph, pg_lambda(graph, x, vu), omega));
	assert(pg_nf_advance(discarded, 10000) == PG_NF_DONE && pg_nf_result(discarded) == vu);
	struct pg_nf_job *divergent = pg_nf_request(&split_work, &pg_pure_policy,
		pg_application(graph, pg_reference(graph, &pg_thunk_operation), omega));
	assert(pg_nf_advance(divergent, 100) == PG_NF_PENDING && !pg_nf_result(divergent));
	assert(pg_nf_advance(divergent, 100) == PG_NF_PENDING);
	assert(!pg_nf_certificate(divergent));
	assert(pg_conversion_init(&conversion, &split_work, vu,
		pg_application(graph, pg_reference(graph, &pg_thunk_operation), omega)) == 0);
	assert(pg_conversion_advance(&conversion, 1000) == PG_CONVERSION_PENDING);
	assert(!pg_conversion_certificate(&conversion));
	pg_conversion_destroy(&conversion);
	const struct pg_term *deep = vu;
	for (size_t i = 0; i < 10000; ++i) deep = pg_lambda(graph, pg_binder(graph), deep);
	struct pg_nf_job *nested = pg_nf_request(&split_work, &pg_pure_policy, deep);
	assert(pg_nf_advance(nested, 1000000) == PG_NF_DONE && pg_nf_result(nested) == deep);
	const struct pg_term *dag = vu;
	for (size_t i = 0; i < 20; ++i) dag = pg_application(graph, dag, dag);
	count = split_work.normal_forms.count;
	struct pg_nf_job *shared = pg_nf_request(&split_work, &pg_beta_policy, dag);
	assert(pg_nf_advance(shared, 100000) == PG_NF_DONE && pg_nf_result(shared) == dag);
	assert(split_work.normal_forms.count - count <= 21);
	struct pg_dag dependencies;
	assert(!pg_dag_init(&dependencies, reduction_child, NULL));
	assert(!pg_dag_add(&dependencies, pg_nf_certificate(shared)));
	/* A duplicated child edge must not expand a binary tree of receipts. */
	assert(dependencies.count <= 100);
	assert(!pg_dag_add(&dependencies, pg_nf_certificate(split)));
	assert(!pg_dag_add(&dependencies, pg_nf_certificate(beta)));
	assert(!pg_dag_add(&dependencies, pg_nf_certificate(answer)));
	assert(!pg_dag_add(&dependencies, pg_nf_certificate(nested)));
	assert(dependencies.count < 40000);
	for (const struct pg_dag_node *node = dependencies.first; node; node = node->next) {
		const struct pg_reduction_certificate *receipt = node->key;
		for (size_t i = 0; ; ++i) {
			const void *child = NULL;
			int edge = reduction_child(NULL, receipt, i, &child);
			if (!edge) break;
			if (edge == 2) continue;
			const struct pg_dag_node *premise = pg_dag_find(&dependencies, child);
			assert(premise && premise->id < node->id);
		}
		const struct pg_reduction_certificate *normality = pg_reduction_normality(receipt);
		if (normality) {
			assert(pg_dag_find(&dependencies, normality)->id < node->id);
			assert(pg_reduction_target(normality) == pg_reduction_source(receipt));
			assert(pg_reduction_kind(normality) == pg_reduction_kind(receipt));
			assert(pg_reduction_policy(normality) == pg_reduction_policy(receipt));
		}
		if (pg_reduction_kind(receipt) == PG_REDUCTION_NF) nf_dependencies(graph, receipt);
	}
	const struct pg_reduction_certificate *retained = pg_nf_certificate(parent);
	const struct pg_reduction_certificate *retained_normality = pg_nf_certificate(answer);
	pg_whnf_work_destroy(&whole_work);
	pg_whnf_work_destroy(&split_work);
	nf_dependencies(graph, retained);
	nf_dependencies(graph, retained_normality);
	/* Certificates and every reachable dependency outlive mutable job stores. */
	for (const struct pg_dag_node *node = dependencies.first; node; node = node->next)
		assert(pg_reduction_source(node->key) && pg_reduction_target(node->key));
	pg_dag_destroy(&dependencies);
	puts("normal forms: shared pure work, parent contraction, policies, split fuel and suspended divergence passed");
}

static void beta_work_test(struct pg_graph *graph)
{
	struct pg_whnf_work work;
	assert(pg_whnf_work_init(&work, graph) == 0);
	const struct pg_object *x = pg_binder(graph);
	const struct pg_object *y = pg_binder(graph);
	const struct pg_term *vx = pg_reference(graph, x);
	const struct pg_term *vy = pg_reference(graph, y);
	const struct pg_term *identity = pg_lambda(graph, x, vx);
	const struct pg_term *input = pg_application(graph, identity, vy);
	struct pg_whnf_job *job = pg_whnf_request(&work, &pg_beta_policy, input);
	assert(job && job == pg_whnf_request(&work, &pg_beta_policy, input));
	assert(pg_whnf_status(job) == PG_EVAL_PENDING);
	assert(pg_whnf_steps(job) == 0 && !pg_whnf_result(job));
	assert(pg_whnf_advance(job, 0) == PG_EVAL_PENDING);
	assert(pg_whnf_advance(job, 1) == PG_EVAL_PENDING);
	assert(pg_whnf_steps(job) == 1);
	assert(job == pg_whnf_request(&work, &pg_beta_policy, input));
	assert(pg_whnf_advance(job, 100) == PG_EVAL_WHNF);
	assert(pg_whnf_result(job) == vy);
	uint64_t steps = pg_whnf_steps(job);
	assert(pg_whnf_advance(job, 100) == PG_EVAL_WHNF);
	assert(pg_whnf_steps(job) == steps);
	assert(input != vy && pg_application(graph, identity, vy) == input);
	struct pg_whnf_job *normal = pg_whnf_request(&work, &pg_beta_policy, vy);
	assert(normal != job && pg_whnf_status(normal) == PG_EVAL_WHNF);
	assert(pg_whnf_steps(normal) == 0 && pg_whnf_advance(normal, 100) == PG_EVAL_WHNF);
	assert(pg_whnf_steps(normal) == 0);
	assert(pg_reduction_source(pg_whnf_certificate(job)) == input);
	assert(pg_reduction_source(pg_whnf_certificate(normal)) == vy);
	assert(pg_reduction_target(pg_whnf_certificate(normal)) == vy);
	assert(pg_reduction_normality(pg_whnf_certificate(normal)) == pg_whnf_certificate(job));
	const struct pg_eval_policy separate_policy = {NULL};
	struct pg_whnf_job *separate = pg_whnf_request(&work, &separate_policy, vy);
	assert(separate != normal && pg_whnf_status(separate) == PG_EVAL_PENDING);
	const struct pg_term *vz = pg_reference(graph, pg_binder(graph));
	struct pg_whnf_job *waiting = pg_whnf_request(&work, &pg_beta_policy, vz);
	assert(pg_whnf_advance(waiting, 1) == PG_EVAL_PENDING);
	struct pg_whnf_job *reaches = pg_whnf_request(&work, &pg_beta_policy,
		pg_application(graph, identity, vz));
	assert(pg_whnf_advance(reaches, 100) == PG_EVAL_WHNF);
	assert(pg_whnf_status(waiting) == PG_EVAL_WHNF && pg_whnf_result(waiting) == vz);
	assert(pg_whnf_steps(waiting) == 1 && pg_whnf_advance(waiting, 100) == PG_EVAL_WHNF);
	assert(pg_whnf_steps(waiting) == 1);
	/* Both requests enter the same lambda body but capture different values. */
	const struct pg_term *constant = pg_lambda(graph, x, pg_lambda(graph, y, vx));
	struct pg_whnf_job *left = pg_whnf_request(&work, &pg_beta_policy, pg_application(graph, constant, vx));
	struct pg_whnf_job *right = pg_whnf_request(&work, &pg_beta_policy, pg_application(graph, constant, vy));
	assert(left != right);
	assert(pg_whnf_advance(left, 100) == PG_EVAL_WHNF);
	assert(pg_whnf_advance(right, 100) == PG_EVAL_WHNF);
	assert(pg_whnf_result(left)->as.lambda.body == vx);
	assert(pg_whnf_result(right)->as.lambda.body == vy);
	const struct pg_term *stable = pg_whnf_result(left);
	assert(pg_whnf_advance(left, 100) == PG_EVAL_WHNF);
	assert(pg_whnf_result(left) == stable);
	const struct pg_term *self = pg_lambda(graph, x, pg_application(graph, vx, vx));
	struct pg_whnf_job *loop = pg_whnf_request(&work, &pg_beta_policy, pg_application(graph, self, self));
	assert(pg_whnf_advance(loop, 30) == PG_EVAL_PENDING);
	assert(pg_whnf_advance(loop, 30) == PG_EVAL_PENDING);
	assert(pg_whnf_steps(loop) == 60 && !pg_whnf_result(loop));
	const struct pg_term *deep = vx, *deep_expected = vy;
	for (size_t i = 0; i < 5000; ++i) {
		deep = pg_application(graph, deep, deep);
		deep_expected = pg_application(graph, deep_expected, deep_expected);
	}
	const struct pg_term *deep_input = pg_application(graph,
		pg_lambda(graph, x, pg_lambda(graph, y, deep)), vy);
	struct pg_whnf_job *deep_job = pg_whnf_request(&work, &pg_beta_policy, deep_input);
	assert(pg_whnf_advance(deep_job, 100) == PG_EVAL_PENDING);
	assert(!pg_whnf_result(deep_job)); /* WHNF execution is short; readback is not. */
	while (pg_whnf_status(deep_job) == PG_EVAL_PENDING) {
		steps = pg_whnf_steps(deep_job);
		assert(!pg_whnf_result(deep_job));
		pg_whnf_advance(deep_job, 11);
		assert(pg_whnf_steps(deep_job) - steps <= 11);
		assert(pg_whnf_request(&work, &pg_beta_policy, deep_input) == deep_job);
	}
	const struct pg_term *deep_result = pg_whnf_result(deep_job);
	assert(deep_result && deep_result->kind == PG_LAMBDA);
	assert(deep_result->as.lambda.binder != y);
	assert(deep_result->as.lambda.body == deep_expected);
	struct pg_whnf_work whole_work;
	assert(pg_whnf_work_init(&whole_work, graph) == 0);
	struct pg_whnf_job *whole_job = pg_whnf_request(&whole_work, &pg_beta_policy, deep_input);
	assert(pg_whnf_advance(whole_job, UINT64_MAX) == PG_EVAL_WHNF);
	assert(pg_whnf_steps(whole_job) == pg_whnf_steps(deep_job));
	assert(pg_whnf_result(whole_job)->as.lambda.body == deep_expected);
	assert(pg_whnf_result(whole_job) != deep_result); /* No alpha interning. */
	pg_whnf_work_destroy(&whole_work);
	assert(pg_whnf_work_init(&whole_work, graph) == 0);
	whole_job = pg_whnf_request(&whole_work, &pg_beta_policy, deep_input);
	assert(pg_whnf_advance(whole_job, 100) == PG_EVAL_PENDING);
	pg_whnf_work_destroy(&whole_work); /* Release suspended readback and closures. */
	const struct pg_term *neutral_body = pg_application(graph,
		pg_application(graph, vy, vx), identity);
	struct pg_whnf_job *neutral_job = pg_whnf_request(&work, &pg_beta_policy,
		pg_application(graph, pg_lambda(graph, x, neutral_body), vy));
	while (pg_whnf_advance(neutral_job, 1) == PG_EVAL_PENDING)
		assert(!pg_whnf_result(neutral_job));
	const struct pg_term *neutral_expected = pg_application(graph,
		pg_application(graph, vy, vy), identity);
	assert(pg_alpha_equal(pg_whnf_result(neutral_job), neutral_expected) == 1);
	/* Both indexes share registration, not normalization modes or progress. */
	struct pg_nf_job *nf_loop = pg_nf_request(&work, &pg_beta_policy, pg_application(graph, self, self));
	assert(nf_loop && pg_nf_advance(nf_loop, 5) == PG_NF_PENDING);
	uint64_t weak_steps = pg_whnf_steps(loop), strong_steps = pg_nf_steps(nf_loop);
	for (size_t i = 0; i < 1000; ++i) {
		const struct pg_term *input = pg_reference(graph, pg_binder(graph));
		assert(pg_whnf_request(&work, &pg_beta_policy, input));
		assert(pg_nf_request(&work, &pg_beta_policy, input));
	}
	assert(pg_nf_request(&work, &pg_beta_policy, pg_application(graph, self, self)) == nf_loop);
	assert(pg_nf_steps(nf_loop) == strong_steps && pg_whnf_steps(loop) == weak_steps);
	assert(job == pg_whnf_request(&work, &pg_beta_policy, input));
	assert(pg_whnf_result(job) == vy);
	assert(!pg_whnf_request(&work, &pg_beta_policy, NULL));
	assert(!pg_nf_request(&work, NULL, input) && !pg_whnf_request(&work, NULL, input));
	pg_whnf_work_destroy(&work);
	assert(stable->as.lambda.body == vx);
	puts("beta work: shared pending jobs, stable answers, split fuel and environment isolation passed");
}

static void substitution_test(struct pg_graph *graph)
{
	const struct pg_object *x = pg_binder(graph);
	const struct pg_object *y = pg_binder(graph);
	const struct pg_term *vx = pg_reference(graph, x);
	const struct pg_term *vy = pg_reference(graph, y);
	struct pg_binding_value bindings[] = {{x, vy}, {y, vx}};
	const struct pg_term *semantic = pg_reference(graph, &pg_return_operation);
	struct pg_binding_value irrelevant[64];
	const struct pg_term *closed_function = semantic;
	for (size_t i = 0; i < 64; ++i) {
		irrelevant[i] = (struct pg_binding_value){pg_binder(graph), vx};
		closed_function = pg_lambda(graph, irrelevant[i].binder, closed_function);
	}
	struct pg_substitution closed;
	assert(!pg_substitution_init(&closed, graph, semantic, 64, irrelevant));
	assert(pg_substitution_result(&closed) == semantic && pg_substitution_steps(&closed) == 0);
	pg_substitution_destroy(&closed);
	struct pg_binding_value invalid_binding = {&pg_return_operation, vx};
	assert(pg_substitution_init(&closed, graph, semantic, 1, &invalid_binding) == -1);
	for (size_t i = 0; i < 64; ++i) closed_function = pg_application(graph, closed_function, vx);
	struct pg_eval constant;
	pg_eval_init(&constant, closed_function);
	/* 64 APP steps, 64 beta steps, then the semantic head without 64 lookups. */
	assert(pg_eval_advance(&constant, 129) == PG_EVAL_WHNF);
	assert(pg_eval_readback(&constant, graph) == semantic);
	pg_eval_destroy(&constant);
	const struct pg_term *app = pg_application(graph, vx, vy);
	assert(pg_term_substitute(graph, app, 0, NULL) == app);
	assert(pg_term_substitute(graph, app, 2, bindings) == pg_application(graph, vy, vx));
	/* Substituted free y must not be captured by the lambda's binder. */
	const struct pg_term *lambda = pg_lambda(graph, y, vx);
	const struct pg_term *result = pg_term_substitute(graph, lambda, 1, bindings);
	assert(result && result->kind == PG_LAMBDA);
	assert(result->as.lambda.binder != y);
	assert(result->as.lambda.body == vy);
	const struct pg_term *identity = pg_lambda(graph, x, vx);
	struct pg_binding_value unchanged[] = {{x, vx}, {y, vy}};
	assert(!pg_substitution_init(&closed, graph, identity, 2, unchanged));
	assert(pg_substitution_status(&closed) == PG_SUBSTITUTION_DONE);
	assert(pg_substitution_result(&closed) == identity);
	assert(pg_substitution_steps(&closed) == 0);
	pg_substitution_destroy(&closed);
	/* Identity entries after a nonidentity image still have to shadow it. */
	struct pg_binding_value masked[] = {{x, vy}, {x, vx}};
	assert(pg_term_substitute(graph, vx, 2, masked) == vx);
	struct pg_binding_value identity_prefix[] = {{y, vy}, {x, vy}};
	result = pg_term_substitute(graph, lambda, 2, identity_prefix);
	assert(result && result->kind == PG_LAMBDA);
	assert(result->as.lambda.binder != y && result->as.lambda.body == vy);
	result = pg_term_substitute(graph, identity, 2, bindings);
	assert(result && pg_alpha_equal(result, identity) == 1);
	const struct pg_term *redex = pg_application(graph, identity, vx);
	result = pg_term_substitute(graph, redex, 1, bindings);
	assert(result && result->kind == PG_APPLICATION);
	assert(result != vy);
	assert(result->as.application.argument == vy);
	struct pg_eval machine;
	pg_eval_init(&machine, result);
	assert(pg_eval_advance(&machine, 100) == PG_EVAL_WHNF);
	assert(pg_eval_readback(&machine, graph) == vy);
	pg_eval_destroy(&machine);
	const struct pg_term *dag = vx;
	const struct pg_term *expected = vy;
	for (size_t i = 0; i < 40; ++i) {
		dag = pg_application(graph, dag, dag);
		expected = pg_application(graph, expected, expected);
	}
	assert(pg_term_substitute(graph, dag, 1, bindings) == expected);
	/* Deep shared structure must use heap work frames, not C recursion. */
	for (size_t i = 0; i < 50000; ++i) {
		dag = pg_application(graph, dag, dag);
		expected = pg_application(graph, expected, expected);
	}
	assert(pg_term_substitute(graph, dag, 1, bindings) == expected);
	struct pg_binding_value shadow[] = {{x, vy}, {x, vx}};
	struct pg_substitution split, whole;
	assert(pg_substitution_init(&split, graph, dag, 1, bindings) == 0);
	assert(pg_substitution_init(&whole, graph, dag, 1, bindings) == 0);
	assert(!pg_substitution_result(&split));
	assert(pg_substitution_advance(&split, 0) == PG_SUBSTITUTION_PENDING);
	assert(pg_substitution_steps(&split) == 0);
	while (pg_substitution_status(&split) == PG_SUBSTITUTION_PENDING) {
		assert(!pg_substitution_result(&split));
		uint64_t steps = pg_substitution_steps(&split);
		pg_substitution_advance(&split, 7);
		assert(pg_substitution_steps(&split) - steps <= 7);
	}
	assert(pg_substitution_advance(&whole, UINT64_MAX) == PG_SUBSTITUTION_DONE);
	assert(pg_substitution_result(&split) == expected);
	assert(pg_substitution_result(&whole) == expected);
	assert(pg_substitution_steps(&split) == pg_substitution_steps(&whole));
	uint64_t complete_steps = pg_substitution_steps(&split);
	assert(pg_substitution_advance(&split, 100) == PG_SUBSTITUTION_DONE);
	assert(pg_substitution_steps(&split) == complete_steps);
	pg_substitution_destroy(&split);
	pg_substitution_destroy(&whole);
	assert(pg_substitution_status(&split) == PG_SUBSTITUTION_ERROR);
	assert(!pg_substitution_result(&split));
	assert(pg_substitution_init(&split, graph, lambda, 1, bindings) == 0);
	assert(pg_substitution_advance(&split, 1) == PG_SUBSTITUTION_PENDING);
	pg_substitution_destroy(&split);
	assert(pg_substitution_init(&split, graph, lambda, 1, bindings) == 0);
	while (pg_substitution_advance(&split, 1) == PG_SUBSTITUTION_PENDING)
		assert(!pg_substitution_result(&split));
	result = pg_substitution_result(&split);
	assert(result && result->kind == PG_LAMBDA);
	assert(result->as.lambda.binder != y && result->as.lambda.body == vy);
	pg_substitution_destroy(&split);
	struct pg_binding_value lookup_bindings[32];
	lookup_bindings[0] = (struct pg_binding_value){x, vy};
	for (size_t i = 1; i < 32; ++i) lookup_bindings[i] = (struct pg_binding_value){y, vx};
	assert(pg_substitution_init(&split, graph, vx, 32, lookup_bindings) == 0);
	lookup_bindings[0].value = vx; /* Initialization owns its binding snapshot. */
	for (size_t i = 0; i < 31; ++i) {
		assert(pg_substitution_advance(&split, 1) == PG_SUBSTITUTION_PENDING);
		assert(pg_substitution_steps(&split) == i + 1);
	}
	assert(pg_substitution_advance(&split, 1) == PG_SUBSTITUTION_DONE);
	assert(pg_substitution_steps(&split) == 32);
	assert(pg_substitution_result(&split) == vy);
	pg_substitution_destroy(&split);
	assert(pg_substitution_init(&split, graph, vx, 1, NULL) != 0);
	pg_substitution_destroy(&split);
	assert(pg_term_substitute(graph, vx, 2, shadow) == vx);
	assert(!pg_term_substitute(graph, NULL, 0, NULL));
	assert(!pg_term_substitute(graph, vx, 1, NULL));
	assert(!pg_term_substitute(graph, vx, SIZE_MAX, bindings));
	puts("substitution: simultaneous images, capture avoidance, sharing and no reduction passed");
}

struct binding_reader_fixture {
	const struct pg_binding_value *bindings;
	size_t count, visits;
};

static struct pg_binding_value borrowed_binding(const void *owner, size_t i)
{
	struct binding_reader_fixture *fixture = (void *)owner;
	++fixture->visits;
	return i < fixture->count ? fixture->bindings[i] : (struct pg_binding_value){0};
}

static void shared_substitution_test(struct pg_graph *graph)
{
	struct pg_substitution_work work, independent;
	assert(!pg_substitution_work_init(&work, graph));
	assert(!pg_substitution_work_init(&independent, graph));
	const struct pg_object *x = pg_binder(graph), *y = pg_binder(graph), *z = pg_binder(graph);
	const struct pg_term *vx = pg_reference(graph, x), *vy = pg_reference(graph, y), *vz = pg_reference(graph, z);
	const struct pg_term *body = pg_application(graph, vx, vx);
	const struct pg_term *term = pg_lambda(graph, y, body);
	struct pg_binding_value image = {x, vy}, copy = image;
	struct pg_substitution *first = pg_substitution_request(&work, term, 1, (struct pg_binding_inputs){.owner = &image});
	assert(first && pg_substitution_steps(first) == 0 && !pg_substitution_result(first));
	assert(pg_substitution_advance(first, 1) == PG_SUBSTITUTION_PENDING);
	size_t terms = graph->terms.count;
	struct pg_substitution *second = pg_substitution_request(&work, term, 1, (struct pg_binding_inputs){.owner = &copy});
	assert(second == first && pg_substitution_steps(second) == 1 && graph->terms.count == terms);
	struct binding_reader_fixture reader = {&copy, 1, 0};
	struct pg_binding_inputs borrowed = {.owner = &reader, .at = borrowed_binding};
	size_t requests_before = work.jobs.count, environments_before = work.environments.count;
	assert(pg_substitution_request(&work, term, 1, borrowed) == first && reader.visits);
	assert(work.jobs.count == requests_before && work.environments.count == environments_before);
	assert(pg_substitution_advance(first, 0) == PG_SUBSTITUTION_PENDING && pg_substitution_steps(first) == 1);
	copy.value = vz;
	struct pg_substitution *different = pg_substitution_request(&work, term, 1, (struct pg_binding_inputs){.owner = &copy});
	struct pg_substitution *other_store = pg_substitution_request(&independent, term, 1, (struct pg_binding_inputs){.owner = &image});
	assert(different && different != first && !pg_substitution_steps(different));
	assert(other_store && other_store != first && !pg_substitution_steps(other_store));
	const struct pg_term *answer = pg_substitution_compute(&work, term, 1, (struct pg_binding_inputs){.owner = &image});
	assert(answer && answer == pg_substitution_result(first));
	assert(answer->as.lambda.binder != y);
	assert(answer->as.lambda.body == pg_application(graph, vy, vy));
	assert(!first->state->context.temporary.blocks && !first->state->context.results.capacity);
	uint64_t steps = pg_substitution_steps(first);
	assert(pg_substitution_compute(&work, term, 1, (struct pg_binding_inputs){.owner = &image}) == answer);
	assert(pg_substitution_steps(first) == steps);
	assert(pg_substitution_status(different) == PG_SUBSTITUTION_PENDING);
	assert(pg_substitution_status(other_store) == PG_SUBSTITUTION_PENDING);
	const struct pg_term *alpha = pg_lambda(graph, z, body);
	assert(pg_alpha_equal(term, alpha) == 1);
	assert(pg_substitution_request(&work, alpha, 1, (struct pg_binding_inputs){.owner = &image}) != first);
	/* Different term requests share the same immutable input environment,
	 * without sharing traversal progress or identifying their output terms. */
	struct pg_substitution *body_work = pg_substitution_request(&work, body, 1, (struct pg_binding_inputs){.owner = &image});
	const struct pg_environment *prefix = pg_substitution_input(first)->environment;
	assert(body_work != first && pg_substitution_input(body_work)->environment == prefix);
	assert(pg_substitution_input(different)->environment != prefix);
	assert(pg_substitution_input(other_store)->environment != prefix);
	assert(pg_substitution_steps(body_work) == 0);
	struct pg_binding_value shadow[] = {{x, vy}, {x, vx}};
	struct pg_substitution *shadow_work = pg_substitution_request(&work, vx, 2, (struct pg_binding_inputs){.owner = shadow});
	reader = (struct binding_reader_fixture){shadow, 2, 0};
	assert(pg_substitution_request(&work, vx, 2, borrowed) == shadow_work);
	const struct pg_environment *extended = pg_substitution_input(shadow_work)->environment;
	assert(extended != prefix && extended->parent == prefix);
	assert(pg_substitution_compute(&work, vx, 2, (struct pg_binding_inputs){.owner = shadow}) == vx);
	shadow[1].value = vz;
	assert(extended->value.term == vx);
	assert(pg_substitution_compute(&work, body, 1, (struct pg_binding_inputs){.owner = &image}) == pg_application(graph, vy, vy));
	assert(pg_substitution_input(body_work)->environment == prefix);
	struct pg_binding_value ordered[] = {{x, vy}, {y, vx}}, reversed[] = {{y, vx}, {x, vy}};
	assert(pg_substitution_request(&work, body, 2, (struct pg_binding_inputs){.owner = ordered}) != pg_substitution_request(&work, body, 2, (struct pg_binding_inputs){.owner = reversed}));
	struct pg_binding_value identity[] = {{x, vx}, {y, vy}};
	assert(pg_substitution_request(&work, term, 2, (struct pg_binding_inputs){.owner = identity}) == pg_substitution_request(&work, term, 0, (struct pg_binding_inputs){0}));
	reader = (struct binding_reader_fixture){identity, 2, 0};
	assert(pg_substitution_request(&work, term, 2, borrowed) == pg_substitution_request(&work, term, 0, (struct pg_binding_inputs){0}));
	/* The reader and its array can disappear while the canonical work remains
	 * pending. Images are simultaneous, not recursively substituted. */
	struct pg_binding_value selected[] = {{y, vy}, {x, vz}, {z, vy}};
	reader = (struct binding_reader_fixture){selected, 3, 0};
	const struct pg_term *pair = pg_application(graph, vx, vz);
	struct pg_substitution *snapshot = pg_substitution_request(&work, pair, 3, borrowed);
	assert(snapshot && !pg_substitution_steps(snapshot));
	borrowed.first = 1;
	assert(pg_substitution_request(&work, pair, 2, borrowed) == snapshot);
	memset(selected, 0, sizeof(selected)); reader = (struct binding_reader_fixture){0};
	assert(pg_substitution_advance(snapshot, 0) == PG_SUBSTITUTION_PENDING && !reader.visits);
	while (pg_substitution_advance(snapshot, 1) == PG_SUBSTITUTION_PENDING) {}
	assert(pg_substitution_result(snapshot) == pg_application(graph, vz, vy) && !reader.visits);
	borrowed.first = 0;
	const struct pg_term *semantic = pg_reference(graph, &pg_return_operation);
	assert(pg_substitution_request(&work, semantic, 1, (struct pg_binding_inputs){.owner = &image}) == pg_substitution_request(&work, semantic, 0, (struct pg_binding_inputs){0}));
	size_t requests = work.jobs.count;
	struct pg_binding_value invalid = {&pg_return_operation, vx};
	assert(!pg_substitution_request(&work, semantic, 1, (struct pg_binding_inputs){.owner = &invalid}));
	assert(!pg_substitution_request(&work, term, 1, (struct pg_binding_inputs){0}));
	assert(!pg_substitution_request(&work, term, SIZE_MAX, (struct pg_binding_inputs){.owner = &image}));
	assert(!pg_substitution_request(&work, NULL, 0, (struct pg_binding_inputs){0}));
	reader = (struct binding_reader_fixture){&invalid, 1, 0};
	assert(!pg_substitution_request(&work, semantic, 1, borrowed));
	reader = (struct binding_reader_fixture){&image, 1, 0};
	assert(!pg_substitution_request(&work, term, 2, borrowed));
	assert(!pg_substitution_request(&work, term, SIZE_MAX, borrowed));
	size_t visits = reader.visits;
	assert(!pg_binding_input((struct pg_binding_inputs){.owner = &reader, .at = borrowed_binding, .first = 1}, SIZE_MAX).binder);
	assert(reader.visits == visits);
	assert(work.jobs.count == requests);
	/* A growing input DAG retains one node per new binding, not one copied
	 * telescope per term request. These requests stay pending until teardown. */
	struct pg_binding_value chain[64];
	const struct pg_object *chain_binder = pg_binder(graph);
	const struct pg_environment *tail = NULL;
	size_t environments = work.environments.count;
	for (size_t i = 0; i < 64; ++i) {
		chain[i] = (struct pg_binding_value){chain_binder, vx};
		struct pg_substitution *left = pg_substitution_request(&work, term, i + 1, (struct pg_binding_inputs){.owner = chain});
		struct pg_substitution *right = pg_substitution_request(&work, body, i + 1, (struct pg_binding_inputs){.owner = chain});
		const struct pg_environment *current = pg_substitution_input(left)->environment;
		assert(current->parent == tail && pg_substitution_input(right)->environment == current);
		assert(work.environments.count == environments + i + 1);
		assert(!pg_substitution_steps(left) && !pg_substitution_steps(right));
		tail = current;
	}
	/* Cancellation releases pending traversals without invalidating outputs. */
	pg_substitution_work_destroy(&independent);
	pg_substitution_work_destroy(&work);
	assert(!pg_substitution_request(&work, term, 1, (struct pg_binding_inputs){.owner = &image}));
	assert(answer->as.lambda.body == pg_application(graph, vy, vy));
	puts("shared substitution: exact inputs, capture, pending reuse, compact results and independent owners passed");
}

static void evaluation_test(struct pg_graph *graph)
{
	const struct pg_object *x = pg_binder(graph);
	const struct pg_object *y = pg_binder(graph);
	const struct pg_object *a = pg_binder(graph);
	const struct pg_object *b = pg_binder(graph);
	const struct pg_term *vx = pg_reference(graph, x);
	const struct pg_term *vy = pg_reference(graph, y);
	const struct pg_term *va = pg_reference(graph, a);
	const struct pg_term *vb = pg_reference(graph, b);
	const struct pg_term *constant = pg_lambda(graph, x, pg_lambda(graph, y, vx));
	const struct pg_term *input = pg_application(graph, pg_application(graph, constant, va), vb);
	const struct pg_term *identity = pg_lambda(graph, x, vx);
	const struct pg_term *redex = pg_application(graph, identity, va);
	assert(redex != va);
	struct pg_eval whole, split;
	pg_eval_init(&whole, input);
	pg_eval_init(&split, input);
	assert(pg_eval_advance(&whole, 100) == PG_EVAL_WHNF);
	assert(pg_eval_advance(&split, 0) == PG_EVAL_PENDING);
	assert(pg_eval_advance(&split, 2) == PG_EVAL_PENDING);
	const struct pg_term *residual = pg_eval_readback(&split, graph);
	assert(residual);
	while (pg_eval_advance(&split, 1) == PG_EVAL_PENDING) assert(split.steps < 100);
	assert(split.steps == whole.steps);
	assert(pg_eval_readback(&whole, graph) == va);
	assert(pg_eval_readback(&split, graph) == va);
	pg_eval_destroy(&whole);
	pg_eval_destroy(&split);
	pg_eval_init(&whole, redex);
	assert(pg_eval_advance(&whole, 100) == PG_EVAL_WHNF);
	assert(pg_eval_readback(&whole, graph) == va);
	assert(pg_application(graph, identity, va) == redex);
	assert(redex != va);
	pg_eval_destroy(&whole);
	pg_eval_init(&whole, residual);
	assert(pg_eval_advance(&whole, 100) == PG_EVAL_WHNF);
	assert(pg_eval_readback(&whole, graph) == va);
	pg_eval_destroy(&whole);
	/* The free y in the argument must not become bound during readback. */
	pg_eval_init(&whole, pg_application(graph, constant, vy));
	assert(pg_eval_advance(&whole, 100) == PG_EVAL_WHNF);
	const struct pg_term *captured = pg_eval_readback(&whole, graph);
	assert(pg_alpha_equal(captured, pg_lambda(graph, a, vy)) == 1);
	assert(pg_alpha_equal(captured, pg_lambda(graph, y, vy)) == 0);
	pg_eval_destroy(&whole);
	/* One shared lambda is used under two distinct environments. */
	const struct pg_term *inner = pg_lambda(graph, y, vx);
	for (size_t i = 0; i < 2; ++i) {
		const struct pg_term *argument = i ? vb : va;
		pg_eval_init(&whole, pg_application(graph, pg_lambda(graph, x, inner), argument));
		assert(pg_eval_advance(&whole, 100) == PG_EVAL_WHNF);
		assert(pg_alpha_equal(pg_eval_readback(&whole, graph), pg_lambda(graph, y, argument)) == 1);
		pg_eval_destroy(&whole);
	}
	const struct pg_term *self = pg_lambda(graph, x, pg_application(graph, vx, vx));
	pg_eval_init(&whole, pg_application(graph, self, self));
	assert(pg_eval_advance(&whole, 100) == PG_EVAL_PENDING);
	assert(pg_eval_advance(&whole, 100) == PG_EVAL_PENDING);
	assert(whole.steps == 200);
	pg_eval_destroy(&whole);
	const struct pg_term *shared = vx;
	const struct pg_term *expected = va;
	for (size_t i = 0; i < 40; ++i) {
		shared = pg_application(graph, shared, shared);
		expected = pg_application(graph, expected, expected);
	}
	const struct pg_term *suspended = pg_lambda(graph, x, pg_lambda(graph, y, shared));
	pg_eval_init(&whole, pg_application(graph, suspended, va));
	assert(pg_eval_advance(&whole, 100) == PG_EVAL_WHNF);
	assert(pg_alpha_equal(pg_eval_readback(&whole, graph), pg_lambda(graph, y, expected)) == 1);
	pg_eval_destroy(&whole);
	const struct pg_term *lookup_body = vx;
	for (size_t i = 0; i < 64; ++i) lookup_body = pg_lambda(graph, pg_binder(graph), lookup_body);
	const struct pg_term *lookup_input = pg_application(graph, pg_lambda(graph, x, lookup_body), va);
	for (size_t i = 0; i < 64; ++i) lookup_input = pg_application(graph, lookup_input, vb);
	pg_eval_init(&whole, lookup_input);
	pg_eval_init(&split, lookup_input);
	assert(pg_eval_advance(&split, 130) == PG_EVAL_PENDING);
	assert(split.current.term == vx);
	for (size_t i = 0; i < 64; ++i) {
		assert(pg_eval_advance(&split, 1) == PG_EVAL_PENDING);
		assert(split.current.term == vx);
		assert(pg_eval_readback(&split, graph) == va);
	}
	assert(pg_eval_advance(&split, 2) == PG_EVAL_WHNF);
	assert(pg_eval_advance(&whole, 1000) == PG_EVAL_WHNF);
	assert(split.steps == whole.steps);
	assert(pg_eval_readback(&whole, graph) == va);
	pg_eval_destroy(&whole);
	pg_eval_destroy(&split);
	puts("evaluation: lexical capture, shared closures, split budgets and divergence passed");
}

static void enumerate(struct pg_dimensions *dimensions, size_t source,
	size_t target, struct pg_coordinate *coordinates, size_t position)
{
	if (position == target) {
		const struct pg_dimension_map *map = pg_dimension_map(dimensions, source, target, coordinates);
		if (map) {
			const struct pg_dimension_map *ordered = map, *intrinsic = map;
			int factored = pg_dimension_face_factor(dimensions, map, &ordered, &intrinsic);
			if (pg_dimension_face(dimensions, map)) {
				assert(factored == 0);
				assert(pg_dimension_compose(dimensions, ordered, intrinsic) == map);
				assert(intrinsic->source == source && intrinsic->target == source);
				for (size_t i = 0, axis = 0; i < target; ++i) {
					if (ordered->coordinates[i].kind == PG_AXIS) assert(ordered->coordinates[i].axis == axis++);
				}
				const struct pg_dimension_map *again, *identity;
				assert(pg_dimension_face_factor(dimensions, ordered, &again, &identity) == 0);
				assert(again == ordered && identity == pg_dimension_identity(dimensions, source));
			} else {
				assert(factored == -1 && ordered == map && intrinsic == map);
			}
			assert(map_count < sizeof(maps) / sizeof(*maps));
			maps[map_count++] = map;
		}
		return;
	}
	coordinates[position] = (struct pg_coordinate){PG_ENDPOINT_ZERO, 0};
	enumerate(dimensions, source, target, coordinates, position + 1);
	coordinates[position] = (struct pg_coordinate){PG_ENDPOINT_ONE, 0};
	enumerate(dimensions, source, target, coordinates, position + 1);
	for (size_t i = 0; i < source; ++i) {
		coordinates[position] = (struct pg_coordinate){PG_AXIS, i};
		enumerate(dimensions, source, target, coordinates, position + 1);
	}
}

static const struct pg_term *symmetry_normalize(struct pg_graph *graph, const struct pg_term *term)
{
	struct pg_eval machine;
	pg_eval_init(&machine, term);
	machine.output = graph;
	machine.dispatch = pg_pure_policy.dispatch;
	assert(pg_eval_advance(&machine, 1000) == PG_EVAL_WHNF);
	const struct pg_term *result = pg_eval_readback(&machine, graph);
	pg_eval_destroy(&machine);
	return result;
}

static void induced_face_permutations(struct pg_dimensions *dimensions)
{
	for (size_t dimension = 0, slots = 1; dimension <= 5; ++dimension, slots *= 3) {
		struct pg_coordinate coordinates[5];
		for (size_t slot = 0; slot < slots; ++slot) {
			size_t source = SIZE_MAX;
			assert(pg_dimension_cube_coordinates(dimension, slot, coordinates, &source) == 0);
			size_t encoded = 0, axes = 0;
			for (size_t i = 0; i < dimension; ++i) {
				size_t digit = coordinates[i].kind;
				if (coordinates[i].kind == PG_AXIS) assert(coordinates[i].axis == axes++);
				encoded = 3 * encoded + digit;
			}
			assert(encoded == slot && source == axes);
			const struct pg_dimension_map *face = pg_dimension_map(dimensions, source, dimension, coordinates);
			assert(face && pg_dimension_face(dimensions, face) == face);
			if (slot + 1 == slots) assert(face == pg_dimension_identity(dimensions, dimension));
		}
		coordinates[0] = (struct pg_coordinate){PG_AXIS, 42};
		size_t source = 42;
		assert(pg_dimension_cube_coordinates(dimension, slots, coordinates, &source) == -1);
		assert(source == 42 && coordinates[0].axis == 42);
		assert(pg_dimension_cube_coordinates(SIZE_MAX, 0, coordinates, &source) == -1);
		assert(source == 42 && coordinates[0].axis == 42);
	}
	size_t empty_source = SIZE_MAX;
	assert(pg_dimension_cube_coordinates(0, 0, NULL, &empty_source) == 0 && !empty_source);
	assert(pg_dimension_cube_coordinates(1, 0, NULL, &empty_source) == -1);
	const size_t orders[6][3] = {{0,1,2}, {0,2,1}, {1,0,2}, {1,2,0}, {2,0,1}, {2,1,0}};
	const struct pg_dimension_map *permutations[6];
	struct pg_coordinate coordinates[3];
	for (size_t p = 0; p < 6; ++p) {
		for (size_t i = 0; i < 3; ++i) coordinates[i] = (struct pg_coordinate){PG_AXIS, orders[p][i]};
		permutations[p] = pg_dimension_map(dimensions, 3, 3, coordinates);
		assert(permutations[p]);
		const struct pg_dimension_map *inverse = pg_dimension_inverse(dimensions, permutations[p]);
		assert(inverse && pg_dimension_inverse(dimensions, inverse) == permutations[p]);
		assert(pg_dimension_compose(dimensions, inverse, permutations[p]) == pg_dimension_identity(dimensions, 3));
		assert(pg_dimension_compose(dimensions, permutations[p], inverse) == pg_dimension_identity(dimensions, 3));
		assert(pg_dimension_prefix(dimensions, 0, permutations[p]) == permutations[p]);
		const struct pg_dimension_map *extended = pg_dimension_prefix(dimensions, 1, permutations[p]);
		assert(extended && extended->coordinates[0].kind == PG_AXIS && extended->coordinates[0].axis == 0);
		for (size_t i = 0; i < 3; ++i) assert(extended->coordinates[i + 1].axis == orders[p][i] + 1);
		assert(pg_dimension_inverse(dimensions, extended) == pg_dimension_prefix(dimensions, 1, inverse));
		unsigned char visited[27] = {0};
		for (size_t slot = 0; slot < 27; ++slot) {
			size_t moved = SIZE_MAX, source;
			const struct pg_dimension_map *intrinsic = NULL;
			size_t maps_before = dimensions->maps.count;
			assert(pg_dimension_cube_permute_slot(dimensions, permutations[p], slot, &moved, &intrinsic) == 0);
			/* Only the resulting intrinsic map may be new, not temporary faces. */
			assert(dimensions->maps.count <= maps_before + 1);
			assert(moved < 27 && !visited[moved]++);
			size_t digits[] = {slot / 9, (slot / 3) % 3, slot % 3};
			assert(moved == 9 * digits[orders[p][0]] + 3 * digits[orders[p][1]] + digits[orders[p][2]]);
			assert(pg_dimension_cube_coordinates(3, slot, coordinates, &source) == 0);
			const struct pg_dimension_map *face = pg_dimension_map(dimensions, source, 3, coordinates);
			assert(pg_dimension_cube_coordinates(3, moved, coordinates, &source) == 0);
			const struct pg_dimension_map *ordered = pg_dimension_map(dimensions, source, 3, coordinates);
			assert(pg_dimension_compose(dimensions, ordered, intrinsic) ==
				pg_dimension_compose(dimensions, permutations[p], face));
			if (slot == 26) assert(intrinsic == permutations[p]);
			size_t restored;
			const struct pg_dimension_map *back;
			assert(pg_dimension_cube_permute_slot(dimensions, inverse, moved, &restored, &back) == 0);
			assert(restored == slot);
			assert(pg_dimension_compose(dimensions, back, intrinsic) == pg_dimension_identity(dimensions, source));
		}
		size_t unchanged = 42;
		const struct pg_dimension_map *orientation = inverse;
		assert(pg_dimension_cube_permute_slot(dimensions, permutations[p], 27, &unchanged, &orientation) == -1);
		assert(unchanged == 42 && orientation == inverse);
	}
	assert(pg_dimension_prefix(dimensions, 1, permutations[0]) == pg_dimension_identity(dimensions, 4));
	assert(!pg_dimension_prefix(dimensions, SIZE_MAX, permutations[0]));
	assert(!pg_dimension_prefix(dimensions, 1, NULL));
	for (size_t code = 0; code < 27; ++code) {
		size_t rest = code, axes = 0;
		for (size_t i = 0; i < 3; ++i, rest /= 3) {
			size_t digit = rest % 3;
			coordinates[i] = (struct pg_coordinate){(enum pg_coordinate_kind)digit, digit == 2 ? axes++ : 0};
		}
		const struct pg_dimension_map *face = pg_dimension_map(dimensions, axes, 3, coordinates);
		assert(face);
		for (size_t p = 0; p < 6; ++p) {
			const struct pg_dimension_map *moved, *local;
			assert(pg_dimension_prefix(dimensions, 1, pg_dimension_compose(dimensions, permutations[p], face)) ==
				pg_dimension_compose(dimensions, pg_dimension_prefix(dimensions, 1, permutations[p]),
					pg_dimension_prefix(dimensions, 1, face)));
			assert(pg_dimension_face_factor(dimensions, pg_dimension_compose(dimensions, permutations[p], face), &moved, &local) == 0);
			for (size_t q = 0; q < 6; ++q) {
				const struct pg_dimension_map *twice, *second, *direct, *combined;
				assert(pg_dimension_face_factor(dimensions, pg_dimension_compose(dimensions, permutations[q], moved), &twice, &second) == 0);
				const struct pg_dimension_map *composition = pg_dimension_compose(dimensions, permutations[q], permutations[p]);
				assert(pg_dimension_face_factor(dimensions, pg_dimension_compose(dimensions, composition, face), &direct, &combined) == 0);
				assert(twice == direct);
				assert(pg_dimension_compose(dimensions, second, local) == combined);
			}
		}
	}
	struct pg_graph *graph = dimensions->graph;
	const struct pg_object *x = pg_binder(graph);
	const struct pg_term *value = pg_reference(graph, x);
	for (size_t p = 0; p < 6; ++p) {
		const struct pg_term *once = pg_symmetry(graph, permutations[p], value);
		assert(once && once != value);
		assert(pg_symmetry(graph, permutations[p], value) == once);
		size_t dimension = 0;
		const size_t *axes = NULL;
		const struct pg_term *argument = NULL;
		size_t terms = graph->terms.count, objects = graph->objects.count;
		assert(pg_symmetry_view(once, &dimension, &axes, &argument));
		assert(dimension == 3 && argument == value);
		for (size_t i = 0; i < dimension; ++i) assert(axes[i] == permutations[p]->coordinates[i].axis);
		assert(graph->terms.count == terms && graph->objects.count == objects);
		const size_t *saved_axes = axes;
		assert(!pg_symmetry_view(NULL, &dimension, &axes, &argument));
		assert(!pg_symmetry_view(value, &dimension, &axes, &argument));
		assert(!pg_symmetry_view(once->as.application.function, &dimension, &axes, &argument));
		assert(!pg_symmetry_view(pg_application(graph, once, value), &dimension, &axes, &argument));
		assert(dimension == 3 && axes == saved_axes && argument == value);
		for (size_t q = 0; q < 6; ++q) {
			const struct pg_term *input = pg_symmetry(graph, permutations[q], once);
			const struct pg_dimension_map *map = pg_dimension_compose(dimensions, permutations[q], permutations[p]);
			const struct pg_term *expected = pg_symmetry(graph, map, value);
			assert(symmetry_normalize(graph, input) == symmetry_normalize(graph, expected));
		}
	}
	/* Prefix extension must respect composition, including noncommuting cycles. */
	for (size_t p = 0; p < 6; ++p) for (size_t q = 0; q < 6; ++q) {
		const struct pg_dimension_map *combined = pg_dimension_compose(dimensions,
			permutations[q], permutations[p]);
		const struct pg_term *expected = symmetry_normalize(graph, pg_symmetry(graph, combined, value));
		for (size_t left = 0; left < 3; ++left) for (size_t right = 0; right < 3; ++right) {
			const struct pg_dimension_map *inner = pg_dimension_prefix(dimensions, left, permutations[p]);
			const struct pg_dimension_map *outer = pg_dimension_prefix(dimensions, right, permutations[q]);
			const struct pg_term *input = pg_symmetry(graph, outer, pg_symmetry(graph, inner, value));
			assert(symmetry_normalize(graph, input) == expected);
			/* Normalization never changes the exact interner's answer. */
			assert(input == pg_symmetry(graph, outer, pg_symmetry(graph, inner, value)));
		}
	}
}

static void dimension_test(struct pg_graph *graph)
{
	struct pg_dimensions dimensions;
	assert(pg_dimensions_init(&dimensions, graph) == 0);
	induced_face_permutations(&dimensions);
	struct pg_coordinate coordinates[3];
	for (size_t source = 0; source <= 2; ++source) {
		for (size_t target = 0; target <= 2; ++target) {
			enumerate(&dimensions, source, target, coordinates, 0);
		}
	}
	size_t triples = 0;
	for (size_t i = 0; i < map_count; ++i) {
		const struct pg_dimension_map *a = maps[i];
		assert(pg_dimension_compose(&dimensions, pg_dimension_identity(&dimensions, a->target), a) == a);
		assert(pg_dimension_compose(&dimensions, a, pg_dimension_identity(&dimensions, a->source)) == a);
		for (size_t j = 0; j < map_count; ++j) {
			const struct pg_dimension_map *b = maps[j];
			if (a->source != b->target) continue;
			const struct pg_dimension_map *ab = pg_dimension_compose(&dimensions, a, b);
			assert(ab);
			for (size_t k = 0; k < map_count; ++k) {
				const struct pg_dimension_map *c = maps[k];
				if (b->source != c->target) continue;
				const struct pg_dimension_map *bc = pg_dimension_compose(&dimensions, b, c);
				assert(bc);
				assert(pg_dimension_compose(&dimensions, ab, c) == pg_dimension_compose(&dimensions, a, bc));
				triples++;
			}
		}
	}
	struct pg_coordinate duplicate[] = {{PG_AXIS, 0}, {PG_AXIS, 0}};
	assert(!pg_dimension_map(&dimensions, 1, 2, duplicate));
	struct pg_coordinate invalid = {PG_AXIS, 1};
	assert(!pg_dimension_map(&dimensions, 1, 1, &invalid));
	invalid = (struct pg_coordinate){PG_ENDPOINT_ZERO, 1};
	assert(!pg_dimension_map(&dimensions, 0, 1, &invalid));
	struct pg_coordinate permutation[] = {{PG_AXIS, 2}, {PG_AXIS, 0}, {PG_AXIS, 1}};
	const struct pg_dimension_map *cycle = pg_dimension_map(&dimensions, 3, 3, permutation);
	const struct pg_dimension_map *ordered, *intrinsic;
	assert(pg_dimension_face_factor(&dimensions, cycle, &ordered, &intrinsic) == 0);
	assert(ordered == pg_dimension_identity(&dimensions, 3) && intrinsic == cycle);
	assert(pg_dimension_face_factor(&dimensions, NULL, &ordered, &intrinsic) == -1);
	assert(pg_dimension_face_factor(&dimensions, cycle, NULL, &intrinsic) == -1);
	const struct pg_dimension_map *twice = pg_dimension_compose(&dimensions, cycle, cycle);
	assert(pg_dimension_compose(&dimensions, cycle, twice) == pg_dimension_identity(&dimensions, 3));
	struct pg_coordinate face_coordinates[] = {{PG_AXIS, 0}, {PG_ENDPOINT_ONE, 0}, {PG_AXIS, 1}};
	struct pg_coordinate projection_coordinates[] = {{PG_AXIS, 0}, {PG_AXIS, 2}};
	const struct pg_dimension_map *face = pg_dimension_map(&dimensions, 2, 3, face_coordinates);
	const struct pg_dimension_map *moved = pg_dimension_compose(&dimensions, cycle, face);
	assert(pg_dimension_face_factor(&dimensions, moved, &ordered, &intrinsic) == 0);
	assert(pg_dimension_compose(&dimensions, ordered, intrinsic) == moved);
	assert(intrinsic->coordinates[0].axis == 1 && intrinsic->coordinates[1].axis == 0);
	assert(ordered->coordinates[2].kind == PG_ENDPOINT_ONE);
	const struct pg_dimension_map *projection = pg_dimension_map(&dimensions, 3, 2, projection_coordinates);
	assert(pg_dimension_compose(&dimensions, projection, face) == pg_dimension_identity(&dimensions, 2));
	assert(!pg_dimension_compose(&dimensions, face, face));
	/* Restricting a cube along equal composites names the same variable. */
	const struct pg_binding_cube *cube = pg_binding_cube(&dimensions, 3);
	const struct pg_binding_face *top = pg_binding_face(&dimensions, cube,
		pg_dimension_identity(&dimensions, 3));
	assert(top);
	const struct pg_binding_face *surface = pg_binding_restrict(&dimensions, top, face);
	assert(surface);
	struct pg_coordinate edge_coordinates[] = {{PG_ENDPOINT_ZERO, 0}, {PG_AXIS, 0}};
	const struct pg_dimension_map *edge = pg_dimension_map(&dimensions, 1, 2, edge_coordinates);
	const struct pg_binding_face *line = pg_binding_restrict(&dimensions, surface, edge);
	assert(line == pg_binding_restrict(&dimensions, top, pg_dimension_compose(&dimensions, face, edge)));
	const struct pg_term *line_term = pg_reference(graph, &line->variable);
	assert(line_term == pg_reference(graph, &pg_binding_face(&dimensions, cube, line->face)->variable));
	const struct pg_binding_cube *other_cube = pg_binding_cube(&dimensions, 3);
	assert(pg_binding_face(&dimensions, other_cube, line->face) != line);
	const struct pg_binding_cube *square = pg_binding_cube(&dimensions, 2);
	struct pg_coordinate down[] = {{PG_ENDPOINT_ZERO, 0}, {PG_AXIS, 0}};
	struct pg_coordinate left[] = {{PG_AXIS, 0}, {PG_ENDPOINT_ZERO, 0}};
	struct pg_coordinate endpoint = {PG_ENDPOINT_ZERO, 0};
	const struct pg_dimension_map *zero = pg_dimension_map(&dimensions, 0, 1, &endpoint);
	const struct pg_binding_face *bottom = pg_binding_face(&dimensions, square,
		pg_dimension_map(&dimensions, 1, 2, down));
	const struct pg_binding_face *side = pg_binding_face(&dimensions, square,
		pg_dimension_map(&dimensions, 1, 2, left));
	assert(pg_binding_restrict(&dimensions, bottom, zero) == pg_binding_restrict(&dimensions, side, zero));
	/* Cube permutations postcompose every face; restrictions precompose it. */
	struct pg_coordinate swap_axes[] = {{PG_AXIS, 1}, {PG_AXIS, 0}};
	const struct pg_dimension_map *swap = pg_dimension_map(&dimensions, 2, 2, swap_axes);
	assert(pg_binding_permute(&dimensions, bottom, swap) == side);
	assert(pg_binding_permute(&dimensions, side, swap) == bottom);
	assert(pg_binding_permute(&dimensions, pg_binding_restrict(&dimensions, bottom, zero), swap)
		== pg_binding_restrict(&dimensions, pg_binding_permute(&dimensions, bottom, swap), zero));
	const struct pg_binding_face *rotated = pg_binding_permute(&dimensions, line, cycle);
	assert(rotated && rotated != line && rotated->cube == cube);
	assert(pg_binding_permute(&dimensions, rotated, twice) == line);
	assert(pg_binding_permute(&dimensions, rotated, cycle) == pg_binding_permute(&dimensions, line, twice));
	assert(pg_binding_permute(&dimensions, surface, pg_dimension_identity(&dimensions, 3)) == surface);
	assert(pg_binding_restrict(&dimensions, pg_binding_permute(&dimensions, surface, cycle), edge) == rotated);
	assert(!pg_binding_permute(&dimensions, NULL, cycle));
	assert(!pg_binding_permute(&dimensions, surface, NULL));
	assert(!pg_binding_permute(&dimensions, bottom, cycle));
	assert(!pg_binding_permute(&dimensions, surface, projection));
	struct pg_coordinate constant_axes[] = {{PG_ENDPOINT_ZERO, 0}, {PG_AXIS, 0}};
	assert(!pg_binding_permute(&dimensions, bottom, pg_dimension_map(&dimensions, 2, 2, constant_axes)));
	/* Dropping a source dimension cannot introduce an independent binder. */
	assert(!pg_binding_face(&dimensions, square, projection));
	assert(!pg_binding_restrict(&dimensions, top, edge));
	assert(pg_binding_restrict(&dimensions, top, pg_dimension_identity(&dimensions, 3)) == top);
	for (size_t n = 4; n < 150; ++n) assert(pg_dimension_identity(&dimensions, n));
	assert(dimensions.maps.capacity > 64);
	assert(cycle == pg_dimension_map(&dimensions, 3, 3, permutation));
	const struct pg_object *captured = pg_binder(graph);
	const struct pg_term *captured_value = pg_reference(graph, captured);
	const struct pg_term *twice_swapped = pg_symmetry(graph, swap, pg_symmetry(graph, swap, captured_value));
	const struct pg_term *closed_symmetry = pg_application(graph, pg_lambda(graph, captured, twice_swapped), line_term);
	const struct pg_term *hidden_symmetry = pg_symmetry(graph, swap,
		pg_application(graph, pg_lambda(graph, captured, pg_symmetry(graph, swap, captured_value)), line_term));
	struct pg_coordinate reverse_axes[128];
	for (size_t i = 0; i < 128; ++i) reverse_axes[i] = (struct pg_coordinate){PG_AXIS, 127 - i};
	const struct pg_dimension_map *reverse = pg_dimension_map(&dimensions, 128, 128, reverse_axes);
	const struct pg_term *wide_symmetry = pg_symmetry(graph, reverse, pg_symmetry(graph, reverse, line_term));
	const struct pg_dimension_map *prefixed_swap = pg_dimension_prefix(&dimensions, 126, swap);
	const struct pg_term *prefixed = pg_symmetry(graph, prefixed_swap, captured_value);
	assert(prefixed && prefixed != pg_symmetry(graph, swap, captured_value));
	assert(prefixed == pg_symmetry(graph, prefixed_swap, captured_value));
	const struct pg_term *prefix_capture = pg_application(graph,
		pg_lambda(graph, captured, pg_symmetry(graph, swap, prefixed)), line_term);
	const struct pg_term *prefix_outer = pg_application(graph,
		pg_lambda(graph, captured, pg_symmetry(graph, prefixed_swap,
			pg_symmetry(graph, swap, captured_value))), line_term);
	const struct pg_term *prefix_applied = pg_application(graph,
		pg_symmetry(graph, prefixed_swap, pg_symmetry(graph, swap,
			pg_lambda(graph, captured, captured_value))), line_term);
	assert(!pg_symmetry(graph, projection, line_term));
	assert(!pg_dimension_inverse(&dimensions, projection));
	assert(!pg_dimension_inverse(&dimensions, NULL));
	assert(pg_dimension_inverse(&dimensions, pg_dimension_identity(&dimensions, 0)) == pg_dimension_identity(&dimensions, 0));
	struct pg_coordinate repeated_axes[] = {{PG_AXIS, 0}, {PG_AXIS, 0}};
	struct pg_dimension_map invalid_permutation = {2, 2, repeated_axes};
	assert(!pg_symmetry(graph, &invalid_permutation, line_term));
	assert(!pg_dimension_inverse(&dimensions, &invalid_permutation));
	printf("dimension: %zu maps, %zu composable triples; 3D faces/permutations passed\n", map_count, triples);
	pg_dimensions_destroy(&dimensions);
	/* Operator lifetime follows the graph, and composition retains capture. */
	assert(pg_binding_face_view(&top->variable) == top);
	assert(pg_binding_face_view(&bottom->variable) == bottom);
	assert(!pg_binding_face_view(captured));
	assert(!pg_binding_face_view(NULL));
	struct pg_object semantic = {PG_SEMANTIC_OBJECT, top->variable.owner};
	assert(!pg_binding_face_view(&semantic));
	const struct pg_term *face_identity = pg_lambda(graph, &top->variable, pg_reference(graph, &top->variable));
	const struct pg_term *ordinary_identity = pg_lambda(graph, captured, captured_value);
	assert(face_identity != ordinary_identity);
	assert(pg_alpha_equal(face_identity, ordinary_identity) == 1);
	const struct pg_term *symmetry_cases[] = {closed_symmetry, hidden_symmetry, wide_symmetry,
		prefix_capture, prefix_outer, prefix_applied};
	size_t case_count = sizeof(symmetry_cases) / sizeof(*symmetry_cases);
	size_t symmetry_demands = 0;
	const struct pg_eval_continuation *symmetry_continuation = pg_symmetry_continuation_resolve("symmetry/symmetry_answer/v1");
	for (size_t test = 0; test < case_count; ++test) {
		struct pg_eval whole;
		pg_eval_init(&whole, symmetry_cases[test]);
		whole.output = graph;
		whole.dispatch = pg_pure_policy.dispatch;
		assert(pg_eval_advance(&whole, 1000) == PG_EVAL_WHNF);
		uint64_t steps = whole.steps;
		if (test == 2) assert(steps >= 128);
		assert(pg_eval_readback(&whole, graph) == line_term);
		pg_eval_destroy(&whole);
		for (uint64_t cut = 0; cut <= steps; ++cut) {
			struct pg_eval split;
			pg_eval_init(&split, symmetry_cases[test]);
			split.output = graph;
			split.dispatch = pg_pure_policy.dispatch;
			pg_eval_advance(&split, cut);
			for (const struct pg_eval_frame *frame = split.frames; frame; frame = frame->parent) {
				if (frame->continuation != symmetry_continuation) continue;
				assert(!frame->state && frame->caller.term->kind == PG_REFERENCE);
				++symmetry_demands;
			}
			assert(pg_eval_advance(&split, steps - cut) == PG_EVAL_WHNF);
			assert(split.steps == steps);
			assert(pg_eval_readback(&split, graph) == line_term);
			pg_eval_destroy(&split);
		}
	}
	assert(symmetry_demands);
	for (size_t test = 0; test < case_count; ++test) for (uint64_t cut = 0; cut < 160; ++cut) {
		struct pg_eval machine;
		pg_eval_init(&machine, symmetry_cases[test]);
		machine.output = graph;
		machine.dispatch = pg_pure_policy.dispatch;
		pg_eval_advance(&machine, cut);
		const struct pg_term *snapshot = pg_eval_readback(&machine, graph);
		assert(snapshot);
		pg_eval_destroy(&machine);
		pg_eval_init(&machine, snapshot);
		machine.output = graph;
		machine.dispatch = pg_pure_policy.dispatch;
		assert(pg_eval_advance(&machine, 1000) == PG_EVAL_WHNF);
		assert(pg_eval_readback(&machine, graph) == line_term);
		pg_eval_destroy(&machine);
	}
	const struct pg_term *self = pg_lambda(graph, captured, pg_application(graph, captured_value, captured_value));
	const struct pg_term *divergent = pg_symmetry(graph, swap, pg_application(graph, self, self));
	struct pg_eval pending;
	pg_eval_init(&pending, divergent);
	pending.output = graph;
	pending.dispatch = pg_pure_policy.dispatch;
	assert(pg_eval_advance(&pending, 100) == PG_EVAL_PENDING);
	assert(pg_eval_readback(&pending, graph));
	pg_eval_destroy(&pending);
}

static void evidence_owner_test(struct pg_graph *graph)
{
	struct pg_typing first, second;
	assert(!pg_typing_init(&first, graph) && !pg_typing_init(&second, graph));
	const struct pg_evidence *contexts[] = {
		pg_prove_empty_context(&first), pg_prove_empty_context(&second)};
	const struct pg_evidence *types[] = {
		pg_prove_universe(&first, contexts[0], 0),
		pg_prove_universe(&second, contexts[1], 0)};
	assert(types[0] && types[1] && types[0] != types[1]);
	assert(pg_evidence_context(types[0]) == pg_evidence_context(types[1]));
	assert(pg_evidence_subject(types[0])->core == pg_evidence_subject(types[1])->core);
	struct pg_typing *stores[] = {&first, &second};
	for (size_t i = 0; i < 2; ++i) {
		struct pg_typing *store = stores[i];
		const struct pg_evidence *foreign = types[1 - i];
		size_t count = store->proofs.count;
		assert(pg_evidence_owned_by(types[i], store));
		assert(!pg_evidence_owned_by(foreign, store));
		assert(!pg_evidence_owned_by(NULL, store));
		assert(!pg_evidence_owned_by(types[i], NULL));
		assert(!pg_prove_value_type(store, foreign));
		assert(!pg_prove_type_value(store, foreign));
		assert(!pg_prove_return_type(store, foreign));
		assert(!pg_prove_universe(store, contexts[1 - i], 0));
		assert(!pg_prove_projection(store, contexts[i], foreign));
		assert(!pg_prove_substitution(store, contexts[i], contexts[1 - i], 0, NULL));
		assert(store->proofs.count == count);
		assert(pg_prove_universe(store, contexts[i], 0) == types[i]);
	}
	/* Arena-owned evidence survives index disposal, but not as accepted input
	 * to another initialization of the same C storage address. */
	const struct pg_evidence *scope = pg_prove_context_extension(&first,
		contexts[0], pg_binder(graph), types[0]);
	assert(scope && pg_evidence_context(scope)->receipts);
	struct pg_context header = *pg_evidence_context(scope);
	header.binder = pg_binder(graph);
	const struct pg_context *unaccepted = pg_context_intern(&first, &header);
	assert(unaccepted && !unaccepted->receipts);
	assert(!pg_evidence_for_context(&first, unaccepted));
	header = *pg_evidence_context(scope);
	header.receipts = (struct pg_evidence *)contexts[1];
	assert(pg_context_intern(&first, &header) == pg_evidence_context(scope));
	assert(pg_evidence_for_context(&first, pg_evidence_context(scope)) == scope);
	assert(!pg_evidence_for_context(&second, pg_evidence_context(scope)));
	pg_typing_destroy(&second);
	assert(!pg_evidence_owned_by(types[1], &second));
	assert(!pg_typing_init(&second, graph));
	assert(!pg_evidence_owned_by(types[1], &second));
	assert(!pg_prove_value_type(&second, types[1]));
	assert(!pg_prove_universe(&second, contexts[1], 0));
	assert(second.proofs.count == 0);
	const struct pg_evidence *fresh = pg_prove_empty_context(&second);
	assert(fresh && fresh != contexts[1] && pg_evidence_owned_by(fresh, &second));
	const struct pg_evidence *universe = pg_prove_universe(&second, fresh, 0);
	assert(universe && pg_evidence_subject(universe)->core == pg_evidence_subject(types[0])->core);
	const struct pg_evidence *value = pg_prove_type_value(&second, universe);
	const struct pg_evidence *successor = pg_prove_classifier(&second, fresh, value);
	assert(successor && pg_evidence_subject(successor)->core == pg_universe(graph, 1));
	size_t proofs = second.proofs.count, objects = graph->objects.count;
	assert(pg_prove_classifier(&second, fresh, value) == successor);
	assert(second.proofs.count == proofs && graph->objects.count == objects);
	assert(!pg_prove_classifier(&first, contexts[0], value));
	pg_typing_destroy(&second);
	pg_typing_destroy(&first);
	puts("evidence ownership: shared Core and reused storage do not transfer acceptance between stores");
}

static void effect_classifier_test(struct pg_graph *graph)
{
	static const struct pg_object_class label_class = {"test-effect-label"};
	static const struct pg_object a = {PG_SEMANTIC_OBJECT, &label_class};
	static const struct pg_object b = {PG_SEMANTIC_OBJECT, &label_class};
	static const struct pg_object c = {PG_SEMANTIC_OBJECT, &label_class};
	const struct pg_object *labels[] = {&b, &a, &b};
	const struct pg_effect_row *empty = pg_effect_row(graph, 0, NULL);
	const struct pg_effect_row *ab = pg_effect_row(graph, 3, labels);
	const struct pg_effect_row *only_b = pg_effect_row(graph, 1, labels);
	const struct pg_effect_row *only_a = pg_effect_row(graph, 1, labels + 1);
	const struct pg_object *third[] = {&c};
	const struct pg_effect_row *only_c = pg_effect_row(graph, 1, third);
	assert(empty && ab && only_a && only_b && only_c);
	assert(pg_effect_count(empty) == 0 && pg_effect_count(ab) == 2);
	assert(pg_effect_count(NULL) == SIZE_MAX && pg_effect_contains(NULL, &a) == -1);
	assert(pg_effect_contains(ab, &a) == 1 && pg_effect_contains(ab, &c) == 0);
	assert(pg_effect_union(graph, only_a, only_b) == ab);
	assert(pg_effect_union(graph, only_b, only_a) == ab);
	assert(pg_effect_union(graph, empty, ab) == ab && pg_effect_union(graph, ab, empty) == ab);
	assert(pg_effect_union(graph, ab, ab) == ab);
	assert(pg_effect_union(graph, ab, only_c) == pg_effect_union(graph, only_a, pg_effect_union(graph, only_b, only_c)));
	assert(!pg_effect_union(graph, NULL, empty));
	assert(pg_effect_subset(NULL, empty) == -1 && pg_effect_subset(empty, NULL) == -1);
	const struct pg_effect_row *sets[8];
	const struct pg_object *alphabet[] = {&a, &b, &c};
	for (unsigned mask = 0; mask < 8; ++mask) {
		const struct pg_object *selected[3];
		size_t count = 0;
		for (unsigned bit = 0; bit < 3; ++bit)
			if (mask & (1u << bit)) selected[count++] = alphabet[bit];
		sets[mask] = pg_effect_row(graph, count, selected);
		assert(sets[mask]);
	}
	for (unsigned i = 0; i < 8; ++i)
		for (unsigned j = 0; j < 8; ++j) {
			assert(pg_effect_subset(sets[i], sets[j]) == ((i & j) == i));
			assert(pg_effect_difference(graph, sets[i], sets[j]) == sets[i & ~j]);
		}
	assert(!pg_effect_difference(graph, empty, NULL));
	assert(!pg_effect_row(graph, 1, NULL));
	const struct pg_object *invalid[] = {pg_binder(graph)};
	assert(!pg_effect_row(graph, 1, invalid));
	const struct pg_term *u = pg_universe(graph, 0);
	const struct pg_term *pure = pg_return_type(graph, u);
	assert(pure == pg_effect_type(graph, empty, u));
	const struct pg_term *effectful = pg_effect_type(graph, ab, u);
	assert(effectful && pg_alpha_equal(pure, effectful) == 0);
	const struct pg_effect_row *row = NULL;
	const struct pg_term *value = NULL;
	assert(pg_effect_type_view(pure, &row, &value) && row == empty && value == u);
	assert(pg_effect_type_view(effectful, &row, &value) && row == ab && value == u);
	assert(!pg_return_type_view(effectful, &value) && value == u);
	assert(pg_return_type_view(pure, &value) && value == u);
	assert(!pg_effect_type(graph, NULL, u));
	/* A structural row parameter is not a nominal operation or a closed row.
	 * Its binder lives in the graph, not in a temporary effect worker. */
	const struct pg_object *rho = pg_binder(graph);
	const struct pg_term *row_parameter = pg_reference(graph, rho);
	const struct pg_term *pending = pg_effect_type_spine(graph, row_parameter, u);
	assert(pending == pg_effect_type_spine(graph, row_parameter, u));
	const struct pg_term *row_term;
	assert(pg_effect_type_spine_view(pending, &row_term, &value));
	assert(row_term == row_parameter && value == u);
	row = ab;
	assert(!pg_effect_type_view(pending, &row, &value) && row == ab);
	assert(!pg_return_type_view(pending, &value));
	assert(!pg_effect_row_view(row_parameter));
	const struct pg_object *parameter_label[] = {rho};
	assert(!pg_effect_row(graph, 1, parameter_label));
	assert(!pg_effect_type_spine(graph, NULL, u));
	assert(!pg_effect_type_spine_view(u, &row_term, &value));
	struct pg_binding_value row_binding = {rho, pg_effect_reference(graph, ab)};
	assert(pg_term_substitute(graph, pending, 1, &row_binding) == effectful);
	const struct pg_object *argument = pg_binder(graph);
	const struct pg_term *latent = pg_thunk_type(graph, pg_pi(graph, u, argument, pending));
	const struct pg_term *resolved = pg_term_substitute(graph, latent, 1, &row_binding);
	assert(pg_alpha_equal(resolved, pg_thunk_type(graph,
		pg_pi(graph, u, argument, effectful))) == 1);
	assert(!pg_effect_type_view(pending, &row, &value));
	assert(!pg_classifier_resolve(graph, "kernel/return-type/v1"));
	assert(!pg_classifier_resolve(graph, "kernel/return-type/v2"));
	assert(pg_classifier_resolve(graph, "kernel/return-type/v3"));
	assert(pg_classifier_resolve(graph, "kernel/effect-row/empty/v1"));
	struct pg_typing typing;
	assert(!pg_typing_init(&typing, graph));
	const struct pg_evidence *context = pg_prove_empty_context(&typing);
	const struct pg_evidence *universe = pg_prove_universe(&typing, context, 0);
	size_t accepted_before = typing.proofs.count;
	const struct pg_context *pending_scope = pg_context_bind(&typing, NULL, argument, latent, PG_JUDGEMENT_VALUE);
	assert(pending_scope && pending_scope->declared_type == latent);
	assert(pg_occurrence(&typing, PG_JUDGEMENT_INPUT, pending_scope, pg_reference(graph, argument), NULL, latent, 0, NULL));
	assert(typing.proofs.count == accepted_before);
	const struct pg_evidence *formation = pg_prove_effect_type(&typing, ab, universe);
	assert(formation && pg_evidence_rule(formation) == PG_RETURN_TYPE_FORM);
	assert(pg_evidence_subject(formation)->core == effectful);
	assert(formation == pg_prove_effect_type(&typing, ab, universe));
	assert(!pg_prove_effect_type(&typing, NULL, universe));
	assert(pg_evidence_subject(pg_prove_return_content(&typing, formation))->core == u);
	struct pg_derivation_parameters parameters;
	assert(!pg_derivation_parameters(formation, &parameters) && parameters.effects == ab);
	const struct pg_evidence *premises[] = {universe};
	assert(pg_evidence_subject(formation)->operands[0] == pg_evidence_subject(universe));
	assert(pg_prove_derivation(&typing, PG_RETURN_TYPE_FORM, &parameters, 1, premises) == formation);
	parameters.effects = NULL;
	assert(!pg_prove_derivation(&typing, PG_RETURN_TYPE_FORM, &parameters, 1, premises));
	const struct pg_object *m = pg_binder(graph);
	const struct pg_evidence *scope = pg_prove_context_extension(&typing, context, m,
		pg_prove_thunk_type(&typing, formation));
	const struct pg_evidence *force = pg_prove_force(&typing, pg_prove_variable(&typing, scope, m));
	assert(force && pg_evidence_classifier(force) == effectful);
	assert(!pg_prove_return_value(&typing, force));
	assert(pg_evidence_subject(pg_prove_classifier(&typing, scope, force))->core == effectful);
	const struct pg_object *x = pg_binder(graph), *k = pg_binder(graph);
	const struct pg_evidence *domain = pg_prove_projection(&typing, scope, universe);
	const struct pg_evidence *body_scope = pg_prove_context_extension(&typing, scope, x, domain);
	const struct pg_evidence *following_type = pg_prove_effect_type(&typing, only_c,
		pg_prove_projection(&typing, body_scope, universe));
	const struct pg_evidence *pi = pg_prove_pi(&typing, body_scope, following_type);
	const struct pg_evidence *both = pg_prove_context_extension(&typing, scope, k,
		pg_prove_thunk_type(&typing, pi));
	const struct pg_evidence *source = pg_prove_projection(&typing, both, force);
	const struct pg_evidence *continuation = pg_prove_force(&typing, pg_prove_variable(&typing, both, k));
	const struct pg_evidence *fold = pg_prove_fold(&typing, source, continuation);
	const struct pg_effect_row *abc = pg_effect_union(graph, ab, only_c);
	assert(fold && pg_effect_type_view(pg_evidence_classifier(fold), &row, &value));
	assert(row == abc && value == u && pg_effect_count(row) == 3);
	assert(pg_prove_fold(&typing, source, continuation) == fold);
	const struct pg_evidence *recovered = pg_prove_classifier(&typing, both, fold);
	assert(recovered && pg_evidence_subject(recovered)->core == pg_evidence_classifier(fold));
	assert(!pg_prove_return_value(&typing, fold));
	assert(!pg_derivation_parameters(fold, &parameters));
	const struct pg_evidence *fold_premises[] = {source, continuation};
	assert(pg_prove_derivation(&typing, PG_FOLD_ELIM, &parameters, 2, fold_premises) == fold);
	const struct pg_object *ignored = pg_binder(graph);
	const struct pg_evidence *raw_scope = pg_prove_context_extension(&typing, both, ignored,
		pg_prove_projection(&typing, both, universe));
	const struct pg_evidence *raw_pi = pg_prove_pi(&typing, raw_scope, pg_prove_projection(&typing, raw_scope, pi));
	const struct pg_evidence *raw_continuation = pg_prove_lambda(&typing, raw_pi,
		pg_prove_projection(&typing, raw_scope, continuation));
	assert(raw_continuation && !pg_prove_fold(&typing, source, raw_continuation));
	const struct pg_evidence *target = pg_prove_effect_type(&typing, abc,
		pg_prove_projection(&typing, scope, universe));
	const struct pg_evidence *widened = pg_prove_effect_subsumption(&typing, force, target);
	assert(widened && pg_evidence_rule(widened) == PG_EFFECT_SUBSUMPTION);
	assert(pg_evidence_premise_count(widened) == 2 && !pg_evidence_retained_premise_count(widened));
	assert(pg_evidence_premise(widened, 0) == force && pg_evidence_premise(widened, 1) == target);
	const struct pg_evidence *alternate_force = pg_prove_reindex(&typing,
		pg_prove_substitution_projection(&typing, scope, scope), force);
	assert(alternate_force != force && pg_evidence_subject(alternate_force) == pg_evidence_subject(force));
	const struct pg_evidence *selected_widening = pg_prove_effect_subsumption(&typing, alternate_force, target);
	assert(selected_widening != widened && pg_evidence_subject(selected_widening) == pg_evidence_subject(widened));
	assert(pg_evidence_retained_premise_count(selected_widening) == 1);
	assert(pg_evidence_premise(selected_widening, 0) == alternate_force);
	assert(pg_evidence_premise(selected_widening, 1) == target);
	const struct pg_evidence *unchanged = pg_prove_effect_subsumption(&typing, widened, target);
	assert(unchanged != widened && pg_evidence_subject(unchanged) == pg_evidence_subject(widened));
	assert(pg_evidence_premise(unchanged, 0) == widened && pg_evidence_premise(unchanged, 1) == target);
	const struct pg_evidence *force_type = pg_prove_classifier(&typing, scope, force);
	const struct pg_evidence *unchanged_force = pg_prove_effect_subsumption(&typing, force, force_type);
	assert(unchanged_force && pg_evidence_subject(unchanged_force) == pg_evidence_subject(force));
	assert(!pg_evidence_subject(unchanged_force)->origin && pg_evidence_retained_premise_count(unchanged_force) == 2);
	assert(pg_evidence_premise(unchanged_force, 0) == force && pg_evidence_premise(unchanged_force, 1) == force_type);
	reconstruct_derivation(&typing, selected_widening);
	reconstruct_derivation(&typing, unchanged);
	reconstruct_derivation(&typing, unchanged_force);
	assert(pg_evidence_subject(widened) != pg_evidence_subject(force));
	assert(pg_evidence_subject(widened)->core == pg_evidence_subject(force)->core);
	assert(pg_evidence_classifier(force) == effectful);
	assert(pg_evidence_classifier(widened) == pg_evidence_subject(target)->core);
	assert(pg_prove_classifier(&typing, scope, widened) == target);
	assert(pg_prove_effect_subsumption(&typing, force, target) == widened);
	assert(!pg_prove_effect_subsumption(&typing, widened, pg_prove_projection(&typing, scope, formation)));
	assert(!pg_prove_effect_subsumption(&typing, force, formation));
	const struct pg_evidence *wrong_type = pg_prove_effect_type(&typing, abc,
		pg_prove_universe(&typing, scope, 1));
	assert(!pg_prove_effect_subsumption(&typing, force, wrong_type));
	assert(!pg_prove_return_value(&typing, widened));
	assert(!pg_derivation_parameters(widened, &parameters));
	const struct pg_evidence *widening_premises[] = {force, target};
	assert(pg_prove_derivation(&typing, PG_EFFECT_SUBSUMPTION, &parameters, 2, widening_premises) == widened);
	pg_typing_destroy(&typing);
	assert(pg_evidence_premise(widened, 0) == force && pg_evidence_premise(widened, 1) == target);
	assert(pg_evidence_premise(selected_widening, 0) == alternate_force);
	assert(pg_evidence_premise(unchanged, 0) == widened);
	assert(pg_evidence_premise(unchanged_force, 1) == force_type);
	puts("effects: explicit closed sets, union laws, unknown is not empty, and pure-only views passed");
}

static void totality_classifier_test(struct pg_graph *graph)
{
	struct pg_typing typing;
	assert(!pg_typing_init(&typing, graph));
	const struct pg_evidence *context = pg_prove_empty_context(&typing);
	const struct pg_evidence *a = pg_prove_universe(&typing, context, 1);
	const struct pg_evidence *v = pg_prove_type_value(&typing,
		pg_prove_universe(&typing, context, 0));
	const struct pg_effect_row *empty = pg_effect_row(graph, 0, NULL), *row;
	const struct pg_evidence *types[2], *returned[2], *functions[2];
	const struct pg_evidence *termination_receipts[2][2], *termination_inputs[2][2];
	const struct pg_term *value;
	enum pg_totality grade;
	const struct pg_object *x = pg_binder(graph);
	const struct pg_evidence *scope = pg_prove_context_extension(&typing, context, x, a);
	for (unsigned i = 0; i < 2; ++i) {
		types[i] = pg_prove_computation_type(&typing, i, empty, a);
		returned[i] = pg_prove_return_contract(&typing, i, v);
		assert(types[i] && returned[i]);
		assert(pg_evidence_classifier(returned[i]) == pg_evidence_subject(types[i])->core);
		assert(pg_prove_return_contract(&typing, i, v) == returned[i]);
		assert(pg_prove_return_value(&typing, returned[i]) == v);
		assert(pg_evidence_subject(pg_prove_classifier(&typing, context, returned[i]))->core == pg_evidence_subject(types[i])->core);
		const struct pg_evidence *pi = pg_prove_pi(&typing, scope,
			pg_prove_projection(&typing, scope, types[i]));
		functions[i] = pg_prove_lambda(&typing, pi, pg_prove_return_contract(&typing, i,
			pg_prove_variable(&typing, scope, x)));
		assert(functions[i]);
		const struct pg_evidence *applied = pg_prove_application(&typing, functions[i], v);
		assert(applied && pg_evidence_classifier(applied) == pg_evidence_subject(types[i])->core);
		const struct pg_evidence *force = pg_prove_force(&typing, pg_prove_thunk(&typing, applied));
		assert(force && pg_evidence_classifier(force) == pg_evidence_classifier(applied));
		struct pg_derivation_parameters parameters;
		assert(!pg_derivation_parameters(returned[i], &parameters) && parameters.totality == i);
		assert(pg_prove_derivation(&typing, PG_RETURN_INTRO, &parameters, 1, &v) == returned[i]);
		parameters.totality = 2;
		assert(!pg_prove_derivation(&typing, PG_RETURN_INTRO, &parameters, 1, &v));
	}
	assert(pg_evidence_subject(returned[0]) != pg_evidence_subject(returned[1]) && returned[0] != returned[1]);
	assert(pg_evidence_subject(returned[0])->core == pg_evidence_subject(returned[1])->core);
	assert(pg_alpha_equal(pg_evidence_classifier(returned[0]), pg_evidence_classifier(returned[1])) == 0);
	assert(!pg_effect_type_view(pg_evidence_subject(types[1])->core, &row, &value));
	assert(!pg_return_type_view(pg_evidence_subject(types[1])->core, &value));
	assert(!pg_computation_type(graph, 2, empty, pg_evidence_subject(a)->core));
	assert(!pg_computation_type(graph, (enum pg_totality)-1, empty, pg_evidence_subject(a)->core));
	assert(!pg_prove_effect_subsumption(&typing, returned[0], types[1]));
	const struct pg_evidence *weakened = pg_prove_effect_subsumption(&typing, returned[1], types[0]);
	/* Widening retains the total construction, rather than replacing its inputs
	 * with those of a separately constructed partial Return. */
	assert(weakened && pg_evidence_subject(weakened)->origin == pg_evidence_subject(returned[1]));
	assert(!pg_evidence_subject(weakened)->operand_count);
	assert(pg_evidence_classifier(weakened) == pg_evidence_classifier(returned[0]));
	assert(weakened != returned[0] && pg_evidence_premise(weakened, 0) == returned[1]);
	const struct pg_evidence *environment = NULL;
	size_t proof_count = typing.proofs.count, subject_count = typing.occurrences.count;
	assert(pg_prove_construction_origin(&typing, weakened, &environment) == returned[1]);
	assert(!environment && typing.proofs.count == proof_count && typing.occurrences.count == subject_count);
	reconstruct_derivation(&typing, weakened);
	const struct pg_evidence *pure_value = pg_prove_total_pure_value(&typing, returned[1]);
	assert(pure_value && pg_evidence_judgement(pure_value) == PG_JUDGEMENT_VALUE);
	assert(pg_prove_total_pure_value(&typing, returned[1]) == pure_value);
	assert(pg_evidence_subject(pg_prove_classifier(&typing, context, pure_value))->core == pg_evidence_subject(a)->core);
	assert(request_whnf(graph, pg_evidence_subject(pure_value)->core, 1) == pg_evidence_subject(v)->core);
	assert(!pg_prove_total_pure_value(&typing, weakened));
	assert(!pg_prove_total_pure_value(&typing, functions[1]));
	assert(!pg_prove_total_pure_value(&typing, v));
	assert(!pg_prove_total_pure_value(&typing, NULL));
	/* A total annotation and even genuine operand/type pointers cannot turn
	 * an erased self-application into an accepted typed computation. */
	const struct pg_object *loop = pg_binder(graph);
	const struct pg_term *reference = pg_reference(graph, loop);
	const struct pg_term *delta = pg_lambda(graph, loop, pg_application(graph, reference, reference));
	const struct pg_term *omega = pg_application(graph, delta, delta);
	for (unsigned i = 0; i < 2; ++i) {
		const struct pg_evidence *source = i ? pg_prove_thunk(&typing, returned[1]) : returned[1];
		const struct pg_occurrence *subject = pg_evidence_subject(source);
		struct pg_occurrence claimed = *subject;
		claimed.core = i ? pg_application(graph, pg_reference(graph, &pg_thunk_operation), omega) : omega;
		const struct pg_occurrence *description = pg_occurrence_intern(&typing, &claimed,
			subject->operands, pg_occurrence_maps(subject));
		assert(description && !description->receipts);
		assert(!pg_prove_structural_subject(&typing, description));
		assert(!pg_evidence_for_subject(&typing, description, NULL));
		assert(pg_prove_structural_subject(&typing, pg_evidence_subject(source)) == source);
	}
	const struct pg_effect_row *nonempty = pg_effect_row(graph, 1, (const struct pg_object *[]){&pg_return_operation});
	const struct pg_evidence *effectful = pg_prove_effect_subsumption(&typing, returned[1],
		pg_prove_computation_type(&typing, PG_TOTALITY_TOTAL, nonempty, a));
	assert(effectful && !pg_prove_total_pure_value(&typing, effectful));
	const struct pg_evidence *suspended_effect = pg_prove_thunk(&typing, effectful);
	const struct pg_evidence *effect_termination = pg_prove_termination_type(&typing,
		pg_prove_classifier(&typing, context, suspended_effect), suspended_effect);
	assert(effect_termination && pg_prove_termination(&typing, effect_termination, suspended_effect));
	reconstruct_derivation(&typing, pure_value);
	/* Formation is not a termination proof for an arbitrary suspended input.
	 * FOLD preserves exactly the contracts assumed in its typed premises. */
	for (unsigned i = 0; i < 2; ++i) {
		const struct pg_object *m = pg_binder(graph);
		const struct pg_evidence *outer = pg_prove_context_extension(&typing, context, m,
			pg_prove_thunk_type(&typing, types[i]));
		const struct pg_evidence *input = pg_prove_force(&typing, pg_prove_variable(&typing, outer, m));
		assert(input && !pg_prove_return_value(&typing, input));
		const struct pg_evidence *symbolic = pg_prove_total_pure_value(&typing, input);
		assert(!!symbolic == i);
		if (symbolic) {
			assert(pg_evidence_classifier(symbolic) == pg_evidence_subject(a)->core);
			const struct pg_evidence *substitution = pg_prove_substitution_pair(&typing,
				pg_prove_substitution_projection(&typing, context, context), outer,
				pg_prove_thunk(&typing, returned[i]));
			const struct pg_evidence *specialized = pg_prove_reindex(&typing, substitution, symbolic);
			const struct pg_evidence *mapped = pg_prove_total_pure_value(&typing,
				pg_prove_reindex(&typing, substitution, input));
			assert(specialized && mapped);
			assert(pg_alpha_equal(pg_evidence_subject(specialized)->core, pg_evidence_subject(mapped)->core) == 1);
			assert(request_whnf(graph, pg_evidence_subject(specialized)->core, 1) == pg_evidence_subject(v)->core);
			reconstruct_derivation(&typing, symbolic);
		}
		const struct pg_evidence *suspended = pg_prove_variable(&typing, outer, m);
		const struct pg_evidence *suspended_type = pg_prove_classifier(&typing, outer, suspended);
		const struct pg_evidence *termination = pg_prove_termination_type(&typing, suspended_type, suspended);
		assert(termination && pg_termination_type_view(pg_evidence_subject(termination)->core, &value));
		assert(value == pg_evidence_subject(suspended)->core);
		const struct pg_evidence *witness = pg_prove_termination(&typing, termination, suspended);
		assert(!!witness == i);
		termination_receipts[i][0] = termination;
		termination_receipts[i][1] = witness;
		termination_inputs[i][0] = suspended_type;
		termination_inputs[i][1] = suspended;
		assert(pg_evidence_premise_count(termination) == 2);
		assert(pg_evidence_premise(termination, 0) == suspended_type);
		assert(pg_evidence_premise(termination, 1) == suspended);
		assert(!pg_evidence_retained_premise_count(termination));
		reconstruct_derivation(&typing, termination);
		struct pg_derivation_parameters parameters = {0};
		assert(pg_prove_derivation(&typing, PG_TERMINATION_INTRO, &parameters, 2,
			(const struct pg_evidence *[]){termination, suspended}) == witness);
		if (witness) {
			assert(pg_evidence_premise_count(witness) == 2);
			assert(pg_evidence_premise(witness, 0) == termination);
			assert(pg_evidence_premise(witness, 1) == suspended);
			assert(!pg_evidence_retained_premise_count(witness));
			const struct pg_evidence *alternate = pg_prove_reindex(&typing,
				pg_prove_substitution_projection(&typing, outer, outer), suspended);
			assert(alternate && alternate != suspended && pg_evidence_subject(alternate) == pg_evidence_subject(suspended));
			const struct pg_evidence *selected_type = pg_prove_termination_type(&typing, suspended_type, alternate);
			const struct pg_evidence *selected = pg_prove_termination(&typing, selected_type, alternate);
			assert(selected_type && selected && selected_type != termination && selected != witness);
			assert(pg_evidence_subject(selected_type) == pg_evidence_subject(termination));
			assert(pg_evidence_retained_premise_count(selected_type) == 1);
			assert(pg_evidence_retained_premise_count(selected) == 2);
			assert(pg_evidence_premise(selected_type, 1) == alternate);
			assert(pg_evidence_premise(selected, 0) == selected_type && pg_evidence_premise(selected, 1) == alternate);
			reconstruct_derivation(&typing, selected_type);
			reconstruct_derivation(&typing, selected);
			termination_receipts[i][0] = selected_type;
			termination_receipts[i][1] = selected;
			termination_inputs[i][1] = alternate;
			assert(pg_evidence_classifier(witness) == pg_evidence_subject(termination)->core);
			assert(pg_prove_classifier(&typing, outer, witness) == termination);
			struct pg_derivation_parameters parameters;
			assert(!pg_derivation_parameters(witness, &parameters));
			assert(pg_prove_derivation(&typing, PG_TERMINATION_INTRO, &parameters, 2,
				(const struct pg_evidence *[]){termination, suspended}) == witness);
		}
		assert(!pg_prove_termination_type(&typing, a, v));
		assert(!pg_prove_termination_type(&typing, suspended_type, v));
		assert(!pg_prove_termination(&typing, termination, v));
		const struct pg_evidence *other = pg_prove_thunk(&typing,
			pg_prove_projection(&typing, outer, returned[1]));
		assert(!pg_prove_termination(&typing, termination, other));
		const struct pg_evidence *raw = pg_prove_thunk(&typing,
			pg_prove_projection(&typing, outer, functions[1]));
		const struct pg_evidence *raw_type = pg_prove_classifier(&typing, outer, raw);
		const struct pg_evidence *raw_termination = pg_prove_termination_type(&typing, raw_type, raw);
		assert(raw_termination && !pg_prove_termination(&typing, raw_termination, raw));
		const struct pg_evidence *returned_thunk = pg_prove_return_contract(&typing, PG_TOTALITY_TOTAL, suspended);
		assert(returned_thunk);
		/* Termination of RETURN(thunk M) does not establish termination of M. */
		const struct pg_evidence *outer_thunk = pg_prove_thunk(&typing, returned_thunk);
		const struct pg_evidence *outer_type = pg_prove_classifier(&typing, outer, outer_thunk);
		assert(pg_prove_termination(&typing,
			pg_prove_termination_type(&typing, outer_type, outer_thunk), outer_thunk));
		assert(pg_evidence_classifier(pg_prove_force(&typing, pg_prove_return_value(&typing, returned_thunk))) == pg_evidence_classifier(input));
		for (unsigned j = 0; j < 2; ++j) {
			const struct pg_evidence *continuation = pg_prove_projection(&typing, outer, functions[j]);
			const struct pg_evidence *fold = pg_prove_fold(&typing, input, continuation);
			assert(fold && pg_computation_type_view(pg_evidence_classifier(fold), &grade, &row, &value));
			assert(grade == (i && j) && row == empty && value == pg_evidence_subject(a)->core);
			assert(pg_prove_fold(&typing, input, continuation) == fold);
			/* The result projection has its own typed domain. An ignored
			 * neutral prefix still blocks ordinary Fold, even when TOTAL. */
			const struct pg_evidence *constant_body = pg_prove_return_contract(&typing, j,
				pg_prove_projection(&typing, scope, v));
			const struct pg_evidence *constant = pg_prove_lambda(&typing,
				pg_evidence_for_subject(&typing, pg_evidence_subject(functions[j])->type, NULL), constant_body);
			constant = pg_prove_projection(&typing, outer, constant);
			const struct pg_evidence *constant_fold = pg_prove_fold(&typing, input, constant);
			struct pg_typed_query *prefix = pg_return_body_request(&typing, constant_fold);
			while (!pg_typed_query_advance(prefix, 1)) {}
			assert(!pg_typed_query_result(prefix));
			const struct pg_evidence *result = pg_prove_total_pure_value(&typing, constant_fold);
			assert(constant_fold && !!result == (i && j));
			assert(request_whnf(graph, pg_evidence_subject(constant_fold)->core, 1)
				!= pg_evidence_subject(returned[j])->core);
			if (result) {
				assert(request_whnf(graph, pg_evidence_subject(result)->core, 1) == pg_evidence_subject(v)->core);
				reconstruct_derivation(&typing, result);
				const struct pg_evidence *applied = pg_prove_application(&typing, constant, symbolic);
				assert(applied);
				const struct pg_evidence *right = pg_prove_total_pure_value(&typing, applied);
				assert(right && request_whnf(graph, pg_evidence_subject(right)->core, 64) == pg_evidence_subject(v)->core);
			}
			assert(pg_evidence_subject(pg_prove_classifier(&typing, outer, fold))->core == pg_evidence_classifier(fold));
			const struct pg_object *ignored = pg_binder(graph);
			const struct pg_evidence *inner = pg_prove_context_extension(&typing, outer, ignored,
				pg_prove_projection(&typing, outer, a));
			const struct pg_evidence *raw_body = pg_prove_projection(&typing, inner, functions[j]);
			const struct pg_evidence *raw_type = pg_prove_pi(&typing, inner,
				pg_prove_classifier(&typing, inner, raw_body));
			const struct pg_evidence *raw = pg_prove_lambda(&typing, raw_type, raw_body);
			assert(raw);
			const struct pg_evidence *raw_fold = pg_prove_fold(&typing, input, raw);
			assert(!!raw_fold == (i || !j));
			if (raw_fold) assert(!pg_prove_application_body(&typing, raw_fold,
				pg_prove_projection(&typing, outer, v)));
			if (raw_fold) {
				const struct pg_evidence *call = pg_prove_application(&typing, raw_fold,
					pg_prove_projection(&typing, outer, v));
				const struct pg_evidence *result = pg_prove_total_pure_value(&typing, call);
				assert(!!result == (i && j));
				if (result) {
					assert(request_whnf(graph, pg_evidence_subject(result)->core, 1) == pg_evidence_subject(v)->core);
					reconstruct_derivation(&typing, result);
				}
			}
			/* A literal RETURN is finite even when its declared guarantee was
			 * weakened. This uses typed inversion, not WHNF or an empty row. */
			assert(pg_prove_fold(&typing,
				pg_prove_projection(&typing, outer, weakened), raw));
		}
	}
	pg_typing_destroy(&typing);
	for (size_t i = 0; i < 2; ++i) {
		assert(pg_evidence_premise(termination_receipts[i][0], 0) == termination_inputs[i][0]);
		assert(pg_evidence_premise(termination_receipts[i][0], 1) == termination_inputs[i][1]);
		if (termination_receipts[i][1]) {
			assert(pg_evidence_premise(termination_receipts[i][1], 0) == termination_receipts[i][0]);
			assert(pg_evidence_premise(termination_receipts[i][1], 1) == termination_inputs[i][1]);
		}
	}
	puts("totality: distinct contracts, RETURN, directed weakening, APP/FORCE and Fold bounds passed");
}

static void deep_classifier_test(void)
{
	struct pg_graph graph;
	struct pg_typing typing;
	assert(!pg_graph_init(&graph));
	assert(!pg_typing_init(&typing, &graph));
	const struct pg_evidence *empty = pg_prove_empty_context(&typing);
	const struct pg_evidence *universe = pg_prove_universe(&typing, empty, 0);
	const struct pg_evidence *value = pg_prove_type_value(&typing, universe);
	for (size_t i = 0; i < 20000; ++i) {
		value = pg_prove_thunk(&typing,
			pg_prove_return(&typing, value));
		assert(value);
	}
	struct pg_typed_query *work = pg_classifier_request(&typing, empty, value);
	assert(work && !pg_typed_query_advance(work, 0));
	assert(pg_typed_query_role(work)->size == sizeof(struct pg_occurrence_input *));
	assert(!pg_typed_query_result(work));
	while (!pg_typed_query_advance(work, 1)) {}
	const struct pg_evidence *formation = pg_typed_query_result(work);
	assert(formation && pg_evidence_judgement(formation) == PG_JUDGEMENT_VALUE_TYPE);
	assert(pg_evidence_subject(formation)->core == pg_evidence_classifier(value));
	size_t proofs = typing.proofs.count, terms = graph.terms.count;
	assert(pg_prove_classifier(&typing, empty, value) == formation);
	assert(typing.proofs.count == proofs && graph.terms.count == terms);
	assert(!pg_prove_classifier(NULL, empty, value));
	uint64_t steps = pg_typed_query_steps(work);
	size_t queries = typing.typed_queries.count;
	for (size_t chunk = 1; chunk <= 64; chunk *= 64) {
		assert(pg_classifier_request(&typing, empty, value) == work);
		assert(pg_typed_query_advance(work, 0) == 1);
		assert(pg_typed_query_advance(work, chunk) == 1);
		assert(pg_typed_query_result(work) == formation);
		assert(pg_typed_query_steps(work) == steps && typing.typed_queries.count == queries);
		assert(typing.proofs.count == proofs && graph.terms.count == terms);
	}
	assert(!pg_classifier_request(NULL, empty, value));
	assert(!pg_classifier_request(&typing, empty, universe));
	const struct pg_object *binder = pg_binder(&graph);
	const struct pg_evidence *context = pg_prove_context_extension(&typing, empty, binder, universe);
	for (size_t i = 0; i < 64; ++i)
		context = pg_prove_context_extension(&typing, context, pg_binder(&graph), pg_prove_projection(&typing, context, universe));
	const struct pg_evidence *variable = pg_prove_variable(&typing, context, binder);
	assert(!pg_classifier_request(&typing, empty, variable));
	work = pg_classifier_request(&typing, context, variable);
	assert(work && !pg_typed_query_advance(work, 0));
	assert(!pg_typed_query_result(work));
	assert(pg_typed_query_advance(work, 1) == 1);
	formation = pg_typed_query_result(work);
	assert(pg_evidence_subject(formation)->core == pg_evidence_subject(universe)->core);
	assert(pg_evidence_context(formation) == pg_evidence_context(context));
	assert(pg_evidence_judgement(formation) == PG_JUDGEMENT_VALUE_TYPE);
	/* Pending requests belong to Typing, not to a caller's stack. */
	work = pg_classifier_request(&typing, context, pg_prove_return(&typing, variable));
	assert(work && !pg_typed_query_advance(work, 0));
	pg_typing_destroy(&typing);
	pg_graph_destroy(&graph);
	puts("classifier: 40000 nested constructors, direct formation reuse, no proof-history traversal");
}

static const struct pg_evidence *resume_clause(struct pg_typing *typing,
	const struct pg_operation_declaration *operation, const struct pg_evidence *carrier, const struct pg_operation_declaration *emit)
{
	const struct pg_object *a = pg_binder(typing->graph), *k = pg_binder(typing->graph);
	const struct pg_evidence *empty = pg_prove_empty_context(typing);
	const struct pg_evidence *extended = pg_prove_handler_context(typing, operation, empty, carrier, a, k);
	assert(extended);
	const struct pg_evidence *resume = pg_prove_force(typing, pg_prove_variable(typing, extended, k));
	const struct pg_evidence *argument = pg_prove_variable(typing, extended, a);
	const struct pg_evidence *body = emit ? pg_prove_request(typing, emit, argument, resume)
		: pg_prove_application(typing, resume, argument);
	return pg_prove_abstract(typing, empty, extended, body);
}

static void typed_request_inputs(struct pg_typing *typing, const struct pg_evidence *normal)
{
	const struct pg_object *label;
	const struct pg_term *inputs[2], *payload_type, *response_type;
	assert(normal && pg_computation_request_view(pg_evidence_subject(normal)->core, &label, &inputs[0], &inputs[1]));
	assert(pg_operation_label_types(label, &payload_type, &response_type));
	for (size_t i = 0; i < 2; ++i) {
		struct pg_typed_query *query = pg_typed_input_request(typing, normal, i);
		uint64_t steps = pg_typed_query_steps(query);
		pg_typed_query_advance(query, 0);
		assert(pg_typed_query_steps(query) == steps);
		while (!pg_typed_query_advance(query, i ? 64 : 1)) assert(pg_typed_query_steps(query) < 10000);
		const struct pg_evidence *input = pg_typed_query_result(query);
		assert(input && pg_alpha_equal(pg_evidence_subject(input)->core, inputs[i]) == 1);
		assert(pg_evidence_context(input) == pg_evidence_context(normal));
		const struct pg_term *domain, *codomain;
		const struct pg_object *binder;
		if (i) {
			assert(pg_pi_view(pg_evidence_classifier(input), &domain, &binder, &codomain));
			assert(pg_alpha_equal(domain, response_type) == 1);
		} else assert(pg_alpha_equal(pg_evidence_classifier(input), payload_type) == 1);
		reconstruct_derivation(typing, input);
		steps = pg_typed_query_steps(query);
		size_t proofs = typing->proofs.count, subjects = typing->occurrences.count;
		assert(pg_typed_input_request(typing, normal, i) == query);
		assert(pg_typed_query_advance(query, 64) == 1 && pg_typed_query_steps(query) == steps);
		assert(typing->proofs.count == proofs && typing->occurrences.count == subjects);
	}
}

struct handler_reader_fixture {
	const struct pg_handler_clause *clauses;
	size_t count;
	size_t *visits;
};

static struct pg_handler_clause checked_handler_clause(const void *owner, size_t i)
{
	const struct handler_reader_fixture *fixture = owner;
	assert(i < fixture->count && i == *fixture->visits);
	++*fixture->visits;
	return fixture->clauses[i];
}

static void request_typing_test(struct pg_graph *graph)
{
	struct pg_typing typing;
	assert(!pg_typing_init(&typing, graph));
	const struct pg_evidence *empty = pg_prove_empty_context(&typing);
	const struct pg_evidence *u0 = pg_prove_universe(&typing, empty, 0);
	const struct pg_evidence *u1 = pg_prove_universe(&typing, empty, 1);
	const struct pg_operation_declaration *op = pg_operation_declaration(&typing, u1, u1);
	const struct pg_operation_declaration *other = pg_operation_declaration(&typing, u1, u1);
	assert(op && other && pg_operation_label(op) != pg_operation_label(other));
	size_t proofs_before = typing.proofs.count;
	const struct pg_term *u1_core = pg_evidence_subject(u1)->core, *raw_payload, *raw_response;
	const struct pg_object *raw_label = pg_operation_label_create(graph, u1_core, u1_core);
	assert(raw_label && raw_label != pg_operation_label(op) && typing.proofs.count == proofs_before);
	assert(pg_operation_label_types(raw_label, &raw_payload, &raw_response));
	assert(raw_payload == u1_core && raw_response == u1_core);
	assert(!pg_operation_label_types(pg_binder(graph), &raw_payload, &raw_response));
	const struct pg_operation_declaration *checked = pg_operation_declaration_at(&typing, raw_label, u1, u1);
	assert(checked && pg_operation_label(checked) == raw_label);
	assert(checked == pg_operation_declaration_at(&typing, raw_label, u1, u1));
	assert(op == pg_operation_declaration_at(&typing, pg_operation_label(op), u1, u1));
	assert(!pg_operation_declaration_at(&typing, raw_label, u0, u1));
	assert(!pg_operation_declaration_at(&typing, raw_label, u1, u0));
	struct pg_typing local;
	assert(!pg_typing_init(&local, graph));
	assert(!pg_operation_declaration_at(&local, raw_label, u1, u1));
	const struct pg_evidence *local_u1 = pg_prove_universe(&local, pg_prove_empty_context(&local), 1);
	const struct pg_operation_declaration *local_declaration = pg_operation_declaration_at(&local, raw_label, local_u1, local_u1);
	assert(local_declaration && local_declaration != checked && pg_operation_label(local_declaration) == raw_label);
	assert(!pg_operation_declaration_at(&typing, raw_label, local_u1, local_u1));
	pg_typing_destroy(&local);
	const struct pg_object *x = pg_binder(graph);
	const struct pg_evidence *scope = pg_prove_context_extension(&typing, empty, x, u1);
	const struct pg_evidence *body = pg_prove_return(&typing, pg_prove_variable(&typing, scope, x));
	const struct pg_evidence *pi = pg_prove_pi(&typing, scope,
		pg_prove_classifier(&typing, scope, body));
	const struct pg_evidence *k = pg_prove_lambda(&typing, pi, body);
	const struct pg_evidence *payload = pg_prove_type_value(&typing, u0);
	for (enum pg_totality grade = PG_TOTALITY_UNSPECIFIED; grade <= PG_TOTALITY_TOTAL; ++grade) {
		const struct pg_evidence *ret = pg_prove_return_contract(&typing, grade, pg_prove_variable(&typing, scope, x));
		const struct pg_evidence *cont = pg_prove_lambda(&typing,
			pg_prove_pi(&typing, scope, pg_prove_classifier(&typing, scope, ret)), ret);
		const struct pg_evidence *req = pg_prove_request(&typing, op, payload, cont);
		enum pg_totality actual;
		const struct pg_effect_row *effects;
		const struct pg_term *value;
		assert(req && pg_computation_type_view(pg_evidence_classifier(req), &actual, &effects, &value));
		assert(actual == grade && pg_effect_count(effects) == 1);
		assert(pg_effect_contains(effects, pg_operation_label(op)) == 1);
		const struct pg_evidence *strong_return = pg_prove_return_contract(&typing,
			PG_TOTALITY_TOTAL, pg_prove_variable(&typing, scope, x));
		const struct pg_evidence *strong_cont = pg_prove_lambda(&typing,
			pg_prove_pi(&typing, scope,
				pg_prove_classifier(&typing, scope, strong_return)), strong_return);
		for (enum pg_totality target = PG_TOTALITY_UNSPECIFIED; target <= PG_TOTALITY_TOTAL; ++target) {
			const struct pg_evidence *carrier = pg_prove_computation_type(&typing, target,
				pg_effect_row(graph, 0, NULL), u1);
			struct pg_handler_clause clause = {op, resume_clause(&typing, op, carrier, NULL)};
			/* A stronger return clause does not establish termination of the input. */
			assert((pg_prove_handler(&typing, req, strong_cont, carrier, 1, &clause) != NULL)
				== (grade >= target));
			const struct pg_evidence *handled = pg_prove_handler(&typing, req, cont, carrier, 1, &clause);
			assert((handled != NULL) == (grade >= target));
			if (!handled) continue;
			assert(pg_prove_classifier(&typing, empty, handled) == carrier);
			struct pg_derivation_parameters parameters;
			assert(!pg_derivation_parameters(handled, &parameters));
			const struct pg_evidence *premises[6];
			for (size_t i = 0; i < 6; ++i) premises[i] = pg_evidence_premise(handled, i);
			assert(pg_prove_derivation(&typing, PG_HANDLER_ELIM, &parameters, 6, premises) == handled);
		}
	}
	const struct pg_evidence *request = pg_prove_request(&typing, op, payload, k);
	assert(request && pg_evidence_rule(request) == PG_REQUEST_INTRO);
	assert(pg_prove_request(&typing, op, payload, k) == request);
	const struct pg_evidence *identity_map = pg_prove_substitution_projection(&typing, empty, empty);
	const struct pg_evidence *selected_payload = pg_prove_reindex(&typing, identity_map, payload);
	const struct pg_evidence *selected_continuation = pg_prove_reindex(&typing, identity_map, k);
	const struct pg_evidence *returned_payload = pg_prove_return(&typing, payload);
	const struct pg_evidence *selected_return = pg_prove_reindex(&typing, identity_map, returned_payload);
	assert(selected_payload != payload && pg_evidence_subject(selected_payload) == pg_evidence_subject(payload));
	assert(selected_continuation != k && pg_evidence_subject(selected_continuation) == pg_evidence_subject(k));
	assert(selected_return != returned_payload && pg_evidence_subject(selected_return) == pg_evidence_subject(returned_payload));
	const struct pg_evidence *receipts[] = {
		request, pg_prove_request(&typing, op, selected_payload, k),
		pg_prove_request(&typing, op, payload, selected_continuation),
		pg_prove_fold(&typing, returned_payload, k),
		pg_prove_fold(&typing, selected_return, k),
		pg_prove_fold(&typing, returned_payload, selected_continuation)
	};
	const struct pg_evidence *receipt_inputs[][4] = {
		{pg_operation_payload_type(op), pg_operation_response_type(op), payload, k},
		{pg_operation_payload_type(op), pg_operation_response_type(op), selected_payload, k},
		{pg_operation_payload_type(op), pg_operation_response_type(op), payload, selected_continuation},
		{returned_payload, k}, {selected_return, k}, {returned_payload, selected_continuation}
	};
	const size_t retained[] = {0, 1, 1, 0, 1, 1};
	size_t receipt_proofs = typing.proofs.count, receipt_terms = graph->terms.count;
	for (size_t i = 0; i < 6; ++i) {
		size_t count = i < 3 ? 4 : 2;
		assert(receipts[i] && pg_evidence_premise_count(receipts[i]) == count);
		assert(pg_evidence_retained_premise_count(receipts[i]) == retained[i]);
		for (size_t j = 0; j < count; ++j) assert(pg_evidence_premise(receipts[i], j) == receipt_inputs[i][j]);
		assert(!pg_evidence_premise(receipts[i], count));
		struct pg_derivation_parameters inputs;
		assert(!pg_derivation_parameters(receipts[i], &inputs));
		assert(pg_prove_derivation(&typing, pg_evidence_rule(receipts[i]), &inputs, count, receipt_inputs[i]) == receipts[i]);
		if (i % 3) assert(receipts[i] != receipts[i - i % 3] &&
			pg_evidence_subject(receipts[i]) == pg_evidence_subject(receipts[i - i % 3]));
	}
	assert(typing.proofs.count == receipt_proofs && graph->terms.count == receipt_terms);
	const struct pg_object *label;
	const struct pg_term *a, *continuation;
	assert(pg_computation_request_view(pg_evidence_subject(request)->core, &label, &a, &continuation));
	assert(label == pg_operation_label(op) && a == pg_evidence_subject(payload)->core);
	assert(continuation == pg_evidence_subject(k)->core);
	const struct pg_effect_row *row;
	const struct pg_term *result_type;
	assert(pg_effect_type_view(pg_evidence_classifier(request), &row, &result_type));
	assert(pg_effect_count(row) == 1 && pg_effect_contains(row, label) == 1);
	assert(result_type == pg_evidence_subject(u1)->core);
	const struct pg_evidence *formation = pg_prove_classifier(&typing, empty, request);
	assert(formation && pg_evidence_subject(formation)->core == pg_evidence_classifier(request));
	assert(!pg_prove_return_value(&typing, request));
	struct pg_derivation_parameters parameters;
	assert(!pg_derivation_parameters(request, &parameters));
	assert(parameters.operation_label == pg_operation_label(op) && pg_evidence_request_declaration(request) == op);
	assert(!pg_evidence_request_declaration(payload));
	const struct pg_evidence *request_premises[] = {
		pg_operation_payload_type(op), pg_operation_response_type(op), payload, k
	};
	assert(pg_prove_derivation(&typing, PG_REQUEST_INTRO, &parameters, 4, request_premises) == request);
	assert(!pg_prove_derivation(&typing, PG_REQUEST_INTRO, &parameters, 3, request_premises));
	request_premises[0] = u0;
	assert(!pg_prove_derivation(&typing, PG_REQUEST_INTRO, &parameters, 4, request_premises));
	request_premises[0] = pg_operation_payload_type(op);
	parameters.operation_label = pg_operation_label(other);
	const struct pg_evidence *other_request = pg_prove_derivation(&typing, PG_REQUEST_INTRO, &parameters, 4, request_premises);
	assert(other_request && other_request != request && pg_evidence_request_declaration(other_request) == other);
	assert(!pg_prove_request(&typing, op, pg_prove_type_value(&typing, u1), k));
	const struct pg_operation_declaration *wrong_response = pg_operation_declaration(&typing, u1, u0);
	assert(wrong_response && !pg_prove_request(&typing, wrong_response, payload, k));
	assert(!pg_operation_declaration(&typing, pg_prove_projection(&typing, scope, u1), u1));
	assert(!pg_prove_request(&typing, op, payload, pg_prove_thunk(&typing, k)));
	const struct pg_object *other_label = pg_operation_label(other);
	const struct pg_evidence *effect_type = pg_prove_effect_type(&typing,
		pg_effect_row(graph, 1, &other_label), pg_prove_projection(&typing, scope, u1));
	const struct pg_evidence *effect_pi = pg_prove_pi(&typing, scope, effect_type);
	const struct pg_object *f = pg_binder(graph);
	const struct pg_evidence *function_scope = pg_prove_context_extension(&typing, empty, f,
		pg_prove_thunk_type(&typing, effect_pi));
	const struct pg_evidence *effect_k = pg_prove_force(&typing, pg_prove_variable(&typing, function_scope, f));
	const struct pg_evidence *chained = pg_prove_request(&typing, op,
		pg_prove_projection(&typing, function_scope, payload), effect_k);
	assert(chained && pg_effect_type_view(pg_evidence_classifier(chained), &row, &result_type));
	assert(pg_effect_count(row) == 2 && pg_effect_contains(row, label) == 1 && pg_effect_contains(row, other_label) == 1);
	formation = pg_prove_classifier(&typing, function_scope, chained);
	assert(formation && pg_evidence_subject(formation)->core == pg_evidence_classifier(chained));
	struct pg_whnf_work work;
	assert(!pg_whnf_work_init(&work, graph));
	const struct pg_evidence *normal = checked_normalize(&typing, &work, request);
	assert(normal && pg_computation_request_view(pg_evidence_subject(normal)->core, &label, &a, &continuation));
	assert(label == pg_operation_label(op));
	const struct pg_evidence *function = pg_prove_operation_function(&typing, op);
	assert(function && pg_evidence_rule(function) == PG_LAMBDA_INTRO);
	const struct pg_evidence *application = pg_prove_application(&typing, function, payload);
	enum pg_totality function_totality;
	assert(application && pg_computation_type_view(pg_evidence_classifier(application), &function_totality, &row, &result_type));
	assert(function_totality == PG_TOTALITY_TOTAL);
	assert(pg_effect_count(row) == 1 && pg_effect_contains(row, pg_operation_label(op)) == 1);
	normal = checked_normalize(&typing, &work, application);
	assert(normal && pg_computation_request_view(pg_evidence_subject(normal)->core, &label, &a, &continuation));
	assert(label == pg_operation_label(op) && a == pg_evidence_subject(payload)->core);
	/* Pure beta exposes a request, not its effectful response. Typed structure
	 * must expose the retained payload/continuation without executing it. */
	typed_request_inputs(&typing, normal);
	assert(!pg_prove_return_value(&typing, normal));
	const struct pg_evidence *carrier = pg_prove_return_type(&typing, u1);
	const struct pg_object *payload_binder = pg_binder(graph), *resume_binder = pg_binder(graph);
	assert(!pg_prove_handler_context(&typing, op, empty, u1, payload_binder, resume_binder));
	assert(!pg_prove_handler_context(&typing, op, scope, carrier, payload_binder, resume_binder));
	assert(!pg_prove_handler_context(&typing, op, empty, carrier, payload_binder, payload_binder));
	const struct pg_evidence *open_carrier = pg_prove_projection(&typing, function_scope, carrier);
	const struct pg_evidence *open_clause = pg_prove_handler_context(&typing, op,
		function_scope, open_carrier, payload_binder, resume_binder);
	assert(open_clause && pg_evidence_context(open_clause)->parent->parent == pg_evidence_context(function_scope));
	const struct pg_evidence *clause = resume_clause(&typing, op, carrier, NULL);
	assert(clause);
	const struct pg_evidence *second_request = pg_prove_request(&typing, other,
		pg_prove_variable(&typing, scope, x), pg_prove_projection(&typing, scope, k));
	const struct pg_evidence *second_continuation = pg_prove_lambda(&typing,
		pg_prove_pi(&typing, scope, pg_prove_classifier(&typing, scope, second_request)), second_request);
	const struct pg_evidence *two = pg_prove_request(&typing, op, payload, second_continuation);
	struct pg_handler_clause clauses[] = {{op, clause}, {other, clause}};
	const struct pg_evidence *handled = pg_prove_handler(&typing, two, k, carrier, 2, clauses);
	assert(handled && pg_evidence_rule(handled) == PG_HANDLER_ELIM);
	assert(pg_evidence_classifier(handled) == pg_evidence_subject(carrier)->core);
	assert(pg_prove_classifier(&typing, empty, handled) == carrier);
	assert(pg_prove_handler(&typing, two, k, carrier, 2, clauses) == handled);
	{
		size_t visits = 0;
		struct pg_handler_clause borrowed_clauses[] = {clauses[0], clauses[1]};
		const struct handler_reader_fixture borrowed = {borrowed_clauses, 2, &visits};
		size_t proofs = typing.proofs.count, occurrences = typing.occurrences.count, terms = graph->terms.count;
		assert(pg_prove_handler_inputs(&typing, two, k, carrier, 2, &borrowed, checked_handler_clause) == handled);
		assert(visits == 2 && typing.proofs.count == proofs && typing.occurrences.count == occurrences);
		assert(graph->terms.count == terms);
		/* The returned receipt borrows typed inputs, never the reader's storage. */
		borrowed_clauses[0] = (struct pg_handler_clause){0};
		assert(pg_evidence_premise(handled, 5) == clause);
		visits = 0;
		assert(!pg_prove_handler_inputs(&typing, two, k, carrier, 2, &borrowed, checked_handler_clause));
		assert(visits == 1 && typing.proofs.count == proofs);
		borrowed_clauses[0] = clauses[0];
		visits = 0;
		assert(!pg_prove_handler_inputs(&typing, two, k, carrier, 2, &borrowed, NULL));
		assert(!pg_prove_handler_inputs(&typing, two, k, carrier, SIZE_MAX, &borrowed, checked_handler_clause));
		assert(!pg_prove_handler_inputs(&typing, two, k, u1, 2, &borrowed, checked_handler_clause));
		assert(visits == 0);
		borrowed_clauses[1].body = payload;
		assert(!pg_prove_handler_inputs(&typing, two, k, carrier, 2, &borrowed, checked_handler_clause));
		assert(visits == 2 && typing.proofs.count == proofs);
	}
	const struct pg_handler_signature *signature = pg_evidence_handler_signature(handled);
	assert(signature && pg_handler_signature_count(signature) == 2);
	assert(pg_handler_signature_label(signature, 0) == pg_operation_label(op));
	assert(pg_handler_signature_label(signature, 1) == pg_operation_label(other));
	assert(!pg_handler_signature_label(signature, 2));
	assert(signature == pg_handler_signature(graph, 2,
		(const struct pg_object *[]){pg_operation_label(op), pg_operation_label(other)}));
	struct pg_derivation_parameters handler_parameters;
	assert(!pg_derivation_parameters(handled, &handler_parameters) && handler_parameters.handler == signature);
	const struct pg_evidence *handler_premises[9];
	for (size_t i = 0; i < 9; ++i) handler_premises[i] = pg_evidence_premise(handled, i);
	/* Typed children retain the structure; only signature proofs and exact
	 * alternative receipt selections need independent premise edges. */
	const struct pg_evidence *handler_receipts[7];
	const struct pg_evidence *handler_inputs[7][9];
	const struct pg_evidence *handler_selected[] = {
		pg_prove_reindex(&typing, identity_map, two), selected_continuation,
		pg_prove_reindex(&typing, identity_map, carrier),
		pg_prove_reindex(&typing, identity_map, clause),
		pg_prove_reindex(&typing, identity_map, u1)
	};
	const size_t selected_slots[] = {0, 1, 2, 5};
	for (size_t i = 0; i < 5; ++i) assert(handler_selected[i]);
	const size_t handler_retained[] = {4, 5, 5, 5, 5, 6, 4};
	for (size_t i = 0; i < 7; ++i) {
		memcpy(handler_inputs[i], handler_premises, sizeof(handler_premises));
		if (i && i < 5) handler_inputs[i][selected_slots[i - 1]] = handler_selected[i - 1];
		if (i == 5) handler_inputs[i][5] = handler_inputs[i][8] = handler_selected[3];
		if (i == 6) handler_inputs[i][3] = handler_selected[4];
		handler_receipts[i] = pg_prove_derivation(&typing, PG_HANDLER_ELIM, &handler_parameters, 9, handler_inputs[i]);
		assert(handler_receipts[i]);
		assert(pg_evidence_subject(handler_receipts[i]) == pg_evidence_subject(handled));
		assert(pg_evidence_premise_count(handler_receipts[i]) == 9);
		assert(pg_evidence_retained_premise_count(handler_receipts[i]) == handler_retained[i]);
		for (size_t j = 0; j < 9; ++j) assert(pg_evidence_premise(handler_receipts[i], j) == handler_inputs[i][j]);
		assert(!pg_evidence_premise(handler_receipts[i], 9));
		assert(pg_prove_derivation(&typing, PG_HANDLER_ELIM, &handler_parameters, 9, handler_inputs[i]) == handler_receipts[i]);
		reconstruct_derivation(&typing, handler_receipts[i]);
		for (size_t j = 0; j < i; ++j) assert(handler_receipts[i] != handler_receipts[j]);
	}
	assert(handler_receipts[0] == handled);
	for (size_t i = 0; i < 7; ++i) {
		struct pg_handler_clause selected[2];
		for (size_t j = 0; j < 2; ++j) selected[j] = (struct pg_handler_clause){
			pg_operation_declaration_at(&typing, pg_operation_label(clauses[j].operation),
				handler_inputs[i][3 + 3 * j], handler_inputs[i][4 + 3 * j]), handler_inputs[i][5 + 3 * j]};
		size_t visits = 0;
		const struct handler_reader_fixture reader = {selected, 2, &visits};
		assert(pg_prove_handler_inputs(&typing, handler_inputs[i][0], handler_inputs[i][1],
			handler_inputs[i][2], 2, &reader, checked_handler_clause) == handler_receipts[i]);
		assert(visits == 2);
		memset(selected, 0, sizeof(selected));
		for (size_t j = 0; j < 9; ++j) assert(pg_evidence_premise(handler_receipts[i], j) == handler_inputs[i][j]);
	}
	assert(pg_prove_derivation(&typing, PG_HANDLER_ELIM, &handler_parameters, 9, handler_premises) == handled);
	assert(!pg_prove_derivation(&typing, PG_HANDLER_ELIM, &handler_parameters, 8, handler_premises));
	handler_premises[3] = u0;
	assert(!pg_prove_derivation(&typing, PG_HANDLER_ELIM, &handler_parameters, 9, handler_premises));
	handler_premises[3] = pg_evidence_premise(handled, 3);
	normal = checked_normalize(&typing, &work, handled);
	const struct pg_evidence *answer = pg_prove_return_value(&typing, normal);
	assert(answer && pg_evidence_subject(answer)->core == pg_evidence_subject(payload)->core);
	{
		/* The checked result exposes its returned value without replaying
		 * the source handler's clauses. Inversion and structural access agree. */
		struct pg_typed_query *input = pg_typed_input_request(&typing, normal, 0);
		while (!pg_typed_query_advance(input, 1)) assert(pg_typed_query_steps(input) < 10000);
		assert(pg_typed_query_result(input));
		assert(pg_evidence_subject(pg_typed_query_result(input)) == pg_evidence_subject(answer));
		reconstruct_derivation(&typing, pg_typed_query_result(input));
		uint64_t input_steps = pg_typed_query_steps(input);
		size_t proofs = typing.proofs.count, occurrences = typing.occurrences.count;
		assert(pg_typed_input_request(&typing, normal, 0) == input);
		assert(pg_typed_query_advance(input, 64) == 1);
		assert(pg_typed_query_steps(input) == input_steps);
		assert(pg_prove_return_value(&typing, normal) == answer);
		assert(typing.proofs.count == proofs && typing.occurrences.count == occurrences);
		struct pg_typed_query *returned = pg_return_body_request(&typing, normal);
		while (!pg_typed_query_advance(returned, 1)) assert(pg_typed_query_steps(returned) < 10000);
		assert(pg_typed_query_result(returned));
		assert(pg_evidence_subject(pg_typed_query_result(returned)) == pg_evidence_subject(answer));
		input_steps = pg_typed_query_steps(input);
		assert(pg_typed_query_advance(returned, 64) == 1);
		assert(pg_typed_query_steps(input) == input_steps);
		const struct pg_evidence *suspended = pg_prove_thunk(&typing, handled);
		struct pg_nf_job *nf = pg_nf_request(&work, &pg_pure_policy, pg_evidence_subject(suspended)->core);
		while (pg_nf_advance(nf, 1) == PG_NF_PENDING) assert(pg_nf_steps(nf) < 10000);
		const struct pg_evidence *normal_thunk = pg_prove_normalization(&typing, suspended, pg_nf_certificate(nf));
		const struct pg_evidence *parents[] = {pg_prove_projection(&typing, scope, normal), normal_thunk};
		for (size_t i = 0; i < 2; ++i) {
			input = pg_typed_input_request(&typing, parents[i], 0);
			while (!pg_typed_query_advance(input, i ? 64 : 1)) assert(pg_typed_query_steps(input) < 10000);
			const struct pg_evidence *child = pg_typed_query_result(input);
			assert(child && pg_evidence_context(child) == pg_evidence_context(parents[i]));
			assert(pg_evidence_subject(child)->core == pg_evidence_subject(i ? normal : payload)->core);
			assert(pg_evidence_classifier(child) == pg_evidence_classifier(i ? normal : payload));
			const struct pg_evidence *extracted = i ? pg_prove_thunk_computation(&typing, parents[i])
				: pg_prove_return_value(&typing, parents[i]);
			assert(extracted && pg_evidence_subject(extracted) == pg_evidence_subject(child));
			reconstruct_derivation(&typing, child);
			struct pg_typed_query *absent = pg_typed_input_request(&typing, parents[i], 1);
			while (!pg_typed_query_advance(absent, 1)) assert(pg_typed_query_steps(absent) < 10000);
			assert(!pg_typed_query_result(absent));
		}
		const struct pg_evidence *body = pg_prove_projection(&typing, scope, normal);
		const struct pg_evidence *function = pg_prove_lambda(&typing,
			pg_prove_pi(&typing, scope,
				pg_prove_classifier(&typing, scope, body)), body);
		struct pg_function_graph_work generated;
		assert(function && !pg_function_graph_init(&generated, &typing, &work, function));
		enum pg_function_graph_status status;
		size_t steps = 0;
		do {
			status = pg_function_graph_advance(&generated, 1);
			assert(++steps < 10000);
		} while (status == PG_FUNCTION_GRAPH_PENDING);
		assert(status == PG_FUNCTION_GRAPH_DONE && pg_function_graph_formation(&generated));
		do {
			status = pg_function_graph_witness_advance(&generated, 1);
			assert(++steps < 10000);
		} while (status == PG_FUNCTION_GRAPH_PENDING);
		assert(status == PG_FUNCTION_GRAPH_DONE);
		const struct pg_evidence *call = pg_prove_application(&typing, pg_function_graph_witness(&generated), payload);
		const struct pg_evidence *packet = pg_prove_return_value(&typing, checked_normalize(&typing, &work, call));
		assert(packet);
		const struct pg_term *pair = pg_evidence_subject(packet)->core;
		assert(pair->kind == PG_APPLICATION && pair->as.application.function->kind == PG_APPLICATION);
		assert(pair->as.application.function->as.application.argument == pg_evidence_subject(payload)->core);
		pg_function_graph_destroy(&generated);
	}
	assert(!pg_prove_handler(&typing, two, k, carrier, 1, clauses));
	clauses[1] = clauses[0];
	assert(!pg_prove_handler(&typing, two, k, carrier, 2, clauses));
	clauses[0].operation = other; clauses[1].operation = op;
	const struct pg_evidence *reordered = pg_prove_handler(&typing, two, k, carrier, 2, clauses);
	assert(reordered);
	size_t visits = 0;
	const struct handler_reader_fixture reversed = {clauses, 2, &visits};
	assert(pg_prove_handler_inputs(&typing, two, k, carrier, 2, &reversed, checked_handler_clause) == reordered);
	assert(visits == 2);
	assert(pg_evidence_handler_signature(reordered) != signature);
	handler_parameters.handler = pg_evidence_handler_signature(reordered);
	assert(pg_prove_derivation(&typing, PG_HANDLER_ELIM, &handler_parameters, 9, handler_premises) == reordered);
	normal = checked_normalize(&typing, &work, reordered);
	assert(pg_evidence_subject(pg_prove_return_value(&typing, normal))->core == pg_evidence_subject(payload)->core);
	const struct pg_evidence *forward_carrier = pg_prove_effect_type(&typing,
		pg_effect_row(graph, 1, &other_label), u1);
	struct pg_handler_clause forward = {op, resume_clause(&typing, op, forward_carrier, NULL)};
	const struct pg_evidence *forwarded = pg_prove_handler(&typing, two, k, forward_carrier, 1, &forward);
	assert(forwarded);
	normal = checked_normalize(&typing, &work, forwarded);
	assert(pg_computation_request_view(pg_evidence_subject(normal)->core, &label, &a, &continuation));
	typed_request_inputs(&typing, normal);
	assert(label == other_label);
	typed_request_inputs(&typing, checked_normalize(&typing, &work, pg_prove_fold(&typing, two, k)));
	typed_request_inputs(&typing, checked_normalize(&typing, &work, pg_prove_projection(&typing, function_scope, forwarded)));
	const struct pg_evidence *open_two = pg_prove_request(&typing, op, pg_prove_variable(&typing, scope, x),
		pg_prove_projection(&typing, scope, second_continuation));
	struct pg_handler_clause open_forward = {op, pg_prove_projection(&typing, scope, forward.body)};
	const struct pg_evidence *open_handler = pg_prove_handler(&typing, open_two, pg_prove_projection(&typing, scope, k),
		pg_prove_projection(&typing, scope, forward_carrier), 1, &open_forward);
	typed_request_inputs(&typing, checked_normalize(&typing, &work, open_handler));
	const struct pg_evidence *map = pg_prove_substitution_pair(&typing,
		pg_prove_substitution_projection(&typing, empty, empty), scope, payload);
	typed_request_inputs(&typing, checked_normalize(&typing, &work, pg_prove_reindex(&typing, map, open_handler)));
	forward.body = clause;
	assert(!pg_prove_handler(&typing, two, k, forward_carrier, 1, &forward));
	assert(!pg_prove_handler(&typing, two, second_continuation, carrier, 2, clauses));
	struct pg_handler_clause extra = {op, resume_clause(&typing, op, carrier, other)};
	assert(extra.body && !pg_prove_handler(&typing, request, k, carrier, 1, &extra));
	const struct pg_evidence *pure_input = pg_prove_return(&typing, payload);
	const struct pg_evidence *zero_handler = pg_prove_handler(&typing, pure_input, k, carrier, 0, NULL);
	assert(zero_handler);
	visits = 0;
	assert(pg_prove_handler_inputs(&typing, pure_input, k, carrier, 0, &reversed, checked_handler_clause) == zero_handler);
	assert(!visits);
	const struct pg_object *both_labels[] = {pg_operation_label(op), other_label};
	const struct pg_evidence *swap_carrier = pg_prove_effect_type(&typing,
		pg_effect_row(graph, 2, both_labels), u1);
	struct pg_handler_clause swaps[] = {
		{op, resume_clause(&typing, op, swap_carrier, other)},
		{other, resume_clause(&typing, other, swap_carrier, op)}
	};
	const struct pg_evidence *swapped = pg_prove_handler(&typing, two, k, swap_carrier, 2, swaps);
	assert(swapped);
	normal = checked_normalize(&typing, &work, swapped);
	assert(pg_computation_request_view(pg_evidence_subject(normal)->core, &label, &a, &continuation));
	assert(label == other_label);
	typed_request_inputs(&typing, normal);
	pg_whnf_work_destroy(&work);
	struct pg_typing separate;
	assert(!pg_typing_init(&separate, graph));
	assert(!pg_prove_request(&separate, op, payload, k));
	assert(!pg_prove_handler_inputs(&separate, two, k, carrier, 2, &reversed, checked_handler_clause));
	assert(!visits);
	assert(!pg_prove_derivation(&separate, PG_HANDLER_ELIM,
		&handler_parameters, 9, handler_inputs[0]));
	pg_typing_destroy(&separate);
	pg_typing_destroy(&typing);
	for (size_t i = 0; i < 7; ++i)
		for (size_t j = 0; j < 9; ++j)
			assert(pg_evidence_premise(handler_receipts[i], j) == handler_inputs[i][j]);
	for (size_t i = 0; i < 6; ++i)
		for (size_t j = 0; j < (i < 3 ? 4 : 2); ++j)
			assert(pg_evidence_premise(receipts[i], j) == receipt_inputs[i][j]);
	puts("typed effects: signatures, multi-clause handlers, deep resumption, forwarding and effect bounds passed");
}

static void function_signature_inputs(struct pg_graph *graph)
{
	for (size_t variant = 0; variant < 8; ++variant) {
		struct pg_typing typing;
		struct pg_whnf_work evaluation;
		assert(!pg_typing_init(&typing, graph) && !pg_whnf_work_init(&evaluation, graph));
		const struct pg_evidence *empty = pg_prove_empty_context(&typing);
		const struct pg_evidence *u0 = pg_prove_universe(&typing, empty, 0);
		const struct pg_evidence *u1 = pg_prove_universe(&typing, empty, 1);
		const struct pg_object *a = pg_binder(graph), *x = pg_binder(graph);
		const struct pg_evidence *parameters = pg_prove_context_extension(&typing, empty, a, u1);
		const struct pg_evidence *domain = pg_prove_variable(&typing, parameters, a);
		const struct pg_evidence *scope = pg_prove_context_extension(&typing, parameters, x, domain);
		const struct pg_evidence *body = pg_prove_return(&typing, pg_prove_variable(&typing, scope, x));
		const struct pg_evidence *canonical_scope = scope;
		if (variant & 4) {
			const struct pg_evidence *unused = pg_prove_context_extension(&typing, parameters, pg_binder(graph),
				pg_prove_universe(&typing, parameters, 3));
			const struct pg_evidence *wide = pg_prove_pi(&typing, unused,
				pg_prove_projection(&typing, unused, pg_prove_return_type(&typing, domain)));
			domain = pg_prove_return_content(&typing, pg_prove_pi_constant_codomain(&typing, wide));
			const struct pg_evidence *selected = pg_prove_context_extension(&typing, parameters, x, domain);
			assert(selected && selected != scope && pg_evidence_context(selected) == pg_evidence_context(scope));
			scope = selected;
		}
		const struct pg_evidence *scoped_inputs[] = {
			pg_prove_universe(&typing, scope, 0), pg_prove_variable(&typing, scope, x)};
		assert(pg_evidence_premise_count(u0) == 1 && pg_evidence_retained_premise_count(u0) == 1);
		assert(pg_evidence_premise(u0, 0) == empty);
		for (size_t i = 0; i < 2; ++i) {
			assert(scoped_inputs[i] && pg_evidence_premise_count(scoped_inputs[i]) == 1);
			assert(pg_evidence_premise(scoped_inputs[i], 0) == scope);
			assert(pg_evidence_retained_premise_count(scoped_inputs[i]) == !!(variant & 4));
			reconstruct_derivation(&typing, scoped_inputs[i]);
		}
		assert(pg_evidence_for_context(&typing, pg_evidence_context(scope)) == canonical_scope);
		const struct pg_evidence *pi = pg_prove_pi(&typing, scope, pg_prove_classifier(&typing, scope, body));
		if (variant & 1) {
			assert(pg_prove_thunk_content(&typing, pg_prove_thunk_type(&typing, pi)) == pi);
			const struct pg_evidence *alternate = pg_prove_reindex(&typing,
				pg_prove_substitution_projection(&typing, parameters, parameters), pi);
			assert(alternate && pg_evidence_rule(alternate) != PG_PI_FORM);
			assert(pg_evidence_subject(alternate) == pg_evidence_subject(pi));
			pi = alternate;
		}
		/* No Lambda with the ordinary Pi receipt was accepted earlier. */
		const struct pg_evidence *function = pg_prove_lambda(&typing, pi, body);
		assert(function && pg_evidence_for_subject(&typing, pg_evidence_subject(function), NULL) == function);
		if (variant & 2) {
			const struct pg_evidence *argument = pg_prove_type_value(&typing, u0);
			const struct pg_evidence *map = pg_prove_substitution(&typing, parameters, empty, 1, &argument);
			function = pg_prove_reindex(&typing, map, function);
			assert(function);
		}
		struct pg_function_graph_work generated;
		assert(!pg_function_graph_init(&generated, &typing, &evaluation, function));
		enum pg_function_graph_status status;
		size_t steps = 0;
		do {
			status = pg_function_graph_advance(&generated, 1);
			assert(++steps < 10000);
		} while (status == PG_FUNCTION_GRAPH_PENDING);
		assert(status == PG_FUNCTION_GRAPH_DONE && pg_function_graph_formation(&generated));
		if (variant & 4) {
			const struct pg_term *signature = pg_evidence_classifier(pg_function_graph_formation(&generated));
			const struct pg_term *input, *result;
			const struct pg_object *binder;
			while (pg_pi_view(signature, &input, &binder, &result)) signature = result;
			uint64_t level;
			assert(pg_universe_level(signature, &level) && level == 4);
		}
		const struct pg_evidence *source = pg_function_graph_source(&typing, function);
		assert(source && pg_evidence_subject(source) == pg_evidence_subject(function));
		size_t proofs = typing.proofs.count, subjects = typing.occurrences.count;
		for (size_t i = 0; i < 100; ++i)
			assert(pg_function_graph_source(&typing, function) == source);
		assert(typing.proofs.count == proofs && typing.occurrences.count == subjects);
		pg_function_graph_destroy(&generated);
		pg_whnf_work_destroy(&evaluation);
		pg_typing_destroy(&typing);
		for (size_t i = 0; i < 2; ++i) assert(pg_evidence_premise(scoped_inputs[i], 0) == scope);
		assert(pg_evidence_premise(u0, 0) == empty);
	}
	puts("function graph: retained Pi/body, alternate admission, selected Universe and specialization without Lambda rebuilding");
}

static void context_alpha_test(struct pg_graph *graph)
{
	struct pg_typing typing, foreign;
	assert(!pg_typing_init(&typing, graph) && !pg_typing_init(&foreign, graph));
	const struct pg_evidence *empty = pg_prove_empty_context(&typing);
	const struct pg_evidence *u = pg_prove_universe(&typing, empty, 0);
	const struct pg_object *x = pg_binder(graph), *y = pg_binder(graph), *f = pg_binder(graph);
	const struct pg_evidence *inner = pg_prove_context_extension(&typing, empty, x, u);
	const struct pg_evidence *body = pg_prove_return_type(&typing, pg_prove_variable(&typing, inner, x));
	const struct pg_evidence *type = pg_prove_thunk_type(&typing, pg_prove_pi(&typing, inner, body));
	const struct pg_evidence *source = pg_prove_context_extension(&typing, empty, f, type);
	assert(source);
	const struct pg_term *alpha = pg_thunk_type(graph, pg_pi(graph, pg_evidence_subject(u)->core, y,
		pg_computation_type(graph, PG_TOTALITY_UNSPECIFIED, pg_effect_row(graph, 0, NULL), pg_reference(graph, y))));
	/* No formation of this raw target is supplied to the adapter. */
	const struct pg_context *target = pg_context_bind(&typing, NULL, f, alpha, PG_JUDGEMENT_VALUE);
	const struct pg_evidence *adapted = pg_prove_context_alpha(&typing, source, target);
	assert(adapted && pg_evidence_context(adapted) == target);
	assert(pg_prove_context_alpha(&typing, source, pg_evidence_context(source)) == source);
	reconstruct_derivation(&typing, adapted);
	assert(!pg_prove_context_alpha(&foreign, source, target));
	assert(!pg_prove_context_alpha(&typing, type, target));
	assert(!pg_prove_context_alpha(&typing, source, NULL));
	assert(!pg_prove_context_alpha(&typing, source,
		pg_context_bind(&typing, NULL, pg_binder(graph), alpha, PG_JUDGEMENT_VALUE)));
	assert(!pg_prove_context_alpha(&typing, source,
		pg_context_bind(&typing, NULL, f, pg_evidence_subject(u)->core, PG_JUDGEMENT_VALUE)));
	/* A family signature depends on its checked index telescope too. */
	const struct pg_object *family = pg_binder(graph);
	const struct pg_evidence *source_family = pg_prove_family_context_extension(&typing, empty, family,
		source, pg_prove_projection(&typing, source, u));
	const struct pg_context *target_family = pg_context_intern(&typing, &(struct pg_context){
		.binder = family, .judgement = PG_JUDGEMENT_TYPE_FAMILY, .indices = target,
		.declared_type = pg_context_signature(graph, NULL, target, pg_evidence_subject(u)->core)});
	adapted = pg_prove_context_alpha(&typing, source_family, target_family);
	assert(adapted && pg_evidence_context(adapted) == target_family);
	reconstruct_derivation(&typing, adapted);
	/* Renaming is an explicit, checked action, not the default alpha adapter. */
	const struct pg_object *a = pg_binder(graph), *b = pg_binder(graph);
	const struct pg_evidence *dependent = pg_prove_context_extension(&typing, inner, f,
		pg_prove_variable(&typing, inner, x));
	const struct pg_context *renamed_type = pg_context_bind(&typing, NULL, a,
		pg_evidence_subject(u)->core, PG_JUDGEMENT_VALUE);
	const struct pg_context *renamed = pg_context_bind(&typing, renamed_type, b,
		pg_reference(graph, a), PG_JUDGEMENT_VALUE);
	assert(!pg_prove_context_alpha(&typing, dependent, renamed));
	adapted = pg_prove_context_rename(&typing, dependent, renamed);
	assert(adapted && pg_evidence_context(adapted) == renamed);
	reconstruct_derivation(&typing, adapted);
	assert(pg_prove_telescope_correspondence(&typing, dependent, adapted));
	assert(!pg_prove_context_rename(&foreign, dependent, renamed));
	assert(!pg_prove_context_rename(&typing, dependent,
		pg_context_bind(&typing, renamed_type, b, pg_reference(graph, x), PG_JUDGEMENT_VALUE)));
	assert(!pg_prove_context_rename(&typing, dependent,
		pg_context_bind(&typing, renamed_type, b, pg_evidence_subject(u)->core, PG_JUDGEMENT_VALUE)));
	const struct pg_context *renamed_family = pg_context_intern(&typing, &(struct pg_context){
		.binder = pg_binder(graph), .judgement = PG_JUDGEMENT_TYPE_FAMILY, .indices = renamed,
		.declared_type = pg_context_signature(graph, NULL, renamed, pg_evidence_subject(u)->core)});
	const struct pg_evidence *dependent_family = pg_prove_family_context_extension(&typing, empty, family,
		dependent, pg_prove_projection(&typing, dependent, u));
	adapted = pg_prove_context_rename(&typing, dependent_family, renamed_family);
	assert(adapted && pg_evidence_context(adapted) == renamed_family);
	reconstruct_derivation(&typing, adapted);
	pg_typing_destroy(&foreign);
	pg_typing_destroy(&typing);
	puts("context alpha: raw annotations require fresh field evidence; nominal/free bindings remain fixed");
}

static void structural_scope_admission_test(struct pg_graph *graph)
{
	struct pg_typing typing;
	assert(!pg_typing_init(&typing, graph));
	const struct pg_object *x = pg_binder(graph);
	const struct pg_term *u0 = pg_universe(graph, 0), *u1 = pg_universe(graph, 1);
	const struct pg_context *scope = pg_context_bind(&typing, NULL, x, u0, PG_JUDGEMENT_VALUE);
	const struct pg_occurrence *value = pg_occurrence(&typing, PG_JUDGEMENT_VALUE,
		scope, pg_reference(graph, x), u0, NULL, 0, NULL);
	const struct pg_occurrence *wrong = pg_occurrence(&typing, PG_JUDGEMENT_VALUE,
		scope, value->core, u1, NULL, 0, NULL);
	assert(value && wrong && !typing.proofs.count);
	assert(!pg_prove_structural_subject(&typing, value));
	assert(!pg_prove_structural_subject(&typing, wrong));
	assert(!typing.proofs.count);
	const struct pg_evidence *empty = pg_prove_empty_context(&typing);
	const struct pg_evidence *type = pg_prove_universe(&typing, empty, 0);
	assert(type && !pg_prove_structural_subject(&typing, value));
	const struct pg_evidence *checked_scope = pg_prove_context_extension(&typing, empty, x, type);
	assert(checked_scope && pg_evidence_context(checked_scope) == scope);
	/* Earlier unavailability is not a permanent negative typing result. */
	const struct pg_evidence *checked = pg_prove_structural_subject(&typing, value);
	assert(checked && pg_evidence_subject(checked) == value);
	size_t proofs = typing.proofs.count;
	assert(pg_prove_structural_subject(&typing, value) == checked);
	assert(!pg_prove_structural_subject(&typing, wrong));
	assert(!pg_evidence_for_subject(&typing, wrong, NULL));
	assert(typing.proofs.count == proofs);
	pg_typing_destroy(&typing);
	puts("typed scope admission: unavailable context is not rejection; classifier checks remain exact");
}

static void continuation_names(void)
{
	const char *names[] = {
		"computation/force_answer/v1", "computation/fold_answer/v2",
		"iadt/match_answer/v1", "iadt/action_answer/v1",
		"symmetry/symmetry_answer/v1", "identity/right_endpoint/v1",
		"identity/left_endpoint/v1", "identity/action_body/v1",
		"identity/action_source/v1", "identity/thunk_return_field/v1",
		"identity/field_answer/v1"
	};
	for (size_t i = 0; i < sizeof(names) / sizeof(*names); ++i) {
		const struct pg_eval_continuation *entry = pg_computation_continuation_resolve(names[i]);
		assert(entry && entry->resume && !strcmp(entry->name, names[i]));
		assert(pg_computation_continuation_resolve(entry->name) == entry);
		for (size_t j = 0; j < i; ++j)
			assert(pg_computation_continuation_resolve(names[j]) != entry);
	}
	assert(!pg_computation_continuation_resolve(NULL));
	assert(!pg_computation_continuation_resolve("identity/action_body/v2"));
	assert(!pg_computation_continuation_resolve("tests/core/demand_answer/v1"));
	assert(!pg_computation_continuation_resolve("computation/fold_answer/v1"));
	assert(!pg_identity_continuation_resolve("computation/fold_answer/v2"));
	puts("continuation owners: versioned identities resolve only existing algorithms");
}

int main(void)
{
	arena_test();
	continuation_names();
	deep_classifier_test();
	dag_test();
	dag_shared_chain();
	dag_projected_cycle();
	index_distribution_test();
	struct pg_graph graph;
	assert(pg_graph_init(&graph) == 0);
	graph_test(&graph);
	context_test(&graph);
	evidence_test(&graph);
	evidence_owner_test(&graph);
	unary_inversion_receipts(&graph);
	returned_value_rebase_test(&graph);
	function_signature_inputs(&graph);
	context_alpha_test(&graph);
	structural_scope_admission_test(&graph);
	dependent_application_test(&graph);
	weakening_inputs(&graph);
	typed_substitution_test(&graph);
	family_instance_test(&graph);
	typed_restriction_test(&graph);
	computation_execution_test(&graph);
	request_forwarding_test(&graph);
	fold_association_test(&graph);
	demand_budget_test(&graph);
	auxiliary_demand_test(&graph);
	deferred_work_test(&graph);
	classifiers_test(&graph);
	effect_classifier_test(&graph);
	totality_classifier_test(&graph);
	request_typing_test(&graph);
	restriction_test(&graph);
	conversion_test(&graph);
	reduction_congruence_test(&graph);
	normal_form_test(&graph);
	beta_work_test(&graph);
	substitution_test(&graph);
	shared_substitution_test(&graph);
	evaluation_test(&graph);
	dimension_test(&graph);
	printf("graph: %zu terms; pointer-key interning and separate alpha comparison passed\n", graph.terms.count);
	pg_graph_destroy(&graph);
	return 0;
}
