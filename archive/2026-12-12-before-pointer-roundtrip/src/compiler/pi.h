#ifndef A_PROGRAM_IR_REWRITE_PI_H
#define A_PROGRAM_IR_REWRITE_PI_H

#include "language.h"
#include "compute.h"
#include "natural.h"
#include <stdint.h>

struct ir_pi {
	struct ir_language *language;
	const struct ir_term *pi, *lambda;
};
struct ir_hott;
struct ir_pi_parameter {
	const struct ir_term *domain;
	const struct ir_object *binder;
};
/* These operations construct/inspect inert owner syntax. Checking is separate.
 * Domains are ordinary edges, so Core substitution reaches dependent domains. */
int ir_pi_init(struct ir_pi *, struct ir_language *);
const struct ir_term *ir_universe(struct ir_pi *, const char *canonical_level);
int ir_universe_level(const struct ir_term *, const struct ir_natural **);
const struct ir_term *ir_universe_successor(struct ir_pi *, const struct ir_term *);
const struct ir_term *ir_universe_max(struct ir_pi *, const struct ir_term *, const struct ir_term *);
const struct ir_term *ir_pi_type(struct ir_pi *, const struct ir_term *domain,
	const struct ir_object *binder, const struct ir_term *codomain);
const struct ir_term *ir_typed_lambda(struct ir_pi *, const struct ir_term *domain,
	const struct ir_object *binder, const struct ir_term *body);
const struct ir_term *ir_pi_parameters(struct ir_pi *, int introduction, size_t count,
	const struct ir_pi_parameter *, const struct ir_term *body);
int ir_pi_view(const struct ir_pi *, const struct ir_term *, const struct ir_term **domain,
	const struct ir_object **binder, const struct ir_term **codomain);
int ir_typed_lambda_view(const struct ir_pi *, const struct ir_term *, const struct ir_term **domain,
	const struct ir_object **binder, const struct ir_term **body);
/* Fully applied annotated lambdas expose ordinary Core beta. This computes
 * descriptions only; callers must preserve/check original annotations. */
struct ir_rule ir_pi_rule(struct ir_pi *);
/* Descriptive telescope construction; no typing or separate substitution. */
const struct ir_term *ir_pi_telescope(struct ir_pi *, int introduction, size_t count,
	const struct ir_term *const *domains, const struct ir_object *const *binders, const struct ir_term *body);
int ir_pi_actions(struct ir_pi *, struct ir_hott *);

#endif
