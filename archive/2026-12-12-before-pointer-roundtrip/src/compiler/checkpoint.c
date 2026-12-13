#include "checkpoint.h"
#include "memory.h"
#include "freshness.h"

#include <stdlib.h>

static const char checkpoint_owner;
enum resume_phase { INITIAL, REPLAY, MATCH, ACTIVE };
struct ir_resume {
	struct ir_checkpoints *checkpoints;
	const struct ir_term *candidate, *expected_certificate;
	struct ir_checkpoint_view view;
	struct ir_verification *verification;
	struct ir_fresh_run *fresh;
	enum resume_phase phase;
	enum ir_resume_status status;
	uint64_t validation_steps;
	const char *diagnostic;
	int observed;
	struct ir_root_scope roots;
};

static const struct ir_term *apply(struct ir_checkpoints *checkpoints, const struct ir_term *head,
	size_t count, const struct ir_term *const *arguments)
{
	for (size_t i = 0; head && i < count; ++i) head = ir_application(checkpoints->verifier->language->graph, head, arguments[i]);
	return head;
}

static const struct ir_term *intrinsic(struct ir_checkpoints *checkpoints, const char *name)
{
	struct ir_language *language = checkpoints->verifier->language;
	const struct ir_object *object = ir_object_create(language->graph, IR_SEMANTIC, &checkpoint_owner, NULL);
	const struct ir_term *term = object ? ir_reference(language->graph, object) : NULL;
	return term && ir_language_register(language, name, term) ? term : NULL;
}

int ir_checkpoints_init(struct ir_checkpoints *checkpoints, struct ir_verifier *verifier,
	struct ir_scalars *scalars, const struct ir_term *policy, uint64_t version)
{
	*checkpoints = (struct ir_checkpoints){.verifier = verifier, .scalars = scalars, .policy = policy, .version = version};
	if (!verifier || verifier->active || !scalars || scalars->language != verifier->language || !policy ||
		policy->kind != IR_REFERENCE || policy->as.reference->kind != IR_SEMANTIC || !ir_language_name(verifier->language, policy->as.reference)) return 0;
	checkpoints->request = intrinsic(checkpoints, "verification_request_v1");
	checkpoints->registry = intrinsic(checkpoints, "verification_registry_v1");
	checkpoints->entry = intrinsic(checkpoints, "verification_rule_v2");
	checkpoints->empty = intrinsic(checkpoints, "verification_rules_empty_v1");
	checkpoints->strategy = intrinsic(checkpoints, "verification_strategy_v1");
	return checkpoints->request && checkpoints->registry && checkpoints->entry && checkpoints->empty && checkpoints->strategy;
}

const struct ir_term *ir_checkpoint_manifest(struct ir_checkpoints *checkpoints)
{
	struct ir_verifier *verifier = checkpoints->verifier;
	const struct ir_term *catalog = checkpoints->empty;
	for (size_t i = verifier->rule_count; catalog && i; --i) {
		const struct ir_proof_rule *rule = &verifier->rules[i - 1];
		const struct ir_term *arity = ir_u64(checkpoints->scalars, rule->arity), *premises = ir_u64(checkpoints->scalars, rule->premise_count);
		const struct ir_term *kind = ir_u64(checkpoints->scalars, rule->kind);
		if (!arity || !premises || !kind) return NULL;
		catalog = apply(checkpoints, checkpoints->entry, 5, (const struct ir_term *[]){rule->operation, arity, premises, kind, catalog});
	}
	const struct ir_term *version = ir_u64(checkpoints->scalars, checkpoints->version);
	const struct ir_term *computations = ir_u64(checkpoints->scalars, verifier->computation_count);
	return catalog && version && computations ? apply(checkpoints, checkpoints->registry, 4,
		(const struct ir_term *[]){checkpoints->policy, version, computations, catalog}) : NULL;
}

static const struct ir_term *snapshot(struct ir_checkpoints *checkpoints, const struct ir_checkpoint_view *view)
{
	const struct ir_term *count = ir_u64(checkpoints->scalars, view->prefix);
	return count ? apply(checkpoints, checkpoints->request, 5,
		(const struct ir_term *[]){view->registry, view->strategy, view->certificate, count, view->residual}) : NULL;
}

const struct ir_term *ir_checkpoint_new(struct ir_checkpoints *checkpoints, const struct ir_term *certificate)
{
	if (!certificate) return NULL;
	struct ir_checkpoint_view view = {.registry = ir_checkpoint_manifest(checkpoints),
		.strategy = checkpoints->freshness ? ir_fresh_strategy(checkpoints->freshness) : checkpoints->strategy,
		.certificate = certificate, .residual = ir_application(checkpoints->verifier->language->graph, checkpoints->verifier->check, certificate)};
	return view.registry && view.residual ? snapshot(checkpoints, &view) : NULL;
}

int ir_checkpoint_view(const struct ir_checkpoints *checkpoints, const struct ir_term *term, struct ir_checkpoint_view *output)
{
	const struct ir_term *head, *arguments[5]; uint64_t count;
	if (!ir_spine(term, 5, &head, arguments) || head != checkpoints->request || !ir_u64_view(arguments[3], &count)) return 0;
	if (output) *output = (struct ir_checkpoint_view){arguments[0], arguments[1], arguments[2], arguments[4], count};
	return 1;
}

static int resume_roots(void *state, int (*visit)(void *, const struct ir_term *), void *work)
{
	struct ir_resume *resume = state;
	return visit(work, resume->candidate) && visit(work, resume->expected_certificate) &&
		visit(work, resume->view.registry) && visit(work, resume->view.strategy) &&
		visit(work, resume->view.certificate) && visit(work, resume->view.residual);
}

struct ir_resume *ir_resume_start_bound(struct ir_checkpoints *checkpoints, const struct ir_term *candidate, const struct ir_term *expected_certificate)
{
	if (!checkpoints || !candidate || checkpoints->active == SIZE_MAX) return NULL;
	struct ir_resume *resume = ir_malloc(sizeof(*resume));
	if (!resume) return NULL;
	*resume = (struct ir_resume){.checkpoints = checkpoints, .candidate = candidate, .expected_certificate = expected_certificate, .status = IR_RESUME_VALIDATING};
	if (!ir_graph_roots_begin(checkpoints->verifier->language->graph, &resume->roots, resume, resume_roots)) {
		free(resume); return NULL;
	}
	++checkpoints->active; return resume;
}

struct ir_resume *ir_resume_start(struct ir_checkpoints *checkpoints, const struct ir_term *candidate)
{
	return ir_resume_start_bound(checkpoints, candidate, NULL);
}

void ir_resume_destroy(struct ir_resume *resume)
{
	if (!resume) return;
	ir_graph_roots_end(&resume->roots);
	ir_verification_destroy(resume->verification); ir_fresh_destroy(resume->fresh);
	--resume->checkpoints->active; free(resume);
}

static void reject(struct ir_resume *resume, const char *message)
{
	resume->status = IR_RESUME_REJECTED; resume->diagnostic = message;
}

static void fault(struct ir_resume *resume, const char *message)
{
	resume->status = IR_RESUME_FAULT; resume->diagnostic = message;
}

static enum ir_compute_status compute(struct ir_resume *resume, uint64_t budget, int observe)
{
	struct ir_graph *graph = resume->checkpoints->verifier->language->graph;
	const struct ir_identity_source *old = ir_graph_identity_source(graph, ir_fresh_source(resume->fresh));
	enum ir_compute_status status = observe ? ir_verification_observe(resume->verification) : ir_verification_advance(resume->verification, budget);
	ir_graph_identity_source(graph, old);
	if (status != IR_COMPUTE_FAULT && ir_fresh_invalid(resume->fresh)) reject(resume, "invalid binder creation trace");
	return status;
}

static int credit(struct ir_resume *resume, uint64_t *budget)
{
	if (!*budget) return 0;
	if (resume->validation_steps == UINT64_MAX) { fault(resume, "validation counter exhausted"); return 0; }
	--*budget; ++resume->validation_steps; return 1;
}

static enum ir_resume_status advance(struct ir_resume *resume, uint64_t validation_budget, uint64_t work_budget)
{
	if (resume->status != IR_RESUME_VALIDATING && resume->status != IR_RESUME_PENDING) return resume->status;
	struct ir_checkpoints *checkpoints = resume->checkpoints;
	while (resume->phase != ACTIVE && resume->status != IR_RESUME_REJECTED) {
		if (resume->phase == REPLAY && ir_verification_steps(resume->verification) == resume->view.prefix) { resume->phase = MATCH; continue; }
		if (!credit(resume, &validation_budget)) return resume->status;
		if (resume->phase == INITIAL) {
			const struct ir_term *manifest = ir_checkpoint_manifest(checkpoints);
			if (!manifest || !ir_checkpoint_view(checkpoints, resume->candidate, &resume->view) ||
				(!checkpoints->freshness && resume->view.strategy != checkpoints->strategy) || ir_alpha_equal(manifest, resume->view.registry) != 1) {
				reject(resume, "checkpoint registry, strategy or request mismatch"); break;
			}
			if (resume->expected_certificate && ir_alpha_equal(resume->view.certificate, resume->expected_certificate) != 1) {
				reject(resume, "checkpoint required certificate closure changed"); break;
			}
			if (checkpoints->freshness) {
				resume->fresh = ir_fresh_start(checkpoints->freshness, resume->view.certificate, resume->view.strategy);
				if (!resume->fresh) { reject(resume, "invalid binder creation strategy"); break; }
			}
			resume->verification = ir_verification_start(checkpoints->verifier, resume->view.certificate);
			if (!resume->verification) { reject(resume, "verification allocation failure"); break; }
			resume->phase = REPLAY;
		} else if (resume->phase == REPLAY) {
			enum ir_compute_status status = compute(resume, 1, 0);
			if (status == IR_COMPUTE_FAULT) { fault(resume, "verification replay operational failure"); return resume->status; }
			if (resume->status == IR_RESUME_REJECTED) return resume->status;
			if (status != IR_COMPUTE_PENDING && ir_verification_steps(resume->verification) < resume->view.prefix)
				reject(resume, "checkpoint prefix continues past a terminal boundary");
		} else {
			if (resume->fresh && !ir_fresh_ready(resume->fresh)) { reject(resume, "binder creation trace does not match prefix"); break; }
			if (ir_alpha_equal(ir_verification_residual(resume->verification), resume->view.residual) != 1) {
				reject(resume, "checkpoint residual is not the reconstructed prefix"); break;
			}
			resume->phase = ACTIVE;
		}
	}
	if (resume->status == IR_RESUME_REJECTED) return resume->status;
	if (!resume->observed || (work_budget && resume->status == IR_RESUME_PENDING)) {
		/* Reserve the observation before doing work; total cost stays bounded. */
		if (!credit(resume, &validation_budget)) return resume->status;
		if (work_budget) compute(resume, work_budget, 0);
		enum ir_compute_status status = compute(resume, 0, 1);
		if (status == IR_COMPUTE_FAULT) { fault(resume, "verification operational failure"); return resume->status; }
		if (resume->status == IR_RESUME_REJECTED) return resume->status;
		resume->observed = 1;
		if (status == IR_COMPUTE_DONE) {
			resume->status = ir_verification_result(resume->verification, NULL) ? IR_RESUME_SUCCEEDED : IR_RESUME_FAILED;
		} else resume->status = status == IR_COMPUTE_PENDING ? IR_RESUME_PENDING : status == IR_COMPUTE_BLOCKED ? IR_RESUME_BLOCKED : IR_RESUME_FAILED;
		if (resume->status == IR_RESUME_FAILED) resume->diagnostic = "certificate checking failed";
	}
	return resume->status;
}

enum ir_resume_status ir_resume_advance(struct ir_resume *resume, uint64_t validation_budget, uint64_t work_budget)
{
	struct ir_memory_scope memory; ir_memory_begin(&memory, SIZE_MAX);
	advance(resume, validation_budget, work_budget);
	if (ir_memory_end(&memory)) fault(resume, "verification allocation failure");
	return resume->status;
}

uint64_t ir_resume_validation_steps(const struct ir_resume *resume) { return resume->validation_steps; }
uint64_t ir_resume_work_steps(const struct ir_resume *resume)
{
	return resume->verification && resume->phase == ACTIVE ? ir_verification_steps(resume->verification) - resume->view.prefix : 0;
}
const char *ir_resume_diagnostic(const struct ir_resume *resume) { return resume->diagnostic; }

const struct ir_term *ir_resume_snapshot(struct ir_resume *resume)
{
	if (resume->status == IR_RESUME_FAULT) return NULL;
	if (!resume->verification || resume->phase != ACTIVE || ir_verification_steps(resume->verification) == resume->view.prefix) return resume->candidate;
	struct ir_checkpoint_view view = resume->view;
	if (resume->fresh) { view.strategy = ir_fresh_snapshot(resume->fresh); if (!view.strategy) return NULL; }
	view.prefix = ir_verification_steps(resume->verification); view.residual = ir_verification_residual(resume->verification);
	return snapshot(resume->checkpoints, &view);
}

int ir_resume_result(const struct ir_resume *resume, struct ir_sequent *result)
{
	return resume->status == IR_RESUME_SUCCEEDED && ir_verification_result(resume->verification, result);
}
