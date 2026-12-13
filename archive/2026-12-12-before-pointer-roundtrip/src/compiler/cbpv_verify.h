#ifndef A_PROGRAM_IR_REWRITE_CBPV_VERIFY_H
#define A_PROGRAM_IR_REWRITE_CBPV_VERIFY_H

#include "cbpv.h"
#include "pi.h"
#include "conversion.h"

struct ir_cbpv_verifier {
	struct ir_cbpv *cbpv;
	struct ir_pi *pi;
	struct ir_conversion *conversion;
	const struct ir_term *f, *u, *return_, *thunk, *force, *extract, *bind;
};
int ir_cbpv_verifier_init(struct ir_cbpv_verifier *, struct ir_verifier *, struct ir_cbpv *, struct ir_pi *, struct ir_conversion *);

#endif
