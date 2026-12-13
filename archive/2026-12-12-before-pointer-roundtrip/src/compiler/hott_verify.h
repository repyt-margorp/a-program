#ifndef A_PROGRAM_IR_REWRITE_HOTT_VERIFY_H
#define A_PROGRAM_IR_REWRITE_HOTT_VERIFY_H

#include "hott.h"
#include "pi.h"
#include "cbpv.h"
#include "conversion.h"

struct ir_cbpv_verifier;
/* A chosen family is a local contextual judgement, not an arbitrary binary
 * relation or a new Core constructor. Its descriptor retains both types and
 * the universe bound; computation bounds do not assert value inhabitance. */
struct ir_hott_verifier {
	struct ir_verifier *verifier;
	struct ir_hott *hott;
	struct ir_pi *pi;
	struct ir_cbpv *cbpv;
	struct ir_cbpv_verifier *cbpv_rules;
	struct ir_conversion *conversion;
	const struct ir_term *value_family, *computation_family, *partial_family;
	const struct ir_term *diagonal, *instance, *family_value, *value_family_proof;
	const struct ir_term *apply_left, *apply_right;
	const struct ir_term *reflexivity, *confirmation;
	const struct ir_term *fields[IR_HOTT_FIELD_COUNT];
};
int ir_hott_verifier_init(struct ir_hott_verifier *, struct ir_verifier *, struct ir_hott *,
	struct ir_pi *, struct ir_cbpv_verifier *, struct ir_conversion *);
/* Descriptive local classifier view; the sequent must still be freshly checked. */
int ir_hott_family_view(const struct ir_hott_verifier *, const struct ir_sequent *, enum ir_judgement *phase,
	const struct ir_term **left_type, const struct ir_term **right_type, const struct ir_term **bound);
int ir_hott_partial_view(const struct ir_hott_verifier *, const struct ir_sequent *, enum ir_judgement *phase,
	const struct ir_term **family, const struct ir_term **left_endpoint, const struct ir_term **right_type, const struct ir_term **bound);
/* All sequents must already be freshly checked. Validate a given witness at
 * the canonical equality frame before continuing; this constructs no witness.
 * Return 0 for invalid inputs, -1 for allocation failure, 2 for queued guards. */
int ir_hott_confirmation_check(struct ir_hott_verifier *, const struct ir_sequent *type,
	const struct ir_sequent *left, const struct ir_sequent *right, const struct ir_sequent *witness,
	const struct ir_term *continuation, const struct ir_term **computation);
/* Certificate construction only: explicit evidence uses existing diagonal,
 * instance and classifier conversion rules. NULL selects limited synthesis. */
const struct ir_term *ir_hott_confirmation_proof(struct ir_hott_verifier *, const struct ir_term *type_certificate,
	const struct ir_term *left_certificate, const struct ir_term *right_certificate, const struct ir_term *witness_certificate);

#endif
