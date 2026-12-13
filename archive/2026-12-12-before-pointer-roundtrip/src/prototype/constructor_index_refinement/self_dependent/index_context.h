#ifndef __INDEX_CONTEXT_H__
#define __INDEX_CONTEXT_H__

#include "elaboration_match.h"

/* A transient description of the original induction's index telescope and
 * discriminant. Returned ordinary terms still need complete native checking. */
struct ir_match_index_context {
	const struct ir_term *family;
	const struct ir_pi_parameter *indices;
	const struct ir_object *const *formals;
	size_t count, selected;
};

/* Non-indexed constructor patterns can choose a type-producing function over
 * the remaining indices and discriminant, instead of capturing that
 * discriminant under an unrelated constant-universe case motive. */
const struct ir_term *ir_elaboration_match_index_context_function(struct ir_elaboration_match *,
	const struct ir_term *family, const struct ir_term *domain, const struct ir_term *bound,
	const struct ir_term *selected, const struct ir_term *payload, size_t count,
	const struct ir_pi_parameter *parameters, const struct ir_term *dummy_type,
	const struct ir_match_index_context *);

#endif
