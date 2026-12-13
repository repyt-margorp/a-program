#ifndef A_PROGRAM_IR_REWRITE_INFERRED_H
#define A_PROGRAM_IR_REWRITE_INFERRED_H

#include "verify.h"

/* Native root metadata is independent of the source processor. A descriptor
 * is descriptive; only fresh verification of its claim admits its contents. */
struct ir_inferred {
	struct ir_verifier *verifier;
	const struct ir_term *constructor, *detailed, *derivation, *binding;
};
struct ir_statement;
int ir_inferred_init(struct ir_inferred *, struct ir_verifier *);
const struct ir_term *ir_inferred_term(struct ir_inferred *, const struct ir_term *certificate, const struct ir_sequent *);
/* Optional descriptive lineage shares ordinary graph edges. Neither details
 * nor construction origins contribute proof authority to a native claim. */
const struct ir_term *ir_inferred_detailed(struct ir_inferred *, const struct ir_term *certificate,
	const struct ir_sequent *, const struct ir_term *details);
/* A typed certificate uses the same native operations, with exact inferred
 * descriptors in selected premise positions and native claims elsewhere.
 * The view checks its structural link
 * to the native certificate: 1 valid, 0 invalid/absent, -1 resource fault. */
const struct ir_term *ir_inferred_derivation(struct ir_inferred *, const struct ir_term *typed_certificate);
int ir_inferred_derivation_view(const struct ir_inferred *, const struct ir_term *descriptor,
	const struct ir_term **typed_certificate);
const struct ir_term *ir_inferred_binding(struct ir_inferred *, const struct ir_term *descriptor,
	const struct ir_term *origin);
int ir_inferred_binding_view(const struct ir_inferred *, const struct ir_term *descriptor,
	const struct ir_term **origin, const struct ir_term **original);
int ir_inferred_view(const struct ir_inferred *, const struct ir_term *, const struct ir_term **certificate, struct ir_sequent *);
const struct ir_term *ir_inferred_claim(struct ir_inferred *, const struct ir_term *);
/* Read only the judgement written in a native claim. This grants no evidence;
 * conditional consumers must retain the complete claim for fresh admission. */
int ir_inferred_claim_view(const struct ir_inferred *, const struct ir_term *, struct ir_sequent *);
/* Shared native obligation construction for module compilation/admission.
 * Expectations require term phase; assurances retain the descriptor's phase.
 * Returned certificates must be freshly checked; notation grants no trust. */
const struct ir_term *ir_inferred_obligation(struct ir_inferred *, const struct ir_statement *);
/* Fold one exportable native statement into a shared verification request. */
const struct ir_term *ir_inferred_require(struct ir_inferred *, const struct ir_statement *,
	const struct ir_term *continuation);

#endif
