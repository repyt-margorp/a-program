#ifndef __NATURAL_H__
#define __NATURAL_H__

#include <stddef.h>
#include <stdint.h>

struct ir_graph;
/* Canonical unsigned decimal, with zero written as one digit. A view borrows
 * its bytes; copy/successor/from_u64 own immutable bytes in the graph. This is
 * inert scalar data above Core, not a term, type or proof of a judgement. */
struct ir_natural {
	const char *digits;
	size_t length;
};
/* Reject signs, empty text, leading zeroes and non-digits; preserve output. */
int ir_natural_read(const char *, size_t, struct ir_natural *);
/* These operations consume a canonical value obtained by the constructors.
 * Comparison returns -1/0/1. Maximum borrows one input; it allocates nothing.
 * Owned constructors return NULL on allocation failure without mutating input. */
int ir_natural_compare(const struct ir_natural *, const struct ir_natural *);
const struct ir_natural *ir_natural_max(const struct ir_natural *, const struct ir_natural *);
const struct ir_natural *ir_natural_copy(struct ir_graph *, const struct ir_natural *);
const struct ir_natural *ir_natural_successor(struct ir_graph *, const struct ir_natural *);
const struct ir_natural *ir_natural_from_u64(struct ir_graph *, uint64_t);
/* Operational word conversion is checked; overflow preserves output. */
int ir_natural_to_u64(const struct ir_natural *, uint64_t *);

#endif
