#ifndef __HOTT_BOUNDARY_H__
#define __HOTT_BOUNDARY_H__

#include "context_map.h"
#include "hott_verify.h"

struct ir_hott_boundaries {
	struct ir_hott_verifier *hott;
	struct ir_context_maps *maps;
	const struct ir_term *classifier;
	const struct ir_term *proof_empty, *proof_extend, *proof_left, *proof_right, *proof_scope, *proof_witness;
};
/* Views are descriptive. Source formals are bound; all endpoint/center values
 * are explicit free operands, admitted only through fresh certificates. */
struct ir_hott_boundary_view {
	const struct ir_term *source, *environment;
	struct ir_sequent maps[2];
};
int ir_hott_boundaries_init(struct ir_hott_boundaries *, struct ir_hott_verifier *, struct ir_context_maps *);
int ir_hott_boundary_view(struct ir_hott_boundaries *, const struct ir_sequent *, struct ir_hott_boundary_view *);
/* Match formal source telescopes only; these helpers grant no verification. */
int ir_hott_boundary_match(struct ir_hott_boundaries *, const struct ir_term *source_context,
	const struct ir_sequent *boundary, struct ir_hott_boundary_view *);
const struct ir_term *ir_hott_boundary_action(struct ir_hott_boundaries *, const struct ir_hott_boundary_view *,
	const struct ir_term *source_context, const struct ir_term *term);
/* Compose prescribed-family and endpoint conversion guards. Callers supply
 * freshly checked premises; the returned request grants no authority. */
const struct ir_term *ir_hott_boundary_guard_family(struct ir_hott_boundaries *, const struct ir_hott_boundary_view *,
	const struct ir_term *source_context, const struct ir_term *type, const struct ir_sequent *family,
	enum ir_judgement phase, const struct ir_term *request);

#endif
