#ifndef __PATTERN_H__
#define __PATTERN_H__

#include "core.h"

/* One-way structural proposal, not conversion or a typing judgement. Holes
 * are designated free binder objects; bindings has one nullable value per
 * hole, in the same order. Existing values constrain repeated occurrences.
 * Reject escaping bound keys and cyclic/remaining-hole solutions. Failure may
 * modify bindings; a caller must discard that candidate. Return 1/0/-1. */
int ir_pattern_match(struct ir_graph *, const struct ir_term *pattern, const struct ir_term *actual,
	size_t count, const struct ir_object *const *holes, struct ir_binding *bindings);

#endif
