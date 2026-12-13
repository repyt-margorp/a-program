#ifndef __ELABORATION_GRAPH_EXPRESSION_H__
#define __ELABORATION_GRAPH_EXPRESSION_H__

#include "elaboration_graph.h"

struct ir_graph_expression_input {
	const struct ir_term *type, *arguments, *self, *body, *registry, *label, *next, *counter;
};
/* One occurrence cursor constructs a proposed row and typed witness closure.
 * Structural shapes share a local memo; calls retain occurrence order. No
 * selected computation is evaluated and all resulting claims need admission. */
const struct ir_term *ir_elaboration_graph_expression(struct ir_elaboration_graph *,
	const struct ir_graph_expression_input *);

#endif
