#ifndef A_PROGRAM_IR_REWRITE_ELABORATION_PI_H
#define A_PROGRAM_IR_REWRITE_ELABORATION_PI_H

#include "elaboration.h"
#include "pi_verify.h"
#include "cbpv_verify.h"

struct ir_elaboration_pi_action;
struct ir_elaboration_application;
struct ir_elaboration_pi {
	struct ir_elaboration *source;
	struct ir_pi_verifier *pi;
	struct ir_cbpv_verifier *cbpv;
	struct ir_elaboration_pi_action *actions;
	struct ir_elaboration_application *recovery;
	const struct ir_term *lambda_domain, *lambda_body, *pi_domain, *pi_body, *application;
	const struct ir_term *abstract_domain, *application_phase;
	const struct ir_term *hint_lambda, *hint_lambda_body;
	const struct ir_term *check_domain;
};
int ir_elaboration_pi_init(struct ir_elaboration_pi *, struct ir_elaboration *, struct ir_pi_verifier *, struct ir_cbpv_verifier *);
struct ir_rule ir_elaboration_pi_rule(struct ir_elaboration_pi *);
int ir_elaboration_pi_hint(void *, struct ir_elaboration *, const struct ir_elaboration_input *, const struct ir_term **);
int ir_elaboration_pi_hint_apply(void *, struct ir_elaboration *, const struct ir_elaboration_input *,
	const struct ir_term *, const struct ir_term **);
int ir_elaboration_pi_hint_reduce(struct ir_elaboration_pi *, struct ir_graph *, const struct ir_term *, struct ir_reduction *);
/* Reuse an exact native Lambda premise context as descriptive planning input.
 * Returned requests still need fresh native checking; no displayed proof is trusted. */
int ir_elaboration_pi_scope(struct ir_elaboration *, struct ir_pi_verifier *,
	const struct ir_term *probe, const struct ir_object *binder,
	const struct ir_term **context, const struct ir_term **domain);
/* Recover an explicit Pi codomain claim as conditional data, retaining the
 * whole producer. Publication still checks its complete native certificate. */
int ir_elaboration_pi_codomain(struct ir_elaboration *, struct ir_pi_verifier *,
	const struct ir_term *expected, const struct ir_object *binder, const struct ir_term **);

#endif
