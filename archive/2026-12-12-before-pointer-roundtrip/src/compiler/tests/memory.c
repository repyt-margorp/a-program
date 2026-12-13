#include "memory.h"
#include "runtime.h"
#include "generate.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char test_owner;

static int operational(void *state, struct ir_graph *graph, const struct ir_term *term, struct ir_reduction *out)
{
	(void)state; (void)graph; (void)term; (void)out;
	return -2;
}

static int failed_rule(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)state; (void)verifier; (void)arguments; (void)premises; (void)conclusion;
	return -1;
}

static const struct ir_term *checked(struct ir_runtime *runtime, const struct ir_term *certificate)
{
	struct ir_verification *verification = ir_verification_start(&runtime->verifier, certificate); assert(verification);
	struct ir_sequent sequent;
	assert(ir_verification_advance(verification, 10000) == IR_COMPUTE_DONE && ir_verification_result(verification, &sequent));
	ir_verification_destroy(verification);
	const struct ir_term *descriptor = ir_inferred_term(&runtime->inferred, certificate, &sequent); assert(descriptor); return descriptor;
}

static void generated_data(void)
{
	struct ir_runtime runtime; assert(ir_runtime_init(&runtime));
	struct ir_generator generator; assert(ir_generator_init(&generator, &runtime));
	struct ir_verifier *v = &runtime.verifier;
	const struct ir_term *e = v->proof_empty_context;
	const struct ir_term *a = ir_proof(v, runtime.pi_rules.universe, 2, (const struct ir_term *[]){e, ir_universe(&runtime.pi, "1")});
	const struct ir_term *t = ir_proof(v, runtime.pi_rules.universe, 2, (const struct ir_term *[]){e, ir_universe(&runtime.pi, "0")});
	t = ir_proof(v, runtime.pi_rules.type_value, 1, &t);
	const struct ir_term *program = ir_generate_rewrite(&generator, t, a, "main", "T");
	struct ir_verification *verification = ir_verification_start(v, program); assert(verification);
	struct ir_sequent data, record;
	assert(ir_verification_advance(verification, 100000) == IR_COMPUTE_DONE && ir_verification_result(verification, &data));
	assert(data.kind == IR_DATA && ir_generated_rewrite_view(&generator, &data, &record) && record.kind == IR_LOCAL);
	ir_verification_destroy(verification);
	struct ir_sequent bad = data; bad.kind = IR_LOCAL;
	assert(!ir_generated_rewrite_view(&generator, &bad, NULL));
	bad = data; bad.context = record.subject; assert(!ir_generated_rewrite_view(&generator, &bad, NULL));
	bad = data; bad.subject = v->empty_context; assert(!ir_generated_rewrite_view(&generator, &bad, NULL));
	bad = data; bad.classifier = v->no_classifier; assert(!ir_generated_rewrite_view(&generator, &bad, NULL));
	/* Decoding data never turns its displayed result into a certificate. */
	verification = ir_verification_start(v, ir_sequent_term(v, &data)); assert(verification);
	assert(ir_verification_advance(verification, 100000) == IR_COMPUTE_ERROR && !ir_verification_result(verification, NULL));
	ir_verification_destroy(verification);
	assert(ir_generator_destroy(&generator) && ir_runtime_destroy(&runtime));
}

static size_t universe_allocations(size_t after)
{
	struct ir_graph *graph = ir_graph_create(); assert(graph);
	struct ir_language language; ir_language_init(&language, graph);
	struct ir_pi pi; assert(ir_pi_init(&pi, &language));
	const struct ir_term *zero = ir_universe(&pi, "0"); assert(zero);
	char digits[4097]; memset(digits, '9', 4096); digits[4096] = 0;
	struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	const struct ir_term *large = ir_universe(&pi, digits);
	const struct ir_term *next = large ? ir_universe_successor(&pi, large) : NULL;
	const struct ir_term *maximum = next ? ir_universe_max(&pi, large, next) : NULL;
	int failed = ir_memory_end(&memory); size_t count = memory.attempts;
	if (after == SIZE_MAX) {
		const struct ir_natural *level;
		assert(!failed && large && next && large != next && maximum == next);
		memset(digits, '0', 4096);
		assert(ir_universe_level(large, &level) && level->length == 4096);
		for (size_t i = 0; i < level->length; ++i) assert(level->digits[i] == '9');
		assert(ir_universe_level(next, &level) && level->length == 4097 && level->digits[0] == '1');
	} else assert(failed == 1 && !maximum);
	assert(ir_universe(&pi, "0") == zero);
	ir_language_destroy(&language); ir_graph_destroy(graph); return count;
}

static size_t planner_allocations(size_t after)
{
	struct ir_runtime runtime; assert(ir_runtime_init(&runtime));
	struct ir_generator generator; assert(ir_generator_init(&generator, &runtime));
	struct ir_verifier *v = &runtime.verifier;
	const struct ir_term *e = v->proof_empty_context, *u = ir_universe(&runtime.pi, "1");
	const struct ir_term *a = ir_proof(v, runtime.pi_rules.universe, 2, (const struct ir_term *[]){e, u});
	const struct ir_object *x = ir_object_create(runtime.graph, IR_BINDER, NULL, NULL);
	const struct ir_term *g = ir_proof(v, v->proof_context_extend, 3, (const struct ir_term *[]){e, a, ir_reference(runtime.graph, x)});
	const struct ir_term *vx = ir_proof(v, v->proof_variable, 2, (const struct ir_term *[]){g, ir_reference(runtime.graph, x)});
	const struct ir_term *ret = ir_proof(v, runtime.cbpv_rules.return_, 1, &vx);
	const struct ir_term *lam = ir_proof(v, runtime.pi_rules.lambda, 3, (const struct ir_term *[]){a, ret, ir_reference(runtime.graph, x)});
	const struct ir_term *b = ir_proof(v, runtime.boundaries.proof_empty, 1, &e);
	const struct ir_term *r = ir_proof(v, runtime.hott_rules.diagonal, 1, &a);
	const struct ir_term *family = ir_proof(v, v->proof_weaken, 2, (const struct ir_term *[]){a, g});
	family = ir_proof(v, runtime.cbpv_rules.f, 3, (const struct ir_term *[]){family, runtime.cbpv.total, runtime.cbpv.empty_effects});
	const struct ir_term *type = ir_proof(v, runtime.pi_rules.pi_type, 3, (const struct ir_term *[]){a, family, ir_reference(runtime.graph, x)});
	const struct ir_term *descriptors[] = {checked(&runtime, e), generator.elaborator.core.empty, checked(&runtime, lam),
		checked(&runtime, type), checked(&runtime, b), checked(&runtime, a), checked(&runtime, r)};
	const struct ir_term *input = ir_elaboration_apply(&generator.elaborator.core, generator.elaborator.pi_action.frame, 7, descriptors);
	const struct ir_term *certificate = ir_generate_rewrite(&generator, lam, type, "main", "T");
	const struct ir_term *strategy = ir_fresh_strategy(&runtime.freshness);
	struct ir_fresh_run *fresh = ir_fresh_start(&runtime.freshness, certificate, strategy); assert(fresh && ir_fresh_ready(fresh));
	const struct ir_identity_source *old = ir_graph_identity_source(runtime.graph, ir_fresh_source(fresh));
	struct ir_compute work; ir_compute_init(&work, runtime.graph, v->computations, v->computation_count, input, IR_WEAK_HEAD);
	struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	enum ir_compute_status status = ir_compute_advance(&work, 1);
	size_t failed = ir_memory_end(&memory), count = memory.attempts;
	ir_graph_identity_source(runtime.graph, old);
	const struct ir_term *snapshot = ir_fresh_snapshot(fresh); assert(snapshot && !ir_fresh_invalid(fresh));
	if (after == SIZE_MAX) {
		assert(!failed && status == IR_COMPUTE_PENDING && work.steps == 1 && work.term != input && snapshot != strategy);
		const struct ir_term *head, *log, *parts[2];
		assert(ir_spine(snapshot, 1, &head, &log) && head == runtime.freshness.strategy);
		size_t events = 0;
		while (log != runtime.freshness.empty) { assert(ir_spine(log, 2, &head, parts) && head == runtime.freshness.entry); ++events; log = parts[1]; }
		assert(events == 3);
	} else assert(failed == 1 && status == IR_COMPUTE_FAULT && !work.steps && work.term == input && snapshot == strategy);
	ir_fresh_destroy(fresh); assert(ir_generator_destroy(&generator) && ir_runtime_destroy(&runtime)); return count;
}

static size_t observe_allocations(size_t after)
{
	struct ir_runtime runtime; assert(ir_runtime_init(&runtime));
	const struct ir_object *x = ir_object_create(runtime.graph, IR_BINDER, NULL, NULL);
	const struct ir_term *value = ir_reference(runtime.graph, x);
	const struct ir_term *returned = ir_cbpv_apply(&runtime.cbpv, IR_CBPV_RETURN, 1, &value);
	const struct ir_term *thunk = ir_cbpv_apply(&runtime.cbpv, IR_CBPV_THUNK, 1, &returned);
	const struct ir_term *environment = ir_hott_boundary(&runtime.hott, runtime.hott.empty, value, value, value);
	const struct ir_term *action = ir_hott_scoped(&runtime.hott, environment, ir_lambda(runtime.graph, x, thunk));
	const struct ir_term *input = ir_cbpv_apply(&runtime.cbpv, IR_CBPV_FORCE, 1, &action), *next = value;
	struct ir_rule rule = ir_cbpv_rule(&runtime.cbpv);
	struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	int status = ir_compute_step(runtime.graph, &rule, 1, input, IR_WEAK_HEAD, &next);
	size_t failed = ir_memory_end(&memory), count = memory.attempts;
	if (after == SIZE_MAX) assert(!failed && status == 1 && next != value);
	else assert(failed == 1 && status == -2 && next == value);
	assert(ir_runtime_destroy(&runtime)); return count;
}

int main(void)
{
	generated_data();
	size_t universes = universe_allocations(SIZE_MAX);
	for (size_t i = 0; i < universes; ++i) universe_allocations(i);
	size_t planning = planner_allocations(SIZE_MAX);
	for (size_t i = 0; i < planning; ++i) planner_allocations(i);
	size_t observations = observe_allocations(SIZE_MAX);
	for (size_t i = 0; i < observations; ++i) observe_allocations(i);
	struct ir_memory_scope outer, inner;
	ir_memory_begin(&outer, 1);
	void *storage = ir_malloc(8); assert(storage);
	ir_memory_begin(&inner, SIZE_MAX);
	assert(!ir_realloc(storage, 16));
	assert(ir_memory_end(&inner) == 1);
	/* Failure is transient, the old realloc pointer remains owned, and an
	 * enclosing scope cannot mistake later successful allocation for recovery. */
	void *later = ir_calloc(1, 16); assert(later);
	assert(ir_memory_end(&outer) == 1 && outer.attempts == 3);
	free(later); free(storage);
	ir_memory_begin(&outer, SIZE_MAX);
	assert(!ir_calloc(SIZE_MAX, 2) && ir_memory_end(&outer) == 1);
	ir_memory_begin(&outer, SIZE_MAX);
	assert(!ir_memory_end(&outer));

	struct ir_runtime runtime; assert(ir_runtime_init(&runtime));
	const struct ir_object *x = ir_object_create(runtime.graph, IR_BINDER, NULL, NULL); assert(x);
	const struct ir_term *vx = ir_reference(runtime.graph, x);
	const struct ir_term *id = ir_lambda(runtime.graph, x, vx);
	const struct ir_term *input = ir_application(runtime.graph, id, vx), *next = id;
	ir_memory_begin(&outer, 0);
	assert(ir_compute_step(runtime.graph, NULL, 0, input, IR_WEAK_HEAD, &next) == -2);
	assert(ir_memory_end(&outer) == 1 && next == id);
	assert(ir_compute_step(runtime.graph, NULL, 0, input, IR_WEAK_HEAD, &next) == 1 && next == vx);
	const struct ir_term *normalizing = ir_conversion_request(&runtime.conversion, input); assert(normalizing);
	struct ir_rule conversion = ir_conversion_rule(&runtime.conversion);
	next = id;
	ir_memory_begin(&outer, 1);
	assert(ir_compute_step(runtime.graph, &conversion, 1, normalizing, IR_WEAK_HEAD, &next) == -2);
	assert(ir_memory_end(&outer) == 1 && next == id);
	struct ir_compute work;
	ir_compute_init(&work, runtime.graph, NULL, 0, input, IR_WEAK_HEAD);
	ir_memory_begin(&outer, 0);
	assert(ir_compute_advance(&work, 1) == IR_COMPUTE_FAULT);
	assert(ir_memory_end(&outer) == 1 && !work.steps && work.term == input);
	ir_compute_init(&work, runtime.graph, NULL, 0, input, IR_WEAK_HEAD); work.steps = UINT64_MAX;
	assert(ir_compute_advance(&work, 1) == IR_COMPUTE_FAULT && work.term == input);
	const struct ir_object *object = ir_object_create(runtime.graph, IR_SEMANTIC, &test_owner, NULL);
	const struct ir_term *operation = ir_reference(runtime.graph, object);
	assert(ir_language_register(&runtime.language, "test_operational_v1", operation));
	struct ir_rule rule = {&test_owner, NULL, operational};
	next = id;
	assert(ir_compute_step(runtime.graph, &rule, 1, operation, IR_WEAK_HEAD, &next) == -2 && next == id);
	const struct ir_term *certificate = ir_verifier_register(&runtime.verifier, "proof_operational_test_v1", &test_owner, 0, 0, NULL, failed_rule);
	struct ir_verification *verification = ir_verification_start(&runtime.verifier, certificate); assert(verification);
	assert(ir_verification_advance(verification, 100) == IR_COMPUTE_FAULT);
	assert(!ir_verification_result(verification, NULL) && !ir_verification_failure(verification));
	ir_verification_destroy(verification);

	certificate = runtime.verifier.proof_empty_context;
	verification = ir_verification_start(&runtime.verifier, certificate); assert(verification);
	assert(ir_verification_advance(verification, 100) == IR_COMPUTE_DONE);
	uint64_t steps = ir_verification_steps(verification); ir_verification_destroy(verification);
	verification = ir_verification_start(&runtime.verifier, certificate); assert(verification);
	assert(ir_verification_advance(verification, steps) == IR_COMPUTE_PENDING);
	const struct ir_term *residual = ir_verification_residual(verification);
	ir_memory_begin(&outer, 0);
	assert(ir_verification_observe(verification) == IR_COMPUTE_FAULT && ir_memory_end(&outer) == 1);
	assert(ir_verification_residual(verification) == residual && ir_verification_steps(verification) == steps);
	assert(!ir_verification_result(verification, NULL)); ir_verification_destroy(verification);

	/* Fail metadata, residual matching, new work and replay independently. */
	const struct ir_term *initial = ir_checkpoint_new(&runtime.checkpoints, certificate); assert(initial);
	for (int stage = 0; stage < 4; ++stage) {
		struct ir_resume *resume = ir_resume_start(&runtime.checkpoints, initial); assert(resume);
		if (stage == 1) assert(ir_resume_advance(resume, 1, 0) == IR_RESUME_VALIDATING);
		if (stage >= 2) assert(ir_resume_advance(resume, 100, stage == 3 ? 2 : 0) == IR_RESUME_PENDING);
		if (stage == 3) {
			const struct ir_term *saved = ir_resume_snapshot(resume); assert(saved);
			ir_resume_destroy(resume); resume = ir_resume_start(&runtime.checkpoints, saved); assert(resume);
			assert(ir_resume_advance(resume, 1, 0) == IR_RESUME_VALIDATING);
		}
		uint64_t before = ir_resume_work_steps(resume);
		ir_memory_begin(&outer, 0);
		assert(ir_resume_advance(resume, 100, 100) == IR_RESUME_FAULT && ir_memory_end(&outer) == 1);
		assert(ir_resume_work_steps(resume) == before && !ir_resume_snapshot(resume) && !ir_resume_result(resume, NULL));
		ir_resume_destroy(resume);
	}
	struct ir_resume *resume = ir_resume_start(&runtime.checkpoints, initial); assert(resume);
	assert(ir_resume_advance(resume, 100, 100) == IR_RESUME_SUCCEEDED); ir_resume_destroy(resume);
	assert(ir_runtime_destroy(&runtime));
	printf("memory: transient allocation scopes, common faults and unchanged boundaries; universe_allocations=%zu planner_allocations=%zu observation_allocations=%zu passed\n", universes, planning, observations);
	return 0;
}
