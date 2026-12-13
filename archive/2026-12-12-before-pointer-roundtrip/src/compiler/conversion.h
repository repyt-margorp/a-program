#ifndef A_PROGRAM_IR_REWRITE_CONVERSION_H
#define A_PROGRAM_IR_REWRITE_CONVERSION_H

#include "verify.h"

/* A fixed, explicitly qualified pure equation registry. It excludes host,
 * source/checking controls and unqualified HOTT action. State outlives users. */
struct ir_conversion {
	struct ir_verifier *verifier;
	struct ir_rule *rules;
	size_t rule_count;
	const struct ir_term *normalize, *normal_form, *equal, *normalize_sequent;
	const struct ir_term *proof_convert, *proof_normalize;
	const struct ir_term *reduce_sequent, *proof_reduce;
	const struct ir_term *head, *head_form, *head_sequent, *proof_head;
	/* Strict one-contraction forward rewriting of a checked term. Normal
	 * inputs reject and blocked inputs remain blocked; no replacement is supplied. */
	const struct ir_term *step_sequent, *proof_step;
	const struct ir_term *compare, *compare_after_step, *compare_after_stop, *alternative;
};
int ir_conversion_init(struct ir_conversion *, struct ir_verifier *, size_t, const struct ir_rule *);
int ir_conversion_destroy(struct ir_conversion *);
struct ir_rule ir_conversion_rule(struct ir_conversion *);
/* A checking request, not an admitted conclusion. Returns the supplied sequent
 * only after fixed conversion; alpha reflexivity needs no normalization. */
const struct ir_term *ir_conversion_equal(struct ir_conversion *, const struct ir_sequent *,
	const struct ir_term *left, const struct ir_term *right);
const struct ir_term *ir_conversion_guard(struct ir_conversion *, const struct ir_term *computation,
	const struct ir_term *left, const struct ir_term *right);
const struct ir_term *ir_conversion_request(struct ir_conversion *, const struct ir_term *);
int ir_conversion_normal(const struct ir_conversion *, const struct ir_term *, const struct ir_term **);
/* Weak-head observation is distinct from full normalization. Its result must
 * never be used as the normal-form side of fixed conversion. */
const struct ir_term *ir_conversion_head_request(struct ir_conversion *, const struct ir_term *);
int ir_conversion_head(const struct ir_conversion *, const struct ir_term *, const struct ir_term **);

#endif
