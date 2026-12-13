#ifndef A_PROGRAM_IR_REWRITE_HOTT_H
#define A_PROGRAM_IR_REWRITE_HOTT_H

#include "language.h"
#include "compute.h"

struct ir_hott;
struct ir_boundary {
	const struct ir_object *binder;
	const struct ir_term *left, *right, *witness;
};
/* A temporary view decoded from IR for one step. Source variables stay bound
 * in abstraction; this view owns no authoritative terms or verification. */
struct ir_action_scope {
	struct ir_hott *hott;
	const struct ir_term *environment, *abstraction, *body;
	size_t count;
	const struct ir_boundary *boundaries;
	const struct ir_term *left, *right;
};
/* Temporary descriptive triple shared by Pi action and relational schemas. */
struct ir_action_pair {
	const struct ir_object *binders[3];
	const struct ir_term *values[3], *domains[3];
};
struct ir_action_owner {
	const void *owner;
	void *state;
	/* 0 unsupported/neutral, 1 rewrite, 2 permit ordinary application action,
	 * 3/4 demand the explicit left/right endpoint, 5 demand the source
	 * abstraction, -1 invalid work,
	 * -2 operational fault. No checking or
	 * recursive evaluation here. An instance has both endpoints, otherwise
	 * both are NULL. Type-family objects retain their unobserved action. */
	int (*act)(void *, const struct ir_action_scope *, const struct ir_term **);
	/* Explicitly qualified equations only; no checking/evaluation in this
	 * predicate. NULL leaves all this owner's action equations unqualified.
	 * Return 1/0 for qualified/unqualified, -1/-2 for invalidity/fault. */
	int (*pure)(void *, const struct ir_action_scope *);
	/* Qualified observation of a witness, using the same decoded scope.
	 * 1 rewrite, 0 unsupported, -1 invalid, -2 operational fault. */
	int (*observe)(void *, const struct ir_action_scope *, const struct ir_term *operation, const struct ir_term **);
};
enum ir_hott_field { IR_TRR, IR_TRL, IR_LIFTR, IR_LIFTL, IR_HOTT_FIELD_COUNT };
struct ir_hott {
	struct ir_language *language;
	const struct ir_term *act, *scope, *empty, *boundary, *equal;
	const struct ir_term *fields[IR_HOTT_FIELD_COUNT];
	struct ir_action_owner *owners;
	size_t owner_count, owner_capacity;
	int sealed;
};
int ir_hott_init(struct ir_hott *, struct ir_language *);
void ir_hott_destroy(struct ir_hott *);
/* Owner state is borrowed and outlives all computation using this registry. */
int ir_hott_owner(struct ir_hott *, struct ir_action_owner);
/* Descriptive constructors only. Each boundary extends the source abstraction
 * by one binder. A selected witness is retained even when endpoints coincide. */
const struct ir_term *ir_hott_act(struct ir_hott *, const struct ir_term *);
const struct ir_term *ir_hott_instance(struct ir_hott *, const struct ir_term *family,
	const struct ir_term *left, const struct ir_term *right);
const struct ir_term *ir_hott_boundary(struct ir_hott *, const struct ir_term *environment,
	const struct ir_term *left, const struct ir_term *right, const struct ir_term *witness);
const struct ir_term *ir_hott_scoped(struct ir_hott *, const struct ir_term *environment,
	const struct ir_term *abstraction);
/* Decode ordinary Act/scoped-Act data with the shared scope algorithm.
 * Return 1 for a view, 0 for malformed/other data, -1 for allocation failure.
 * On success the caller frees *storage after using the borrowed scope. */
int ir_hott_action_scope(struct ir_hott *, const struct ir_term *, struct ir_action_scope *, struct ir_boundary **storage);
/* Structural canonical triple query only; no evaluation or proof admission.
 * 1 exact alpha-equivalent (a,a,Act a), 0 other, -1 allocation failure. */
int ir_hott_canonical(const struct ir_hott *, const struct ir_term *left,
	const struct ir_term *right, const struct ir_term *witness);
const struct ir_term *ir_hott_field(struct ir_hott *, enum ir_hott_field,
	const struct ir_term *family, const struct ir_term *value);
int ir_hott_field_view(const struct ir_hott *, const struct ir_term *, enum ir_hott_field *,
	const struct ir_term **family, const struct ir_term **value);
int ir_hott_observe(struct ir_hott *, const struct ir_term *operation, const struct ir_term *witness, const struct ir_term **);
/* Owner helpers preserve the source telescope and use Core substitution. */
const struct ir_term *ir_hott_child(const struct ir_action_scope *, const struct ir_term *);
const struct ir_term *ir_hott_endpoint(const struct ir_action_scope *, const struct ir_term *, unsigned side);
/* Fresh left/right/witness keys with the prescribed acted domain. Construction
 * grants no typing; recursive schema descriptions replace the proposed witness
 * domain by their own direct self code before checking the complete telescope. */
int ir_hott_pair(const struct ir_action_scope *, const struct ir_term *domain, struct ir_action_pair *);
const struct ir_term *ir_hott_extend(const struct ir_action_scope *, const struct ir_object *,
	const struct ir_term *body, const struct ir_term *left, const struct ir_term *right,
	const struct ir_term *witness);
struct ir_rule ir_hott_rule(struct ir_hott *);
/* Seal action registration and expose qualified fixed conversion: structural
 * scoped laws, diagonal fields and explicitly qualified owner equations.
 * Uses the existing action algorithm, not another evaluator. */
struct ir_rule ir_hott_conversion_rule(struct ir_hott *);

#endif
