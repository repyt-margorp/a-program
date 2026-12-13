#ifndef __ELABORATOR_H__
#define __ELABORATOR_H__

#include "runtime.h"
#include "elaboration_pi.h"
#include "elaboration_cbpv.h"
#include "elaboration_hott.h"
#include "elaboration_pi_action.h"
#include "elaboration_datatype.h"
#include "elaboration_induction.h"
#include "elaboration_declaration.h"
#include "elaboration_match.h"
#include "elaboration_application.h"
#include "elaboration_graph.h"

/* Shared expression/action planning over IR; no parser or module compiler.
 * Registered state must outlive its verifier's use; destroy at teardown. */
struct ir_elaborator {
	struct ir_elaboration core;
	struct ir_elaboration_pi pi;
	struct ir_elaboration_cbpv cbpv;
	struct ir_elaboration_hott hott;
	struct ir_elaboration_pi_action pi_action;
	struct ir_elaboration_datatype data;
	struct ir_elaboration_induction induction;
	struct ir_elaboration_declaration declaration;
	struct ir_elaboration_match match;
	struct ir_elaboration_application application;
	struct ir_elaboration_graph graph;
};
int ir_elaborator_init(struct ir_elaborator *, struct ir_runtime *);
void ir_elaborator_destroy(struct ir_elaborator *);

#endif
