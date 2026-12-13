#ifndef __INDEX_DEFAULT_H__
#define __INDEX_DEFAULT_H__

#include "elaboration_match.h"

/* Propose the same typed identity used by index motive discovery. The returned
 * term and its type still require ordinary native formation and checking. */
const struct ir_term *ir_elaboration_match_index_default(struct ir_elaboration_match *,
	const struct ir_term *domain, size_t count, const struct ir_pi_parameter *,
	const struct ir_term **type);

#endif
