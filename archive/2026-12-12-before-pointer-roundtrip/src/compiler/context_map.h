#ifndef A_PROGRAM_IR_REWRITE_CONTEXT_MAP_H
#define A_PROGRAM_IR_REWRITE_CONTEXT_MAP_H

#include "conversion.h"

/* Typed contextual substitution above Core. Formal source keys are bound in
 * the classifier's Lambda telescope; mapped values remain free graph operands.
 * Descriptive views/substitution grant no trust without fresh certificate admission. */
struct ir_context_maps {
	struct ir_verifier *verifier;
	struct ir_conversion *conversion;
	const struct ir_term *classifier, *empty, *push;
	const struct ir_term *proof_empty, *proof_identity, *proof_extend, *proof_substitute;
};
int ir_context_maps_init(struct ir_context_maps *, struct ir_verifier *, struct ir_conversion *);
int ir_context_map_view(const struct ir_context_maps *, const struct ir_sequent *, const struct ir_term **source_telescope);
const struct ir_term *ir_context_abstract(struct ir_verifier *, const struct ir_term *context);
const struct ir_term *ir_context_abstract_term(struct ir_verifier *, const struct ir_term *context, const struct ir_term *body);
const struct ir_term *ir_context_map_substitute(struct ir_context_maps *, const struct ir_sequent *map,
	const struct ir_term *source_context, const struct ir_term *term);

#endif
