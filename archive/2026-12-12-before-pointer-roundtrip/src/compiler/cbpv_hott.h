#ifndef __CBPV_HOTT_H__
#define __CBPV_HOTT_H__

#include "cbpv_verify.h"
#include "hott_boundary.h"

/* CBPV-owned preservation rules over checked HOTT boundaries. */
struct ir_cbpv_hott {
	struct ir_cbpv_verifier *cbpv;
	struct ir_hott_boundaries *boundaries;
	const struct ir_term *f, *return_;
	const struct ir_term *returning, *quoted, *u, *thunk, *fields[4];
};
int ir_cbpv_hott_init(struct ir_cbpv_hott *, struct ir_cbpv_verifier *, struct ir_hott_boundaries *);

#endif
