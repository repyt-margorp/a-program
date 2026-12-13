#ifndef __CONSTRUCTOR_PATTERN_H__
#define __CONSTRUCTOR_PATTERN_H__

#include "datatype.h"

/* Conservative structural scheduling: 1 distinct constructors in the same
 * family, 0 unknown, -1 resource failure. This establishes no judgement. */
int ir_datatype_constructor_disjoint(struct ir_datatypes *, const struct ir_term *, const struct ir_term *);

#endif
