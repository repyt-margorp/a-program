#ifndef __ELABORATION_INDUCTION_H__
#define __ELABORATION_INDUCTION_H__

#include "elaboration_datatype.h"
#include "datatype_induction_verify.h"

/* Borrowed adjunct to the datatype source owner; all pending state is IR. */
struct ir_elaboration_induction {
	struct ir_elaboration_datatype *datatype;
	struct ir_datatype_induction_verifier *rules;
	const struct ir_term *rows, *domain, *frame, *branches, *scrutinee;
	const struct ir_term *indices, *index, *body, *branch_body;
};
int ir_elaboration_induction_init(struct ir_elaboration_induction *,
	struct ir_elaboration_datatype *, struct ir_datatype_induction_verifier *);
int ir_elaboration_induction_synthesize(struct ir_elaboration_induction *,
	const struct ir_elaboration_input *, const struct ir_term **);
int ir_elaboration_induction_reduce(struct ir_elaboration_induction *, struct ir_graph *,
	const struct ir_term *, struct ir_reduction *);

#endif
