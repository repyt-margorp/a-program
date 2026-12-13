#ifndef __ELABORATION_GRAPH_H__
#define __ELABORATION_GRAPH_H__

#include "elaboration_datatype.h"

/* Graph construction is ordinary staged elaboration. A completed description
 * contains proposed function/schema/witness descriptors, never an admission
 * receipt. The caller owns the persistent nominal request origin; equal-shaped
 * functions or proof certificates do not choose that identity. */
struct ir_elaboration_graph {
	struct ir_elaboration_datatype *datatype;
	const struct ir_term *start, *ready, *formed, *plan, *planned, *scan, *applied, *code;
	const struct ir_term *prepare, *helper, *callee, *named_call, *trace_join, *partial, *partial_ready, *case_context, *resume_context, *recursive_callee, *recursive_call, *recursive_bind, *recursive_bound, *hypothesis;
	const struct ir_term *observation, *observed, *probe_phase, *probe_ready;
	const struct ir_term *split, *join, *built, *node, *rows, *finish, *result, *syntax, *project, *opaque_origin;
};
int ir_elaboration_graph_init(struct ir_elaboration_graph *, struct ir_elaboration_datatype *);
/* Plan typed Pi/Lambda leaves, dependent cases, ordered total/pure calls and
 * native structural recursion. Unsupported refinements remain open obligations;
 * no transparent-function eta fallback replaces their actual branches. */
const struct ir_term *ir_elaboration_graph_request(struct ir_elaboration_graph *,
	const struct ir_term *context, const struct ir_term *environment,
	const struct ir_term *origin, const struct ir_term *function);
int ir_elaboration_graph_view(const struct ir_elaboration_graph *, const struct ir_term *,
	const struct ir_term **function, const struct ir_term **schema, const struct ir_term **witness);
const struct ir_term *ir_elaboration_graph_registry(const struct ir_elaboration_graph *, const struct ir_term *);
struct ir_rule ir_elaboration_graph_rule(struct ir_elaboration_graph *);

#endif
