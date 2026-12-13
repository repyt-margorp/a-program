#ifndef __ELABORATION_DECLARATION_H__
#define __ELABORATION_DECLARATION_H__

#include "elaboration_datatype.h"

/* Candidate self-code kinds and checked schema bodies determine a fiber
 * bound. Every retained row/capture/code still needs native evidence. */
struct ir_elaboration_declaration {
	struct ir_elaboration_datatype *datatype;
	const struct ir_term *start, *ready, *scan, *body, *member, *member_head, *captures;
};
int ir_elaboration_declaration_init(struct ir_elaboration_declaration *, struct ir_elaboration_datatype *);
int ir_elaboration_declaration_synthesize(struct ir_elaboration_declaration *,
	const struct ir_elaboration_input *, const struct ir_term **);
int ir_elaboration_declaration_reduce(struct ir_elaboration_declaration *, struct ir_graph *,
	const struct ir_term *, struct ir_reduction *);

#endif
