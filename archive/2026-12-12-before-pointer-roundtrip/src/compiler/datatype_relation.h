#ifndef __DATATYPE_RELATION_H__
#define __DATATYPE_RELATION_H__

#include "datatype_compute.h"

struct ir_action_scope;

int ir_datatype_relation_init(struct ir_datatype_compute *);
/* Finite ordinary indexed relation description for one fixed family. Its
 * signature retains left/right/selected-witness index triples and two values;
 * recursive witness fields refer directly to the new schema self code.
 * Ordinary domains and result indices depending on earlier recursive fields
 * are unsupported. NULL means malformed/unsupported/allocation failure.
 * This grants no formation, Equality instance, transport or elimination law:
 * every resulting signature/schema must be checked by the native rules. */
const struct ir_term *ir_datatype_relation(struct ir_datatype_compute *, const struct ir_term *family);
/* Ordinary relation across captured source variables in the supplied scope.
 * Endpoint codes and used selected capture triples remain explicit values in
 * its nominal description, including phantom captures. Construction grants no
 * typed action or Equality coercion; check every resulting schema normally. */
const struct ir_term *ir_datatype_relation_description_scoped(struct ir_datatype_compute *, const struct ir_action_scope *);
/* Recognize a canonical schema recipe with its original declaration. Native
 * recipe admission checks its complete expansion; inspecting this descriptive
 * operand itself grants no judgement. Return 1/0/-1 for match/absence/fault. */
int ir_datatype_relation_origin(struct ir_datatype_compute *, const struct ir_term *relation,
	const struct ir_term **family);
const struct ir_term *ir_datatype_relation_arguments(struct ir_datatype_compute *, const struct ir_action_scope *,
	const struct ir_term *indices, const struct ir_term *left, const struct ir_term *right);
/* Canonical index triples followed by the same value twice. Descriptive only;
 * the result is an ordinary relational fiber, not a HOTT Equality coercion. */
const struct ir_term *ir_datatype_relation_diagonal(struct ir_datatype_compute *, const struct ir_term *relation,
	const struct ir_term *indices, const struct ir_term *value);
/* Ordinary IR function over the original index telescope and its value. Its
 * existing datatype induction produces a TOTAL/empty diagonal relation proof.
 * Construction itself grants no typing; native motive/branch checking must
 * establish the function and every demanded IH extraction. */
const struct ir_term *ir_datatype_relation_reflexivity(struct ir_datatype_compute *,
	const struct ir_term *family, const struct ir_term *relation);
/* Fused canonical elimination. User-motive recursive IHs remain quoted; this
 * constructs ordinary original-family induction and performs no checking. */
const struct ir_term *ir_datatype_relation_eliminate(struct ir_datatype_compute *, const struct ir_term *family,
	const struct ir_term *motive, const struct ir_term *branches, const struct ir_term *value);

#endif
