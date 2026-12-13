#ifndef __ELABORATION_GRAPH_RECURSION_H__
#define __ELABORATION_GRAPH_RECURSION_H__

#include "elaboration_graph.h"
#include "datatype_induction.h"

struct ir_graph_recursive_input {
	const struct ir_datatype_branch_field *field;
	const struct ir_term *motive, *arguments, *pending, *registry;
	const struct ir_binding *bindings;
	size_t binding_count;
	const struct ir_pi_parameter *remaining;
	size_t remaining_count;
	const struct ir_pi_parameter *witnesses;
	size_t witness_count;
};
/* Witness-only dependencies share a typed telescope and the existing staged
 * registry. They never become public graph constructor parameters. */
struct graph_scope;
int ir_elaboration_graph_hypotheses(struct ir_elaboration_graph *, const struct ir_term *, struct graph_scope *);
const struct ir_term *ir_elaboration_graph_refine_hypotheses(struct ir_elaboration_graph *, const struct ir_term *,
	size_t, const struct ir_binding *);
/* Propose native IH code as a selected self-call and an IH proof observation.
 * Only code goes under beta. The native witness must check the exact equation;
 * this operation grants no recursive computation or proof rule. */
const struct ir_term *ir_elaboration_graph_recursive_value(struct ir_elaboration_graph *,
	const struct ir_graph_recursive_input *);

/* Inspect paired typed field/IH slots once. Canonicalize their keys, find
 * live IHs with Core's batch dependency closure and omit only unused slots. */
const struct ir_term *ir_elaboration_graph_branch_code(struct ir_elaboration_graph *,
	const struct ir_datatype_branch_description *, const struct ir_term *, unsigned char *used);

int ir_elaboration_graph_recursion_reduce(struct ir_elaboration_graph *, struct ir_graph *,
	const struct ir_term *, struct ir_reduction *);

#endif
