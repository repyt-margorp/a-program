#ifndef A_PROGRAM_IR_REWRITE_CORE_H
#define A_PROGRAM_IR_REWRITE_CORE_H

#include <stddef.h>

struct ir_graph;
struct ir_term;
/* Borrowed root registrations are stable until explicitly removed or graph
 * destruction. Visitors enumerate every live term held outside the term graph,
 * including any terms in opaque owner payloads; they do not mutate the graph. */
struct ir_root_scope {
	struct ir_graph *graph;
	struct ir_root_scope *next;
	void *state;
	int (*visit)(void *, int (*)(void *, const struct ir_term *), void *);
};
enum ir_object_kind { IR_BINDER, IR_SEMANTIC };
struct ir_object {
	enum ir_object_kind kind;
	const void *owner;
	const void *payload;
};
/* Optional host identity supply for governed nominal-generation traces.
 * It does not inspect types or establish equality. Callbacks/storage are
 * borrowed. mark/finish nest; finish rolls back when no contraction commits. */
struct ir_identity_source {
	void *state;
	const struct ir_object *(*create)(void *, struct ir_graph *, enum ir_object_kind,
		const void *owner, const void *payload);
	size_t (*mark)(void *);
	int (*finish)(void *, size_t mark, int commit);
};
enum ir_term_kind { IR_LAMBDA, IR_APPLICATION, IR_REFERENCE };
struct ir_term {
	enum ir_term_kind kind;
	union {
		struct { const struct ir_object *binder; const struct ir_term *body; } lambda;
		struct { const struct ir_term *function, *argument; } application;
		const struct ir_object *reference;
	} as;
};
struct ir_binding { const struct ir_object *binder; const struct ir_term *value; };

/* Immutable nodes share graph lifetime unless collection is explicitly enabled;
 * owner payloads always do. Referenced inputs are borrowed and must outlive their
 * uses. Constructors establish no typing. Root scopes must be zero initialized. */
struct ir_graph *ir_graph_create(void);
const struct ir_identity_source *ir_graph_identity_view(const struct ir_graph *);
const struct ir_identity_source *ir_graph_identity_source(struct ir_graph *, const struct ir_identity_source *);
void ir_graph_destroy(struct ir_graph *graph);
void *ir_graph_allocate(struct ir_graph *graph, size_t bytes);
size_t ir_graph_term_count(const struct ir_graph *graph);
int ir_graph_roots_begin(struct ir_graph *, struct ir_root_scope *, void *,
	int (*)(void *, int (*)(void *, const struct ir_term *), void *));
void ir_graph_roots_end(struct ir_root_scope *);
/* Collection is opt-in. Only registered/reachable terms retain their lifetime
 * across collection; objects/payloads remain arena-owned. Live nodes never
 * move. Failure reclaims nothing. Epoch changes invalidate borrowed weak keys.
 * Collect only outside callbacks/traversals holding unregistered temporaries. */
int ir_graph_collect(struct ir_graph *, size_t, const struct ir_term *const *);
size_t ir_graph_epoch(const struct ir_graph *);
/* Zero disables automatic boundary collection. The compute driver supplies its
 * current root in addition to registered roots. No contraction is charged. */
void ir_graph_collect_after(struct ir_graph *, size_t terms);
int ir_graph_collect_boundary(struct ir_graph *, const struct ir_term *);
/* Exact node ownership, not structural equality. Borrowed foreign nodes are
 * excluded even when their shape matches an interned node. Allocates nothing. */
int ir_graph_owns(const struct ir_graph *, const struct ir_term *);
const struct ir_object *ir_object_create(struct ir_graph *graph,
	enum ir_object_kind kind, const void *owner, const void *payload);
/* Explicit generative creation uses the optional identity supply for either
 * kind. Ordinary binder creation is also governed; inert semantic decoding
 * and canonical atom interning through ir_object_create are not. */
const struct ir_object *ir_object_generate(struct ir_graph *, enum ir_object_kind,
	const void *owner, const void *payload);
const struct ir_term *ir_reference(struct ir_graph *graph, const struct ir_object *object);
/* Exact referent identity, independent of the reference cell's graph.
 * Returns 0/1, allocates nothing and establishes no typed judgement. */
int ir_reference_is(const struct ir_term *, const struct ir_object *);
const struct ir_term *ir_lambda(struct ir_graph *graph,
	const struct ir_object *binder, const struct ir_term *body);
const struct ir_term *ir_application(struct ir_graph *graph,
	const struct ir_term *function, const struct ir_term *argument);

/* Structural operations never dispatch semantic owners or accept judgements.
 * Comparisons return 1/0/-1 (yes/no/allocation failure).
 * Substitutions are simultaneous; later bindings shadow earlier bindings.
 * Replacements are not recursively substituted. Bound variables are freshened
 * where necessary to prevent capture, preserving free-reference identity. */
int ir_free_occurs(const struct ir_term *term, const struct ir_object *binder);
/* Select free candidate references in all roots, transitively visiting a
 * candidate's optional dependency term when selected. Candidates are unique;
 * dependencies are ordinary syntax, with no type/owner interpretation. One
 * scope-aware DAG traversal is shared by all roots and dependencies. Return
 * 1 success, 0 invalid arguments, -1 allocation failure; failure preserves the
 * caller's selected array. No graph mutation or semantic judgement occurs. */
int ir_free_closure(size_t root_count, const struct ir_term *const *roots,
	size_t count, const struct ir_binding *candidates, unsigned char *selected);
int ir_alpha_equal(const struct ir_term *left, const struct ir_term *right);
/* Independent root pairs share one scope-aware comparison memo. */
int ir_alpha_equal_many(size_t count, const struct ir_term *const *left,
	const struct ir_term *const *right);
const struct ir_term *ir_substitute(struct ir_graph *graph, const struct ir_term *term,
	size_t count, const struct ir_binding *bindings);
/* Build a fresh Lambda replacing unshadowed alpha-equal pattern occurrences.
 * Beta at the pattern recovers an alpha-equal input. This constructs code,
 * not a typing judgement, semantic equivalence or isomorphism. */
const struct ir_term *ir_abstract_term(struct ir_graph *, const struct ir_term *term,
	const struct ir_term *pattern);
/* One root beta contraction: 1 rewritten, 0 neutral, -1 failure.
 * Neutral/error leave result unchanged. No semantic reduction or type receipt. */
int ir_beta(struct ir_graph *graph, const struct ir_term *term, const struct ir_term **result);

#endif
