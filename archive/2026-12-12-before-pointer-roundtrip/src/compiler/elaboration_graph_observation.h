#ifndef __ELABORATION_GRAPH_OBSERVATION_H__
#define __ELABORATION_GRAPH_OBSERVATION_H__

#include "elaboration_graph.h"
#include "store.h"

/* Descriptive projection only. Native operation provenance selects markers;
 * code normalization/application and all typing stay with existing owners. */
int ir_elaboration_graph_observe(struct ir_elaboration_graph *, const struct ir_term *descriptor,
	const struct ir_term *operation, size_t, const struct ir_sequent *, const struct ir_term *code,
	const struct ir_term **observation, const struct ir_term **record);
const struct ir_term *ir_elaboration_graph_probe_resolve(struct ir_elaboration_graph *,
	const struct ir_term *probe, const struct ir_term *registry);
int ir_elaboration_graph_probe_case(struct ir_elaboration_graph *, struct ir_table *,
	const struct ir_term *probe, const struct ir_term *arguments, const struct ir_term *fixed);

#endif
