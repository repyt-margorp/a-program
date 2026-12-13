#ifndef __REWRITE_H__
#define __REWRITE_H__

#include "hott_verify.h"
#include "inferred.h"
#include "scalar.h"

/* Native typed rewriting uses the existing proof DAG, fixed conversion and
 * HOTT confirmation. Publication records establish no new logical axiom. */
struct ir_rewriter {
	struct ir_inferred *inferred;
	struct ir_hott_verifier *hott;
	struct ir_scalars *scalars;
	const struct ir_term *proof, *result, *classifier;
};
int ir_rewriter_init(struct ir_rewriter *, struct ir_inferred *, struct ir_hott_verifier *, struct ir_scalars *);
const struct ir_term *ir_rewrite_request(struct ir_rewriter *, const struct ir_term *source_certificate,
	const struct ir_term *type_certificate, const struct ir_term *optional_witness_certificate,
	const char *root_name, const char *type_name);
/* Descriptive only; the caller must freshly admit the enclosing result. */
int ir_rewrite_view(struct ir_rewriter *, const struct ir_sequent *,
	const struct ir_term **original, const struct ir_term **reduced, const struct ir_term **confirmation);
/* Reconstruct an ordinary native certificate for a completed record; this
 * grants no authority until its descriptor claim is freshly checked. */
const struct ir_term *ir_rewrite_evidence(struct ir_rewriter *, const struct ir_sequent *);
int ir_rewrite_selectors(struct ir_rewriter *, const struct ir_sequent *,
	const char **root_name, const char **type_name);

#endif
