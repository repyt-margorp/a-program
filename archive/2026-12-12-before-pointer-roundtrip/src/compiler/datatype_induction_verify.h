#ifndef __DATATYPE_INDUCTION_VERIFY_H__
#define __DATATYPE_INDUCTION_VERIFY_H__

#include "datatype_verify.h"
#include "datatype_induction.h"

struct ir_datatype_induction_verifier {
	struct ir_datatype_verifier *formation;
	struct ir_datatype_compute *compute;
	const struct ir_term *motive_class, *branch_class, *branches_class;
	const struct ir_term *motive, *branch, *empty, *push, *induction;
	const struct ir_term *uniform_induction;
	const struct ir_term *instance_type;
};
int ir_datatype_induction_verifier_init(struct ir_datatype_induction_verifier *,
	struct ir_datatype_verifier *, struct ir_datatype_compute *);
/* Descriptive views only. Native consumers require freshly checked premises. */
int ir_datatype_motive_view(const struct ir_datatype_induction_verifier *, const struct ir_sequent *,
	const struct ir_term **family, const struct ir_term **motive, const struct ir_term **bound);
int ir_datatype_branches_view(const struct ir_datatype_induction_verifier *, const struct ir_sequent *,
	const struct ir_term **frame, const struct ir_term **bound);

#endif
