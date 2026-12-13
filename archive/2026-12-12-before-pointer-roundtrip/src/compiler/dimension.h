#ifndef A_PROGRAM_IR_REWRITE_DIMENSION_H
#define A_PROGRAM_IR_REWRITE_DIMENSION_H

#include "language.h"
#include "compute.h"

/* Coordinates 0/1 are endpoints, 2+i is source axis i. Axes cannot repeat.
 * An m -> n map contains n coordinates drawn from an m-dimensional source.
 * Geometry is ordinary owned data, never a typed equality/symmetry witness. */
struct ir_dimension { size_t source, target; size_t coordinates[]; };
struct ir_dimensions { struct ir_language *language; const struct ir_term *compose, *inverse; };
int ir_dimensions_init(struct ir_dimensions *, struct ir_language *);
const struct ir_term *ir_dimension_map(struct ir_dimensions *, size_t source,
	size_t target, const size_t *coordinates);
const struct ir_dimension *ir_dimension_view(const struct ir_term *);
const struct ir_term *ir_dimension_identity(struct ir_dimensions *, size_t);
const struct ir_term *ir_dimension_compose(struct ir_dimensions *, const struct ir_term *outer,
	const struct ir_term *inner);
const struct ir_term *ir_dimension_inverse(struct ir_dimensions *, const struct ir_term *);
struct ir_rule ir_dimension_rule(struct ir_dimensions *);

#endif
