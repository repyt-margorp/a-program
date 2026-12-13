#ifndef A_PROGRAM_IR_REWRITE_ELABORATION_CBPV_H
#define A_PROGRAM_IR_REWRITE_ELABORATION_CBPV_H

#include "elaboration.h"
#include "cbpv_verify.h"
#include "pi_verify.h"
#include "cbpv_hott.h"

struct ir_elaboration_cbpv {
	struct ir_elaboration *source;
	struct ir_cbpv_verifier *cbpv;
	struct ir_pi_verifier *pi;
	struct ir_cbpv_hott *actions;
	const struct ir_term *unary, *binary, *f_type, *action_f, *action_return, *action_extract;
	const struct ir_term *action_u, *action_thunk, *action_force;
	const struct ir_term *assert_left, *assert_right, *assert_expected;
	const struct ir_term *source_quote, *quote_ready, *source_let;
	const struct ir_term *let_value, *let_ready, *let_domain, *let_body;
	const struct ir_term *let_hint_body, *let_hint_closed;
};
int ir_elaboration_cbpv_init(struct ir_elaboration_cbpv *, struct ir_elaboration *, struct ir_cbpv_verifier *, struct ir_pi_verifier *);
int ir_elaboration_cbpv_actions(struct ir_elaboration_cbpv *, struct ir_cbpv_hott *);
/* Descriptive callable phase step; strict TOTAL extraction only. The native
 * counterpart below checks the supplied descriptor through existing rules. */
int ir_elaboration_cbpv_function_view(struct ir_cbpv_verifier *, const struct ir_sequent *,
	const struct ir_term **operation, enum ir_judgement *kind, const struct ir_term **classifier);
int ir_elaboration_cbpv_function(struct ir_elaboration *, struct ir_cbpv_verifier *,
	const struct ir_term *descriptor, const struct ir_term **next);
const struct ir_term *ir_elaboration_cbpv_callable_type(struct ir_cbpv_verifier *, const struct ir_term *);
struct ir_rule ir_elaboration_cbpv_rule(struct ir_elaboration_cbpv *);

#endif
