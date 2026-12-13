#ifndef A_PROGRAM_IR_REWRITE_COMPUTE_H
#define A_PROGRAM_IR_REWRITE_COMPUTE_H

#include "core.h"
#include <stdint.h>

enum ir_compute_mode { IR_WEAK_HEAD, IR_NORMAL_FORM };
enum ir_compute_status { IR_COMPUTE_PENDING, IR_COMPUTE_DONE, IR_COMPUTE_BLOCKED, IR_COMPUTE_ERROR, IR_COMPUTE_FAULT };
struct ir_reduction {
	const struct ir_term *term;
	size_t argument;
	/* Optional recovery code for logical failure of a demanded operand.
	 * Blocking and operational faults never select this alternative. Pending
	 * continuation state belongs in the term before making the demand. */
	const struct ir_term *invalid;
};
struct ir_rule {
	const void *owner;
	void *state;
	/* 0 neutral, 1 rewrite, 2 demand argument in weak-head form, 3 blocked,
	 * -1 invalid work, -2 operational fault. Allocation failures in the shared
	 * allocator propagate automatically; other owner failures must distinguish
	 * these outcomes. Explicit blocked work performs no further traversal.
	 * Arguments are indexed left-to-right in the complete application spine.
	 * Rule definitions/semantic state are immutable during a step. Allocation
	 * and canonical literal interning are permitted. No implicit recursive
	 * evaluator, host I/O or acceptance from this callback. */
	int (*reduce)(void *, struct ir_graph *, const struct ir_term *, struct ir_reduction *);
};
struct ir_compute {
	struct ir_graph *graph;
	const struct ir_rule *rules;
	size_t rule_count;
	const struct ir_term *term;
	enum ir_compute_mode mode;
	enum ir_compute_status status;
	uint64_t steps;
};

/* Exact arity, inert application view. No allocation or reduction. */
int ir_spine(const struct ir_term *, size_t arity,
	const struct ir_term **head, const struct ir_term **arguments);
/* One deterministic public contraction, sharing Core substitution for beta.
 * 0 normal/neutral, 1 rewritten, 2 blocked owner demand, -1 invalid work,
 * -2 operational fault (including allocation failure).
 * No contraction leaves output unchanged. Traversal/allocation are not a time
 * bound; internal stacks are destroyed at the completed public boundary. */
int ir_compute_step(struct ir_graph *, const struct ir_rule *, size_t,
	const struct ir_term *, enum ir_compute_mode, const struct ir_term **);
void ir_compute_init(struct ir_compute *, struct ir_graph *, const struct ir_rule *,
	size_t, const struct ir_term *, enum ir_compute_mode);
/* Zero budget is inert. Fuel counts contractions, not terminal observation.
 * Every completed contraction leaves the full residual term available.
 * Strong normalization retains neutral demanded eliminations; weak-head
 * execution waits for them. Explicit owner blocking applies in both modes.
 * Invalid recovery is one contraction in the original surrounding context;
 * a waiting alternative stays blocked rather than normalizing its fallback. */
enum ir_compute_status ir_compute_advance(struct ir_compute *, uint64_t budget);

#endif
