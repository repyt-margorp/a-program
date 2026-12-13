#ifndef A_PROGRAM_IR_REWRITE_ELABORATION_HOTT_H
#define A_PROGRAM_IR_REWRITE_ELABORATION_HOTT_H

#include "elaboration.h"
#include "hott_boundary.h"

struct ir_elaboration_hott {
	struct ir_elaboration *source;
	struct ir_hott_verifier *hott;
	struct ir_hott_boundaries *boundaries;
	const struct ir_term *act_operand, *family, *application, *field, *equal, *identity;
	const struct ir_term *type_begin, *type_apply, *type_conclude, *type_finish;
};
int ir_elaboration_hott_init(struct ir_elaboration_hott *, struct ir_elaboration *, struct ir_hott_boundaries *);
struct ir_rule ir_elaboration_hott_rule(struct ir_elaboration_hott *);

#endif
