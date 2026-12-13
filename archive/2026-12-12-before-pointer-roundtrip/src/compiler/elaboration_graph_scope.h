#ifndef __ELABORATION_GRAPH_SCOPE_H__
#define __ELABORATION_GRAPH_SCOPE_H__

#include "elaboration_graph.h"

/* Descriptive typed Pi/F views. Callers zero-initialize the scope and own its
 * parameter array. These operations establish no typing or proof authority. */
struct graph_scope {
	struct ir_pi_parameter *parameters;
	size_t count, capacity;
	const struct ir_term *result, *output;
};

int ir_elaboration_graph_function_view(struct ir_elaboration_graph *, const struct ir_term *,
	struct ir_sequent *, const struct ir_term **type);
int ir_elaboration_graph_scope_view(struct ir_elaboration_graph *, const struct ir_term *, struct graph_scope *);
/* Private callee records carry descriptive nested registries in the current
 * source profile; old native descriptors may omit that optional metadata. */
int ir_elaboration_graph_callee_view(struct ir_elaboration_graph *, const struct ir_term *,
	const struct ir_term **fields);
const struct ir_term *ir_elaboration_graph_registry_code(struct ir_elaboration_graph *, const struct ir_term *);
const struct ir_term *ir_elaboration_graph_registry_projection(struct ir_elaboration_graph *, const struct ir_term *, size_t);
const struct ir_term *ir_elaboration_graph_registry_probe_set(struct ir_elaboration_graph *, const struct ir_term *, const struct ir_term *);
const struct ir_term *ir_elaboration_graph_registry_partial(struct ir_elaboration_graph *,
	const struct ir_term *registry, const struct ir_term *arguments);
/* A partial Pi application exposes its original typed callable and ordered
 * native value-phase argument descriptors. Stops at F/EXTRACT; 1 found, 0 none, -1 fault. */
int ir_elaboration_graph_partial_view(struct ir_elaboration_graph *, const struct ir_term *,
	const struct ir_term **function, const struct ir_term **arguments);
const struct ir_term *ir_elaboration_graph_apply_parameters(struct ir_graph *, const struct ir_term *,
	size_t, const struct ir_pi_parameter *);

#endif
