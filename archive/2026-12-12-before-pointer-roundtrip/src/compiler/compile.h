#ifndef __COMPILE_H__
#define __COMPILE_H__

#include "elaboration.h"
#include "module.h"
#include "checkpoint.h"
#include "freshness.h"

/* A module is an earlier computation over the same IR and verifier. This
 * composition and adapters outlive every registered computation/handle. */
struct ir_compiler {
	struct ir_elaboration *source;
	struct ir_scalars *scalars;
	struct ir_freshness freshness;
	const struct ir_term *proof, *statement, *entry, *retained, *next, *synth, *admit;
	const struct ir_term *output_row, *result, *policy;
};
int ir_compiler_init(struct ir_compiler *, struct ir_elaboration *, struct ir_scalars *, size_t, const struct ir_rule *);
/* Select the source profile before any checkpoint/verification handle exists. */
int ir_compiler_profile(struct ir_compiler *, struct ir_checkpoints *);
const struct ir_term *ir_compile_request(struct ir_compiler *, const struct ir_module *, struct ir_diagnostic *);
/* Descriptive decoder: callers obtain the sequent from a completed fresh
 * handle. No trust is granted by supplied records; failure preserves output. */
int ir_compile_output(struct ir_compiler *, const struct ir_sequent *,
	const struct ir_source_view *, struct ir_module *, struct ir_diagnostic *);
/* Blocking convenience client of the same module computation. */
int ir_compile_module(struct ir_compiler *, const struct ir_module *, struct ir_module *, struct ir_diagnostic *);

#endif
