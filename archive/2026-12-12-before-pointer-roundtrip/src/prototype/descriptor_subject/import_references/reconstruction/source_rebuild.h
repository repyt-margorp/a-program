#ifndef __SOURCE_REBUILD_H__
#define __SOURCE_REBUILD_H__

#include "module.h"

struct ir_compiler;

/* Reparse retained ordinary syntax using the existing parser and exact nominal
 * seeds. Typed legacy imports become lexical references. No proof is admitted. */
int ir_module_source_read(struct ir_module *, const struct ir_source_view *,
	size_t, const struct ir_module *const *, struct ir_diagnostic *);
/* Reconstruct fresh source work, preserving required rows from the old task.
 * The returned task checks retained evidence through the ordinary verifier. */
const struct ir_term *ir_compile_source_restart(struct ir_compiler *,
	const struct ir_term *, const struct ir_source_view *, struct ir_module *,
	struct ir_diagnostic *);

#endif
