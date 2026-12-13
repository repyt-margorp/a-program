#ifndef __CHECKPOINT_H__
#define __CHECKPOINT_H__

#include "scalar.h"
#include "verify.h"

/* The trusted policy/version commits to computation semantics, including pure
 * equations and demand strategy. The exact proof catalog is also recorded.
 * Registry/scalar/policy storage outlives all handles; one schema per language. */
struct ir_freshness;
struct ir_checkpoints {
	struct ir_verifier *verifier;
	struct ir_scalars *scalars;
	const struct ir_term *policy, *request, *registry, *entry, *empty, *strategy;
	uint64_t version;
	size_t active;
	struct ir_freshness *freshness;
};
struct ir_checkpoint_view {
	const struct ir_term *registry, *strategy, *certificate, *residual;
	uint64_t prefix;
};
enum ir_resume_status {
	IR_RESUME_VALIDATING, IR_RESUME_PENDING, IR_RESUME_SUCCEEDED,
	IR_RESUME_BLOCKED, IR_RESUME_FAILED, IR_RESUME_REJECTED, IR_RESUME_FAULT
};
struct ir_resume;
int ir_checkpoints_init(struct ir_checkpoints *, struct ir_verifier *, struct ir_scalars *, const struct ir_term *policy, uint64_t version);
const struct ir_term *ir_checkpoint_manifest(struct ir_checkpoints *);
/* Descriptive construction/view only. A stored sequent/memo grants no trust. */
const struct ir_term *ir_checkpoint_new(struct ir_checkpoints *, const struct ir_term *certificate);
int ir_checkpoint_view(const struct ir_checkpoints *, const struct ir_term *, struct ir_checkpoint_view *);
struct ir_resume *ir_resume_start(struct ir_checkpoints *, const struct ir_term *candidate);
/* Bind workspace obligations during the metered metadata admission step. */
struct ir_resume *ir_resume_start_bound(struct ir_checkpoints *, const struct ir_term *candidate, const struct ir_term *expected_certificate);
void ir_resume_destroy(struct ir_resume *);
/* Each validation credit pays one metadata/replay/match/observation attempt.
 * Work uses common contractions; reserve one validation credit for its final
 * canonical observation. Without that credit, no new useful work advances.
 * Zero/zero is inert. Failed validation never imports a result memo. */
enum ir_resume_status ir_resume_advance(struct ir_resume *, uint64_t validation_budget, uint64_t work_budget);
uint64_t ir_resume_validation_steps(const struct ir_resume *);
uint64_t ir_resume_work_steps(const struct ir_resume *);
const char *ir_resume_diagnostic(const struct ir_resume *);
/* A faulted attempt cannot be published as a semantic failure checkpoint. */
const struct ir_term *ir_resume_snapshot(struct ir_resume *);
/* Only completed fresh reconstruction/checking can admit the selected result. */
int ir_resume_result(const struct ir_resume *, struct ir_sequent *);

#endif
