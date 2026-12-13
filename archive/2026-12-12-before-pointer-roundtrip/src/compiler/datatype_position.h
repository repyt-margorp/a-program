#ifndef A_PROGRAM_IR_REWRITE_DATATYPE_POSITION_H
#define A_PROGRAM_IR_REWRITE_DATATYPE_POSITION_H

#include "datatype_signature.h"

struct ir_datatype_position {
	struct ir_pi_parameter *binders;
	size_t count, capacity;
	const struct ir_term *indices, *value;
};

/* Describe a positive recursive value through self-free Pi domains and
 * TOTAL/empty U/F boundaries. With no output, only inspect shape. Otherwise
 * freshen function binders and construct the pointwise leaf value using Core
 * substitution and ordinary FORCE/application/EXTRACT. No evaluation or proof
 * acceptance occurs here. Return 1 valid, 0 unsupported, -1 resource failure. */
int ir_datatype_position_read(struct ir_datatypes *, struct ir_pi *, struct ir_cbpv *,
	const struct ir_object *self, const struct ir_term *signature,
	const struct ir_term *type, const struct ir_term *value,
	struct ir_datatype_position *output);
const struct ir_term *ir_datatype_position_abstract(struct ir_pi *,
	const struct ir_datatype_position *, const struct ir_term *body, int introduction);
void ir_datatype_position_destroy(struct ir_datatype_position *);

#endif
