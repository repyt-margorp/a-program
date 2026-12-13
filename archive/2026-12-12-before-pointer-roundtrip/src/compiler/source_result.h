#ifndef __SOURCE_RESULT_H__
#define __SOURCE_RESULT_H__

#include "rewrite.h"
#include "module.h"

/* Project retained authored items through native typed reduction facts.
 * Admission uses one ordinary native verification DAG. No source elaborator,
 * evaluator, new rule or persistent authority cache belongs to this owner.
 * Publication preserves the prior output on mismatch, rejection or failure. */
int ir_source_result_save(struct ir_rewriter *, const struct ir_module *,
	const char *path, struct ir_diagnostic *);

#endif
