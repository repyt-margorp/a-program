#ifndef __DATATYPE_INDUCTION_H__
#define __DATATYPE_INDUCTION_H__

#include "datatype_compute.h"
#include "datatype_position.h"

struct ir_datatype_branch_field {
	const struct ir_term *domain, *value, *ih_domain;
	const struct ir_object *binder, *ih_binder;
	struct ir_datatype_position position;
	int index;
};
/* Transient description shared by native induction and source proposals.
 * Initialize to zero and destroy on every outcome. No field grants evidence;
 * all persistent expressions and binders remain ordinary IR. */
struct ir_datatype_branch_description {
	struct ir_datatype_branch_field *fields;
	size_t count, capacity;
	const struct ir_term *result, *result_indices;
};
int ir_datatype_describe_branch(struct ir_datatype_compute *, const struct ir_term *family,
	const struct ir_term *label, const struct ir_term *motive, int case_only,
	struct ir_datatype_branch_description *);
void ir_datatype_branch_description_destroy(struct ir_datatype_branch_description *);
/* Bind paired source field/IH slots using this exact common description,
 * including omitted leading index fields. Discovery may retain untyped IH
 * placeholders; that mode returns untyped syntax, never a branch proof. */
int ir_datatype_branch_bind(struct ir_graph *, const struct ir_datatype_branch_description *,
	const struct ir_term *raw, int retain_untyped_ih, const struct ir_term **body);

/* Descriptive branch construction for positive indexed induction, including
 * pointwise function-recursive positions described by datatype_position.
 * A motive abstracts its complete index telescope, then its discriminant.
 * This builds terms,
 * not evidence; native rules must freshly check motive, branch and type.
 * Fresh field/IH keys use the graph's common creation trace. */
const struct ir_term *ir_datatype_branch_type(struct ir_datatype_compute *,
	const struct ir_term *family, const struct ir_term *label, const struct ir_term *motive);
const struct ir_term *ir_datatype_motive_instance(struct ir_datatypes *, const struct ir_term *motive,
	const struct ir_term *indices, const struct ir_term *value);
/* Lift a discriminant-only constant candidate over unused index binders.
 * Descriptive only; native motive checking establishes its validity. */
const struct ir_term *ir_datatype_motive_lift(struct ir_datatypes *, const struct ir_term *family,
	const struct ir_term *unary_motive);
/* Propose a motive by abstracting a branch classifier over its constructor
 * value and result indices. Arguments are the checked branch's field keys.
 * This describes a candidate; all motive and branch evidence is still required. */
const struct ir_term *ir_datatype_branch_preimage(struct ir_datatype_compute *,
	const struct ir_term *family, const struct ir_term *label,
	const struct ir_term *arguments, const struct ir_term *classifier);
int ir_datatype_branch_arity(struct ir_datatype_compute *, const struct ir_term *family,
	const struct ir_term *label, size_t *count);
/* Eligibility of a field-only motive-inference candidate; 0 needs an IH. */
int ir_datatype_branch_nonrecursive(struct ir_datatype_compute *, const struct ir_term *family,
	const struct ir_term *label);
/* Annotate paired field/IH Lambda templates through the same description.
 * A NULL motive is allowed only for nonrecursive candidate branches.
 * Return 1 with a term, 0 when a recursive branch needs its motive, or -1
 * for malformed/unsupported/allocation failure. This grants no evidence. */
int ir_datatype_branch_lambda(struct ir_datatype_compute *, const struct ir_term *family,
	const struct ir_term *label, const struct ir_term *motive, const struct ir_term *raw,
	const struct ir_term **result);
/* Use a freshly formed branch type to annotate the same template. Only
 * computed domains change; the authored body is substituted, not normalized. */
int ir_datatype_branch_lambda_typed(struct ir_datatype_compute *, const struct ir_term *family,
	const struct ir_term *label, const struct ir_term *motive, const struct ir_term *type,
	const struct ir_term *raw, const struct ir_term **result);
/* The same field description without IH assumptions. A template using any
 * IH slot rejects, including a recursive field's slot. No evidence is given. */
int ir_datatype_case_lambda(struct ir_datatype_compute *, const struct ir_term *family,
	const struct ir_term *label, const struct ir_term *raw, const struct ir_term **result);
int ir_datatype_case_lambda_typed(struct ir_datatype_compute *, const struct ir_term *family,
	const struct ir_term *label, const struct ir_term *type, const struct ir_term *raw,
	const struct ir_term **result);
/* A typed branch applying a separately checked function to ordinary fields;
 * recursive IH binders remain present but unused. Construction is descriptive. */
const struct ir_term *ir_datatype_branch_apply(struct ir_datatype_compute *, const struct ir_term *family,
	const struct ir_term *label, const struct ir_term *motive, const struct ir_term *callee);
/* Diagonal relational constructor candidate through the same field/IH
 * description. Ordinary witnesses are Act(field); recursive witnesses observe
 * the existing IH and require its computation to be TOTAL/empty. No typing or
 * relation-to-HOTT coercion is established by constructing this branch. */
const struct ir_term *ir_datatype_branch_diagonal(struct ir_datatype_compute *, const struct ir_term *family,
	const struct ir_term *label, const struct ir_term *motive, const struct ir_term *relation);
const struct ir_term *ir_datatype_branch_diagonal_elimination(struct ir_datatype_compute *, const struct ir_term *family,
	const struct ir_term *label, const struct ir_term *motive, const struct ir_term *callee);
const struct ir_term *ir_datatype_induction(struct ir_datatypes *, const struct ir_term *family,
	const struct ir_term *motive, const struct ir_term *branches, const struct ir_term *scrutinee);
/* A local part of the datatype pure owner's common-driver callback. */
int ir_datatype_induction_reduce(struct ir_datatype_compute *, struct ir_graph *,
	const struct ir_term *, struct ir_reduction *);

#endif
