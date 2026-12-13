#ifndef __PI_FAMILY_H__
#define __PI_FAMILY_H__

#include "hott_boundary.h"

/* Chosen computational families and prescribed scoped computation-Pi action. */
struct ir_pi_families {
	struct ir_pi *pi;
	struct ir_hott_verifier *hott;
	struct ir_hott_boundaries *boundaries;
	const struct ir_term *family, *proof, *scoped, *lambda;
};
int ir_pi_families_init(struct ir_pi_families *, struct ir_pi *);
int ir_pi_families_verify_init(struct ir_pi_families *, struct ir_hott_boundaries *);
struct ir_rule ir_pi_family_rule(struct ir_pi_families *);

#endif
