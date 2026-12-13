#ifndef __ELABORATION_MATCH_H__
#define __ELABORATION_MATCH_H__

#include "elaboration_induction.h"

/* Source syntax lowers to the existing shared induction producer. */
struct ir_elaboration_match {
	struct ir_elaboration_induction *induction;
	const struct ir_term *scrutinee, *domain, *candidate, *result_type;
	const struct ir_term *family_rows, *family_branch, *family_code;
	const struct ir_term *index_branch, *index_ready, *index_rows, *index_code;
	const struct ir_term *hint_match, *hint_probe, *hint_branch, *hint_constant;
	const struct ir_term *lower, *refine, *refine_code;
	const struct ir_term *check_scrutinee, *check_branch;
	const struct ir_term *branch_template;
};
/* Complete omitted uniform source parameters using the actual fiber.
 * Returns 1 candidate, 0 unchanged, -1 malformed, -2 resource failure. */
int ir_elaboration_match_parameters(struct ir_elaboration_match *,
	const struct ir_term *family, const struct ir_term *indices,
	const struct ir_term **motive, const struct ir_term **branches);
int ir_elaboration_match_init(struct ir_elaboration_match *, struct ir_elaboration_induction *);
int ir_elaboration_match_synthesize(struct ir_elaboration_match *,
	const struct ir_elaboration_input *, const struct ir_term **);
int ir_elaboration_match_reduce(struct ir_elaboration_match *, struct ir_graph *,
	const struct ir_term *, struct ir_reduction *);

const struct ir_term *ir_elaboration_match_lower(struct ir_elaboration_match *,
	const struct ir_term *context, const struct ir_term *environment, const struct ir_term *family,
	const struct ir_term *motive, const struct ir_term *raw_branches, const struct ir_term *value);
const struct ir_term *ir_elaboration_match_lower_direct(struct ir_elaboration_match *,
	const struct ir_term *context, const struct ir_term *environment, const struct ir_term *family,
	const struct ir_term *motive, const struct ir_term *raw_branches, const struct ir_term *value);
int ir_elaboration_match_refine_reduce(struct ir_elaboration_match *, struct ir_graph *,
	const struct ir_term *, struct ir_reduction *);
int ir_elaboration_match_check(void *, struct ir_elaboration *, const struct ir_elaboration_input *,
	const struct ir_term *expected, const struct ir_term **);
int ir_elaboration_match_check_first(void *, struct ir_elaboration *, const struct ir_term *, const struct ir_term **child);
int ir_elaboration_match_check_reduce(struct ir_elaboration_match *, struct ir_graph *,
	const struct ir_term *, struct ir_reduction *);
int ir_elaboration_match_index_parameters(struct ir_datatypes *, const struct ir_term *family,
	size_t *count, struct ir_pi_parameter **parameters, const struct ir_term **bound);
/* Structural duplicate query only; no formation or conversion authority. */
int ir_elaboration_match_constant_preimage(struct ir_elaboration_match *,
	const struct ir_term *family, const struct ir_term *motive, const struct ir_term *classifier);
const struct ir_term *ir_elaboration_match_family(struct ir_elaboration_match *,
	const struct ir_term *context, const struct ir_term *environment, const struct ir_term *family,
	const struct ir_term *raw_branches, const struct ir_term *value);
/* Infer a field-only template using the checked constructor telescope. */
const struct ir_term *ir_elaboration_match_branch(struct ir_elaboration_match *,
	const struct ir_term *context, const struct ir_term *environment, const struct ir_term *family,
	const struct ir_term *label, const struct ir_term *raw);
/* 0 provably inapplicable, 1 candidate, -1 malformed/resource failure.
 * Descriptive scheduling only; no motive or body judgement is established. */
int ir_elaboration_match_index_possible(struct ir_elaboration_match *,
	const struct ir_term *family, const struct ir_term *label);
/* Construct an ordinary type-code function. Its whole formation is checked
 * by the caller's native induction; this builder establishes no judgement. */
const struct ir_term *ir_elaboration_match_index_function(struct ir_elaboration_match *,
	const struct ir_term *family, const struct ir_term *domain, const struct ir_term *bound,
	const struct ir_term *label, const struct ir_term *payload, size_t count,
	const struct ir_pi_parameter *parameters, const struct ir_term *default_type,
	size_t index_count, const struct ir_pi_parameter *indices);
int ir_elaboration_match_family_reduce(struct ir_elaboration_match *, struct ir_graph *,
	const struct ir_term *, struct ir_reduction *);
const struct ir_term *ir_elaboration_match_index(struct ir_elaboration_match *,
	const struct ir_term *context, const struct ir_term *environment, const struct ir_term *family,
	const struct ir_term *branches, const struct ir_term *value_descriptor,
	const struct ir_term *label, const struct ir_term *raw);
int ir_elaboration_match_index_reduce(struct ir_elaboration_match *, struct ir_graph *,
	const struct ir_term *, struct ir_reduction *);
int ir_elaboration_match_hint(void *, struct ir_elaboration *, const struct ir_elaboration_input *, const struct ir_term **);
const struct ir_term *ir_elaboration_match_hint_branch(struct ir_elaboration_match *,
	const struct ir_term *context, const struct ir_term *environment, const struct ir_term *family,
	const struct ir_term *label, const struct ir_term *raw, const struct ir_term *continuation);
int ir_elaboration_match_hint_reduce(struct ir_elaboration_match *, struct ir_graph *, const struct ir_term *, struct ir_reduction *);

#endif
