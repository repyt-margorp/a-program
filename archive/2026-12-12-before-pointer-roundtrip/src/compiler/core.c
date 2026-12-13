#include "core.h"
#include "memory.h"
#include "store.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

struct block {
	struct block *next;
	size_t used, capacity;
	max_align_t data[];
};
struct term_cell {
	struct ir_term term;
	struct term_cell *next;
	size_t mark;
	int live;
};
struct term_block { struct term_block *next; struct term_cell cells[1024]; };
struct ir_graph {
	struct block *blocks;
	struct term_block *term_blocks;
	struct term_cell *available;
	struct ir_table terms;
	const struct ir_identity_source *identities;
	struct ir_root_scope *roots;
	size_t mark, epoch, collection_floor, next_collection;
};

struct ir_graph *ir_graph_create(void) { return ir_calloc(1, sizeof(struct ir_graph)); }

const struct ir_identity_source *ir_graph_identity_view(const struct ir_graph *graph) { return graph->identities; }

const struct ir_identity_source *ir_graph_identity_source(struct ir_graph *graph, const struct ir_identity_source *source)
{
	const struct ir_identity_source *old = graph->identities; graph->identities = source; return old;
}

void ir_graph_destroy(struct ir_graph *graph)
{
	if (!graph) return;
	while (graph->roots) ir_graph_roots_end(graph->roots);
	while (graph->term_blocks) {
		struct term_block *next = graph->term_blocks->next;
		free(graph->term_blocks); graph->term_blocks = next;
	}
	while (graph->blocks) {
		struct block *next = graph->blocks->next;
		free(graph->blocks);
		graph->blocks = next;
	}
	free(graph->terms.entries);
	free(graph);
}

void *ir_graph_allocate(struct ir_graph *graph, size_t bytes)
{
	if (!graph) return NULL;
	if (bytes > SIZE_MAX - sizeof(max_align_t)) { ir_memory_fail(); return NULL; }
	size_t units = (bytes + sizeof(max_align_t) - 1) / sizeof(max_align_t);
	if (!units) units = 1;
	struct block *block = graph->blocks;
	if (!block || units > block->capacity - block->used) {
		size_t capacity = units > 256 ? units : 256;
		if (capacity > (SIZE_MAX - sizeof(struct block)) / sizeof(max_align_t)) { ir_memory_fail(); return NULL; }
		block = ir_calloc(1, sizeof(*block) + capacity * sizeof(max_align_t));
		if (!block) return NULL;
		block->next = graph->blocks;
		block->capacity = capacity;
		graph->blocks = block;
	}
	void *result = &block->data[block->used];
	block->used += units;
	return result;
}

size_t ir_graph_term_count(const struct ir_graph *graph) { return graph ? graph->terms.count : 0; }
size_t ir_graph_epoch(const struct ir_graph *graph) { return graph ? graph->epoch : 0; }

int ir_graph_roots_begin(struct ir_graph *graph, struct ir_root_scope *scope, void *state,
	int (*visit)(void *, int (*)(void *, const struct ir_term *), void *))
{
	if (!graph || !scope || scope->graph || !visit) return 0;
	*scope = (struct ir_root_scope){graph, graph->roots, state, visit};
	graph->roots = scope; return 1;
}

void ir_graph_roots_end(struct ir_root_scope *scope)
{
	if (!scope || !scope->graph) return;
	struct ir_root_scope **cursor = &scope->graph->roots;
	while (*cursor && *cursor != scope) cursor = &(*cursor)->next;
	if (*cursor) *cursor = scope->next;
	*scope = (struct ir_root_scope){0};
}

static int term_key(const struct ir_term *term, const void **first, const void **second)
{
	*second = NULL;
	if (term->kind == IR_REFERENCE) *first = term->as.reference;
	else if (term->kind == IR_LAMBDA) { *first = term->as.lambda.binder; *second = term->as.lambda.body; }
	else if (term->kind == IR_APPLICATION) { *first = term->as.application.function; *second = term->as.application.argument; }
	else return 0;
	return 1;
}

int ir_graph_owns(const struct ir_graph *graph, const struct ir_term *term)
{
	if (!graph || !term) return 0;
	const void *first, *second;
	if (!term_key(term, &first, &second)) return 0;
	const struct ir_entry *entry = ir_table_find(&graph->terms, first, second, term->kind);
	return entry && entry->first && entry->value == term;
}

struct collection {
	struct ir_graph *graph;
	const struct ir_term **stack;
	size_t count, capacity, live;
	struct ir_table foreign;
};

static int mark_term(void *state, const struct ir_term *root)
{
	struct collection *work = state;
	if (!root) return 1;
	if (!ir_reserve((void **)&work->stack, &work->capacity, 1, sizeof(*work->stack))) return 0;
	work->stack[work->count++] = root;
	while (work->count) {
		const struct ir_term *term = work->stack[--work->count];
		if (ir_graph_owns(work->graph, term)) {
			struct term_cell *cell = (struct term_cell *)((char *)term - offsetof(struct term_cell, term));
			if (cell->mark == work->graph->mark) continue;
			cell->mark = work->graph->mark; ++work->live;
		} else {
			struct ir_entry *old = ir_table_find(&work->foreign, term, NULL, 0);
			if (old && old->first) continue;
			if (!ir_table_put(&work->foreign, term, NULL, 0, term)) return 0;
		}
		if (!ir_reserve((void **)&work->stack, &work->capacity, work->count + 2, sizeof(*work->stack))) return 0;
		if (term->kind == IR_LAMBDA) work->stack[work->count++] = term->as.lambda.body;
		else if (term->kind == IR_APPLICATION) {
			work->stack[work->count++] = term->as.application.function;
			work->stack[work->count++] = term->as.application.argument;
		} else if (term->kind != IR_REFERENCE) return 0;
	}
	return 1;
}

int ir_graph_collect(struct ir_graph *graph, size_t count, const struct ir_term *const *roots)
{
	if (!graph || (count && !roots)) return 0;
	if (graph->epoch == SIZE_MAX) { ir_memory_fail(); return 0; }
	if (++graph->mark == 0) {
		for (struct term_block *block = graph->term_blocks; block; block = block->next)
			for (size_t i = 0; i < 1024; ++i) block->cells[i].mark = 0;
		graph->mark = 1;
	}
	struct collection work = {.graph = graph};
	struct ir_table replacement = {0}; int result = 0;
	for (struct ir_root_scope *scope = graph->roots; scope; scope = scope->next)
		if (!scope->visit(scope->state, mark_term, &work)) goto done;
	for (size_t i = 0; i < count; ++i) if (!mark_term(&work, roots[i])) goto done;
	replacement.capacity = 64;
	while (replacement.capacity/2 < work.live) {
		if (replacement.capacity > SIZE_MAX/2) { ir_memory_fail(); goto done; }
		replacement.capacity *= 2;
	}
	replacement.entries = ir_calloc(replacement.capacity, sizeof(*replacement.entries));
	if (!replacement.entries) goto done;
	/* All fallible allocation precedes reclamation. */
	graph->available = NULL;
	struct term_block **cursor = &graph->term_blocks;
	while (*cursor) {
		struct term_block *block = *cursor;
		size_t live = 0;
		for (size_t i = 0; i < 1024; ++i)
			if (block->cells[i].live && block->cells[i].mark == graph->mark) ++live;
		if (!live) { *cursor = block->next; free(block); continue; }
		for (size_t i = 0; i < 1024; ++i) {
			struct term_cell *cell = &block->cells[i];
			if (cell->live && cell->mark == graph->mark) {
				const void *first = NULL, *second = NULL;
				term_key(&cell->term, &first, &second);
				*ir_table_find(&replacement, first, second, cell->term.kind) =
					(struct ir_entry){first, second, &cell->term, cell->term.kind};
				++replacement.count;
			} else {
				cell->live = 0; cell->next = graph->available; graph->available = cell;
			}
		}
		cursor = &block->next;
	}
	free(graph->terms.entries); graph->terms = replacement;
	replacement = (struct ir_table){0}; ++graph->epoch;
	graph->next_collection = work.live > SIZE_MAX/2 ? SIZE_MAX : work.live*2;
	if (graph->next_collection < graph->collection_floor) graph->next_collection = graph->collection_floor;
	result = 1;
done:
	free(replacement.entries); free(work.stack); free(work.foreign.entries); return result;
}

void ir_graph_collect_after(struct ir_graph *graph, size_t terms)
{
	graph->collection_floor = terms; graph->next_collection = terms;
}

int ir_graph_collect_boundary(struct ir_graph *graph, const struct ir_term *root)
{
	return !graph->collection_floor || graph->terms.count < graph->next_collection ||
		ir_graph_collect(graph, 1, &root);
}

const struct ir_object *ir_object_create(struct ir_graph *graph,
	enum ir_object_kind kind, const void *owner, const void *payload)
{
	if (kind != IR_BINDER && kind != IR_SEMANTIC) return NULL;
	if (kind == IR_BINDER && graph && graph->identities)
		return ir_object_generate(graph, kind, owner, payload);
	struct ir_object *object = ir_graph_allocate(graph, sizeof(*object));
	if (object) *object = (struct ir_object){kind, owner, payload};
	return object;
}

const struct ir_object *ir_object_generate(struct ir_graph *graph,
	enum ir_object_kind kind, const void *owner, const void *payload)
{
	if (kind != IR_BINDER && kind != IR_SEMANTIC) return NULL;
	if (graph && graph->identities)
		return graph->identities->create(graph->identities->state, graph, kind, owner, payload);
	return ir_object_create(graph, kind, owner, payload);
}

static const struct ir_term *intern(struct ir_graph *graph, struct ir_term term,
	const void *first, const void *second)
{
	if (!graph || !first) return NULL;
	struct ir_entry *entry = ir_table_find(&graph->terms, first, second, term.kind);
	if (entry && entry->first) return entry->value;
	if (!ir_table_prepare(&graph->terms)) return NULL;
	if (!graph->available) {
		struct term_block *block = ir_calloc(1, sizeof(*block));
		if (!block) return NULL;
		block->next = graph->term_blocks; graph->term_blocks = block;
		for (size_t i = 0; i < 1024; ++i) {
			block->cells[i].next = graph->available; graph->available = &block->cells[i];
		}
	}
	struct term_cell *cell = graph->available; graph->available = cell->next;
	cell->live = 1; cell->mark = 0;
	struct ir_term *stored = &cell->term;
	*stored = term;
	entry = ir_table_find(&graph->terms, first, second, term.kind);
	*entry = (struct ir_entry){first, second, stored, term.kind};
	++graph->terms.count;
	return stored;
}

const struct ir_term *ir_reference(struct ir_graph *graph, const struct ir_object *object)
{
	return intern(graph, (struct ir_term){.kind = IR_REFERENCE, .as.reference = object}, object, NULL);
}

int ir_reference_is(const struct ir_term *term, const struct ir_object *object)
{
	return term && term->kind == IR_REFERENCE && term->as.reference == object;
}

const struct ir_term *ir_lambda(struct ir_graph *graph,
	const struct ir_object *binder, const struct ir_term *body)
{
	if (!binder || binder->kind != IR_BINDER || !body) return NULL;
	return intern(graph, (struct ir_term){.kind = IR_LAMBDA, .as.lambda = {binder, body}}, binder, body);
}

const struct ir_term *ir_application(struct ir_graph *graph,
	const struct ir_term *function, const struct ir_term *argument)
{
	if (!argument) return NULL;
	return intern(graph, (struct ir_term){.kind = IR_APPLICATION,
		.as.application = {function, argument}}, function, argument);
}

struct free_scope { size_t candidate, parent, depth; };
struct free_work { const struct ir_term *term; size_t scope; };

static size_t free_candidate(const struct ir_binding *bindings, size_t count,
	const struct ir_table *index, const struct ir_object *binder)
{
	if (count == 1) return bindings[0].binder == binder ? 0 : SIZE_MAX;
	struct ir_entry *entry = ir_table_find(index, binder, NULL, 0);
	return entry && entry->first ? (size_t)((const struct ir_binding *)entry->value - bindings) : SIZE_MAX;
}

static int free_masked(const struct free_scope *scopes, size_t scope, size_t candidate)
{
	while (scope != SIZE_MAX) {
		if (scopes[scope].candidate == candidate) return 1;
		scope = scopes[scope].parent;
	}
	return 0;
}

int ir_free_closure(size_t root_count, const struct ir_term *const *roots,
	size_t binding_count, const struct ir_binding *bindings, unsigned char *selected)
{
	if ((root_count && !roots) || (binding_count && (!bindings || !selected))) return 0;
	if (!binding_count) return 1;
	unsigned char local[64] = {0}, *used = local;
	struct free_work *stack = NULL;
	struct free_scope *scopes = NULL;
	size_t count = 0, capacity = 0, scope_count = 0, scope_capacity = 0, remaining = binding_count;
	struct ir_table seen = {0}, index = {0}; int result = -1;
	if (binding_count > sizeof(local)) { used = ir_calloc(binding_count, 1); if (!used) goto done; }
	for (size_t i = 0; i < binding_count; ++i) {
		if (!bindings[i].binder) { result = 0; goto done; }
		if (binding_count == 1) continue;
		struct ir_entry *entry = ir_table_find(&index, bindings[i].binder, NULL, 0);
		if (entry && entry->first) { result = 0; goto done; }
		if (!ir_table_put(&index, bindings[i].binder, NULL, 0, &bindings[i])) goto done;
	}
	if (!ir_reserve((void **)&stack, &capacity, root_count, sizeof(*stack))) goto done;
	for (size_t i = 0; i < root_count; ++i) if (roots[i]) stack[count++] = (struct free_work){roots[i], SIZE_MAX};
	while (count && remaining) {
		struct free_work work = stack[--count]; const struct ir_term *term = work.term;
		struct ir_entry *entry = ir_table_find(&seen, term, NULL, work.scope);
		if (entry && entry->first) continue;
		if (!ir_table_put(&seen, term, NULL, work.scope, term)) goto done;
		if (term->kind == IR_REFERENCE) {
			size_t candidate = free_candidate(bindings, binding_count, &index, term->as.reference);
			if (candidate == SIZE_MAX || used[candidate] || free_masked(scopes, work.scope, candidate)) continue;
			used[candidate] = 1; --remaining;
			if (bindings[candidate].value) {
				if (!ir_reserve((void **)&stack, &capacity, count + 1, sizeof(*stack))) goto done;
				stack[count++] = (struct free_work){bindings[candidate].value, SIZE_MAX};
			}
		} else if (term->kind == IR_LAMBDA) {
			size_t scope = work.scope, candidate = free_candidate(bindings, binding_count, &index, term->as.lambda.binder);
			if (candidate != SIZE_MAX && !used[candidate] && !free_masked(scopes, scope, candidate)) {
				/* The single-target query needs no scope allocation at all. */
				if (binding_count == 1) continue;
				if (!ir_reserve((void **)&scopes, &scope_capacity, scope_count + 1, sizeof(*scopes))) goto done;
				scopes[scope_count] = (struct free_scope){candidate, scope, scope == SIZE_MAX ? 1 : scopes[scope].depth + 1};
				scope = scope_count++;
			}
			if (scope != SIZE_MAX && scopes[scope].depth == binding_count) continue;
			if (!ir_reserve((void **)&stack, &capacity, count + 1, sizeof(*stack))) goto done;
			stack[count++] = (struct free_work){term->as.lambda.body, scope};
		} else {
			if (!ir_reserve((void **)&stack, &capacity, count + 2, sizeof(*stack))) goto done;
			stack[count++] = (struct free_work){term->as.application.argument, work.scope};
			stack[count++] = (struct free_work){term->as.application.function, work.scope};
		}
	}
	memcpy(selected, used, binding_count); result = 1;
done:
	if (used != local) free(used);
	free(stack); free(scopes); free(seen.entries); free(index.entries); return result;
}

int ir_free_occurs(const struct ir_term *term, const struct ir_object *binder)
{
	if (!term || !binder) return 0;
	unsigned char used;
	int result = ir_free_closure(1, &term, 1, &(struct ir_binding){binder, NULL}, &used);
	return result == 1 ? used : -1;
}

struct scope { const struct ir_object *left, *right; size_t parent; };
struct pair { const struct ir_term *left, *right; size_t scope; };

static size_t alpha_scope(const struct scope *scopes, size_t scope,
	const struct ir_object *left, const struct ir_object *right)
{
	while (scope != SIZE_MAX && scopes[scope].left != left && scopes[scope].right != right)
		scope = scopes[scope].parent;
	return scope;
}

int ir_alpha_equal_many(size_t amount, const struct ir_term *const *left_roots,
	const struct ir_term *const *right_roots)
{
	if (amount && (!left_roots || !right_roots)) return 0;
	struct pair *stack = NULL;
	struct scope *scopes = NULL;
	size_t count = 0, capacity = 0, scope_count = 0, scope_capacity = 0;
	struct ir_table seen = {0};
	int result = -1;
	for (size_t i = amount; i; --i) {
		const struct ir_term *left = left_roots[i - 1], *right = right_roots[i - 1];
		if (left == right) continue;
		if (!left || !right) { result = 0; goto done; }
		if (!ir_reserve((void **)&stack, &capacity, count + 1, sizeof(*stack))) goto done;
		stack[count++] = (struct pair){left, right, SIZE_MAX};
	}
	while (count) {
		struct pair pair = stack[--count];
		const struct ir_term *left = pair.left, *right = pair.right;
		if (left == right && pair.scope == SIZE_MAX) continue;
		if (left->kind != right->kind) { result = 0; goto done; }
		struct ir_entry *entry = ir_table_find(&seen, left, right, pair.scope);
		if (entry && entry->first) continue;
		if (!ir_table_put(&seen, left, right, pair.scope, left)) goto done;
		if (left->kind == IR_REFERENCE) {
			const struct ir_object *a = left->as.reference, *b = right->as.reference;
			size_t scope = alpha_scope(scopes, pair.scope, a, b);
			if (scope == SIZE_MAX ? a != b : scopes[scope].left != a || scopes[scope].right != b) {
				result = 0; goto done;
			}
		} else if (left->kind == IR_LAMBDA) {
			const struct ir_object *a = left->as.lambda.binder, *b = right->as.lambda.binder;
			size_t scope = pair.scope;
			/* Equal keys add no mapping unless they mask an outer endpoint. */
			if (a != b || alpha_scope(scopes, scope, a, b) != SIZE_MAX) {
				if (!ir_reserve((void **)&scopes, &scope_capacity, scope_count + 1, sizeof(*scopes))) goto done;
				scopes[scope_count] = (struct scope){a, b, scope};
				scope = scope_count++;
			}
			if (!ir_reserve((void **)&stack, &capacity, count + 1, sizeof(*stack))) goto done;
			stack[count++] = (struct pair){left->as.lambda.body, right->as.lambda.body, scope};
		} else {
			if (!ir_reserve((void **)&stack, &capacity, count + 2, sizeof(*stack))) goto done;
			stack[count++] = (struct pair){left->as.application.argument, right->as.application.argument, pair.scope};
			stack[count++] = (struct pair){left->as.application.function, right->as.application.function, pair.scope};
		}
	}
	result = 1;
done:
	free(stack); free(scopes); free(seen.entries);
	return result;
}

int ir_alpha_equal(const struct ir_term *left, const struct ir_term *right)
{
	return ir_alpha_equal_many(1, &left, &right);
}

struct environment { const struct ir_object *binder; const struct ir_term *value; size_t parent; };
struct frame {
	const struct ir_term *term, *left;
	const struct ir_object *binder;
	size_t environment;
	int phase;
};

static const struct ir_term *substitution_value(const struct environment *environments,
	size_t scope, const struct ir_object *binder)
{
	for (; scope != SIZE_MAX; scope = environments[scope].parent)
		if (environments[scope].binder == binder) return environments[scope].value;
	return NULL;
}

const struct ir_term *ir_substitute(struct ir_graph *graph, const struct ir_term *term,
	size_t binding_count, const struct ir_binding *bindings)
{
	if (!graph || !term || (binding_count && !bindings)) return NULL;
	if (!binding_count) return term;
	struct environment *environments = NULL;
	struct frame *stack = NULL;
	size_t environment_count = 0, environment_capacity = 0, count = 0, capacity = 0, root = SIZE_MAX;
	struct ir_table memo = {0};
	const struct ir_term *answer = NULL;
	if (!ir_reserve((void **)&environments, &environment_capacity, binding_count, sizeof(*environments)) ||
		!ir_reserve((void **)&stack, &capacity, 1, sizeof(*stack))) goto error;
	for (size_t i = 0; i < binding_count; ++i) {
		if (!bindings[i].binder || bindings[i].binder->kind != IR_BINDER || !bindings[i].value) goto error;
		int used = ir_free_occurs(term, bindings[i].binder);
		if (used < 0) goto error;
		if (!used) continue;
		environments[environment_count] = (struct environment){bindings[i].binder, bindings[i].value, root};
		root = environment_count++;
	}
	if (root == SIZE_MAX) { answer = term; goto done; }
	stack[count++] = (struct frame){.term = term, .environment = root};
	while (count) {
		struct frame *frame = &stack[count - 1];
		term = frame->term;
		if (!frame->phase) {
			struct ir_entry *entry = ir_table_find(&memo, term, NULL, frame->environment);
			if (entry && entry->first) { answer = entry->value; --count; continue; }
			if (term->kind == IR_REFERENCE) {
				answer = substitution_value(environments, frame->environment, term->as.reference);
				if (!answer) answer = term;
			} else if (term->kind == IR_APPLICATION) {
				frame->phase = 1;
				struct frame child = {.term = term->as.application.function, .environment = frame->environment};
				if (!ir_reserve((void **)&stack, &capacity, count + 1, sizeof(*stack))) goto error;
				stack[count++] = child;
				continue;
			} else {
				frame->binder = term->as.lambda.binder;
				/* Only supplied replacements can introduce free input binders.
				 * Fresh shadow-renaming entries cannot capture an input binder. */
				for (size_t i = 0; i < binding_count; ++i) {
					if (bindings[i].binder == frame->binder) continue;
					int captures = ir_free_occurs(bindings[i].value, frame->binder);
					if (captures < 0) goto error;
					if (captures) {
						frame->binder = ir_object_create(graph, IR_BINDER,
							frame->binder->owner, frame->binder->payload);
						if (!frame->binder) goto error;
						break;
					}
				}
				size_t environment = frame->environment;
				/* Preserve capture renaming and masks of supplied replacements.
				 * Otherwise this binder has its unchanged identity by default. */
				if (frame->binder != term->as.lambda.binder ||
					substitution_value(environments, environment, term->as.lambda.binder)) {
					if (!ir_reserve((void **)&environments, &environment_capacity, environment_count + 1, sizeof(*environments))) goto error;
					const struct ir_term *variable = ir_reference(graph, frame->binder);
					if (!variable) goto error;
					environments[environment_count] = (struct environment){term->as.lambda.binder, variable, environment};
					environment = environment_count++;
				}
				frame->phase = 3;
				struct frame child = {.term = term->as.lambda.body, .environment = environment};
				if (!ir_reserve((void **)&stack, &capacity, count + 1, sizeof(*stack))) goto error;
				stack[count++] = child;
				continue;
			}
		} else if (frame->phase == 1) {
			frame->left = answer; frame->phase = 2;
			struct frame child = {.term = term->as.application.argument, .environment = frame->environment};
			if (!ir_reserve((void **)&stack, &capacity, count + 1, sizeof(*stack))) goto error;
			stack[count++] = child;
			continue;
		} else if (frame->phase == 2) {
			answer = ir_application(graph, frame->left, answer);
		} else {
			answer = ir_lambda(graph, frame->binder, answer);
		}
		if (!answer || !ir_table_put(&memo, term, NULL, frame->environment, answer)) goto error;
		--count;
	}
done:
	free(environments); free(stack); free(memo.entries);
	return answer;
error:
	free(environments); free(stack); free(memo.entries);
	return NULL;
}

const struct ir_term *ir_abstract_term(struct ir_graph *graph, const struct ir_term *term,
	const struct ir_term *pattern)
{
	if (!graph || !term || !pattern) return NULL;
	const struct ir_object *binder = ir_object_create(graph, IR_BINDER, NULL, NULL);
	const struct ir_term *variable = binder ? ir_reference(graph, binder) : NULL;
	struct frame *stack = NULL;
	size_t count = 0, capacity = 0;
	struct ir_table memo = {0};
	const struct ir_term *answer = NULL;
	if (!variable || !ir_reserve((void **)&stack, &capacity, 1, sizeof(*stack))) goto error;
	stack[count++] = (struct frame){.term = term};
	while (count) {
		struct frame *frame = &stack[count - 1];
		term = frame->term;
		if (!frame->phase) {
			struct ir_entry *entry = ir_table_find(&memo, term, NULL, 0);
			if (entry && entry->first) { answer = entry->value; --count; continue; }
			int matches = term->kind == pattern->kind ? ir_alpha_equal(term, pattern) : 0;
			if (matches < 0) goto error;
			if (matches) answer = variable;
			else if (term->kind == IR_REFERENCE) answer = term;
			else if (term->kind == IR_APPLICATION) {
				frame->phase = 1;
				struct frame child = {.term = term->as.application.function};
				if (!ir_reserve((void **)&stack, &capacity, count + 1, sizeof(*stack))) goto error;
				stack[count++] = child; continue;
			} else {
				/* A free pattern key shadowed here changes the meaning of all
				 * matching occurrences below. Do not consult child memo entries. */
				int shadowed = ir_free_occurs(pattern, term->as.lambda.binder);
				if (shadowed < 0) goto error;
				if (shadowed) answer = term;
				else {
					frame->phase = 3;
					struct frame child = {.term = term->as.lambda.body};
					if (!ir_reserve((void **)&stack, &capacity, count + 1, sizeof(*stack))) goto error;
					stack[count++] = child; continue;
				}
			}
		} else if (frame->phase == 1) {
			frame->left = answer; frame->phase = 2;
			struct frame child = {.term = term->as.application.argument};
			if (!ir_reserve((void **)&stack, &capacity, count + 1, sizeof(*stack))) goto error;
			stack[count++] = child; continue;
		} else if (frame->phase == 2) answer = ir_application(graph, frame->left, answer);
		else answer = ir_lambda(graph, term->as.lambda.binder, answer);
		if (!answer || !ir_table_put(&memo, term, NULL, 0, answer)) goto error;
		--count;
	}
	answer = ir_lambda(graph, binder, answer);
	free(stack); free(memo.entries); return answer;
error:
	free(stack); free(memo.entries); return NULL;
}

int ir_beta(struct ir_graph *graph, const struct ir_term *term, const struct ir_term **result)
{
	if (!graph || !term || !result) return -1;
	if (term->kind != IR_APPLICATION || term->as.application.function->kind != IR_LAMBDA) return 0;
	const struct ir_term *function = term->as.application.function;
	struct ir_binding binding = {function->as.lambda.binder, term->as.application.argument};
	const struct ir_term *answer = ir_substitute(graph, function->as.lambda.body, 1, &binding);
	if (!answer) return -1;
	*result = answer;
	return 1;
}
