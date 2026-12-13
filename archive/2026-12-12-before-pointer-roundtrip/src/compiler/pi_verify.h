#ifndef A_PROGRAM_IR_REWRITE_PI_VERIFY_H
#define A_PROGRAM_IR_REWRITE_PI_VERIFY_H

#include "pi.h"
#include "conversion.h"

struct ir_pi_verifier {
	struct ir_pi *pi;
	struct ir_conversion *conversion;
	const struct ir_term *universe, *value_type, *type_value, *pi_type, *lambda, *application;
};
int ir_pi_verifier_init(struct ir_pi_verifier *, struct ir_verifier *, struct ir_pi *, struct ir_conversion *);

#endif
