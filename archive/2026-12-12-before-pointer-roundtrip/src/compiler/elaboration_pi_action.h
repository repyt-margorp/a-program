#ifndef __ELABORATION_PI_ACTION_H__
#define __ELABORATION_PI_ACTION_H__

#include "elaboration_pi.h"
#include "pi_family.h"

/* Certificate planning only; native admission remains in semantic owners. */
struct ir_elaboration_pi_action {
	struct ir_elaboration_pi *pi;
	struct ir_pi_families *families;
	const struct ir_term *frame, *pi_finish, *lambda_finish;
	const struct ir_term *application, *apply, *witness;
};
int ir_elaboration_pi_action_init(struct ir_elaboration_pi_action *, struct ir_elaboration_pi *, struct ir_pi_families *);
int ir_elaboration_pi_act(void *, struct ir_elaboration *, const struct ir_elaboration_input *,
	const struct ir_term *operand, const struct ir_term *type, const struct ir_term *boundary, const struct ir_term **);
struct ir_rule ir_elaboration_pi_action_rule(struct ir_elaboration_pi_action *);

#endif
