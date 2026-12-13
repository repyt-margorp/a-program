#ifndef __ELABORATION_GRAPH_PLAN_H__
#define __ELABORATION_GRAPH_PLAN_H__

#include "elaboration_graph.h"

/* Descriptive staged planning. All persistent scopes, rows and witness
 * templates are ordinary terms; none of these operations admits a proof. */
const struct ir_term *ir_elaboration_graph_plan_request(struct ir_elaboration_graph *,
	const struct ir_term *context, const struct ir_term *environment,
	const struct ir_term *origin, const struct ir_term *function);
const struct ir_term *ir_elaboration_graph_plan_environment(struct ir_elaboration_graph *,
	const struct ir_term *environment, const struct ir_term *plan);
int ir_elaboration_graph_plan_complete(const struct ir_elaboration_graph *, const struct ir_term *);
const struct ir_term *ir_elaboration_graph_declaration(struct ir_elaboration_graph *,
	const struct ir_term *context, const struct ir_term *origin,
	const struct ir_term *function, const struct ir_term *plan);
int ir_elaboration_graph_witness(struct ir_elaboration_graph *, const struct ir_term *function,
	const struct ir_term *plan, const struct ir_term *family,
	const struct ir_term **witness, const struct ir_term **type);
int ir_elaboration_graph_plan_reduce(struct ir_elaboration_graph *, struct ir_graph *,
	const struct ir_term *, struct ir_reduction *);

#endif
