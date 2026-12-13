#ifndef __DATATYPE_COMPUTE_H__
#define __DATATYPE_COMPUTE_H__

#include "datatype.h"
#include "pi.h"
#include "cbpv.h"

/* Borrowed owner state; pure description computation establishes no evidence. */
struct ir_datatype_compute {
	struct ir_datatypes *data;
	struct ir_pi *pi;
	struct ir_cbpv *cbpv;
};
int ir_datatype_compute_init(struct ir_datatype_compute *, struct ir_datatypes *, struct ir_pi *, struct ir_cbpv *);
struct ir_rule ir_datatype_compute_rule(struct ir_datatype_compute *);
/* Describe the longest uniform leading constructor/index prefix, bounded by
 * limit. No type judgement is established. 1 success, -1 malformed, -2 resource failure. */
int ir_datatype_uniform_prefix(struct ir_datatype_compute *,
	const struct ir_term *family, size_t limit, size_t *count);
/* Propose a constructor with uniform leading fields supplied by a namespace
 * code prefix. This grants no formation, index equality or typing evidence. */
const struct ir_term *ir_datatype_namespace_constructor(struct ir_datatype_compute *,
	const struct ir_term *family, const struct ir_term *label, const struct ir_term *prefix);
/* Uniform total/pure, nonrecursive case observation. Describes an IR rewrite;
 * native extraction/induction evidence remains required for typed use. */
int ir_datatype_observe(void *, struct ir_graph *, const struct ir_term *, const struct ir_term **);
/* Expand a value observer to its ordinary induction/extraction representative.
 * Descriptive only: consumers must derive and check that representative. */
const struct ir_term *ir_datatype_observation_expand(struct ir_datatype_compute *, const struct ir_term *);
/* Descriptive lookup by constructor metadata name: 1 found, 0 absent,
 * -1 malformed/ambiguous. Neither lookup nor a row view is type evidence. */
int ir_datatype_schema_lookup(const struct ir_datatypes *, const struct ir_term *schemas,
	const struct ir_term *label, const struct ir_object **self, const struct ir_term **body);
/* Describe a saturated native constructor application as a value, preserving
 * every field argument. 1 candidate, 0 other shape/arity, -1 resource fault.
 * This performs no evaluation or typing; consumers retain native evidence. */
int ir_datatype_constructed(struct ir_datatype_compute *, const struct ir_term *, const struct ir_term **value);
int ir_datatype_branch_lookup(const struct ir_datatypes *, const struct ir_term *branches,
	const struct ir_term *label, const struct ir_term **body);

#endif
