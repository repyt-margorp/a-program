#ifndef __OBSERVED_HINT_H__
#define __OBSERVED_HINT_H__

#include "elaboration_match.h"

/* Retain the descriptive typed scrutinee while proposing a branch motive.
 * Constructor-field matches confer no equality or admission authority. */
const struct ir_term *ir_elaboration_match_hint_observed(struct ir_elaboration_match *,
	const struct ir_term *context, const struct ir_term *environment, const struct ir_term *family,
	const struct ir_term *label, const struct ir_term *raw, const struct ir_term *continuation,
	const struct ir_term *observation);

#endif
