#include "runtime.h"
#include "module.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

static const struct ir_term *proof(struct ir_runtime *runtime, const struct ir_term *operation,
	size_t count, const struct ir_term *const *arguments)
{
	return ir_proof(&runtime->verifier, operation, count, arguments);
}

static char *save(struct ir_runtime *runtime, const struct ir_term *term)
{
	struct ir_statement statement = {IR_DEFINITION, "job", term, NULL};
	struct ir_module module = {.pi = &runtime->pi, .artifact = 1, .statements = &statement, .count = 1};
	FILE *file = tmpfile(); assert(file && ir_module_write(file, &module, NULL));
	long size = ftell(file); assert(size > 0 && !fseek(file, 0, SEEK_SET));
	char *text = malloc((size_t)size + 1); assert(text && fread(text, 1, (size_t)size, file) == (size_t)size);
	text[size] = 0; assert(!fclose(file)); return text;
}

static const struct ir_term *record(struct ir_runtime *runtime, struct ir_checkpoint_view view)
{
	const struct ir_term *result = runtime->checkpoints.request;
	const struct ir_term *fields[] = {view.registry, view.strategy, view.certificate, ir_u64(&runtime->scalars, view.prefix), view.residual};
	for (size_t i = 0; i < 5; ++i) result = ir_application(runtime->graph, result, fields[i]);
	assert(result); return result;
}

static void rejected(struct ir_checkpoints *checkpoints, const struct ir_term *candidate)
{
	struct ir_resume *resume = ir_resume_start(checkpoints, candidate); assert(resume);
	assert(ir_resume_advance(resume, 1000, 1000) == IR_RESUME_REJECTED);
	assert(ir_resume_diagnostic(resume) && !ir_resume_result(resume, NULL) && !ir_resume_work_steps(resume));
	ir_resume_destroy(resume);
}

static const char extra_owner;
struct extra { const struct ir_term *loop, *wait; };

static int pending(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)verifier;
	struct extra *extra = state;
	if (premises[0].kind != IR_CONTEXT || (arguments[1] != extra->loop && arguments[1] != extra->wait)) return 0;
	conclusion->computation = arguments[1]; return 2;
}

static int reduce(void *state, struct ir_graph *graph, const struct ir_term *term, struct ir_reduction *result)
{
	(void)graph;
	struct extra *extra = state;
	if (term == extra->loop) { result->term = term; return 1; }
	return term == extra->wait ? 3 : 0;
}

int main(void)
{
	struct ir_runtime runtime; assert(ir_runtime_init(&runtime));
	uint64_t number;
	assert(ir_u64_parse("18446744073709551615", 20, &number) && number == UINT64_MAX);
	assert(!ir_u64_parse("18446744073709551616", 20, NULL) && !ir_u64_parse("00", 2, NULL));
	assert(!ir_u64_parse("-1", 2, NULL) && !ir_u64_parse("+1", 2, NULL) && !ir_u64_parse("", 0, NULL));
	assert(ir_u64_view(ir_u64(&runtime.scalars, UINT64_MAX), &number) && number == UINT64_MAX);
	assert(!ir_u64_view(ir_universe(&runtime.pi, "0"), NULL));
	assert(!ir_universe_level(ir_u64(&runtime.scalars, UINT64_MAX), NULL));
	const struct ir_term *empty = runtime.verifier.proof_empty_context;
	const struct ir_term *universe = proof(&runtime, runtime.pi_rules.universe, 2, (const struct ir_term *[]){empty, ir_universe(&runtime.pi, "0")});
	const struct ir_term *certificate = proof(&runtime, runtime.verifier.proof_require, 2, (const struct ir_term *[]){universe, universe});
	const struct ir_term *initial = ir_checkpoint_new(&runtime.checkpoints, certificate); assert(initial);
	struct ir_resume *whole = ir_resume_start(&runtime.checkpoints, initial); assert(whole);
	assert(!ir_runtime_destroy(&runtime));
	assert(ir_resume_advance(whole, 0, 1000) == IR_RESUME_VALIDATING);
	assert(ir_resume_snapshot(whole) == initial && !ir_resume_result(whole, NULL) && !ir_resume_validation_steps(whole));
	assert(ir_resume_advance(whole, 1, 1000) == IR_RESUME_VALIDATING && !ir_resume_work_steps(whole));
	assert(!ir_verifier_compute(&runtime.verifier, (struct ir_rule){&extra_owner, NULL, reduce}));
	assert(ir_resume_advance(whole, 1, 1000) == IR_RESUME_VALIDATING && !ir_resume_work_steps(whole));
	assert(ir_resume_advance(whole, 1, 1000) == IR_RESUME_SUCCEEDED);
	assert(ir_resume_validation_steps(whole) == 3);
	struct ir_sequent result; assert(ir_resume_result(whole, &result));
	assert(result.kind == IR_VALUE_TYPE && result.subject == ir_universe(&runtime.pi, "0") && result.classifier == ir_universe(&runtime.pi, "1"));
	uint64_t total = ir_resume_work_steps(whole); assert(total > 2);
	struct ir_checkpoint_view completed; assert(ir_checkpoint_view(&runtime.checkpoints, ir_resume_snapshot(whole), &completed));
	assert(completed.prefix == total);

	struct ir_resume *split = ir_resume_start(&runtime.checkpoints, initial); assert(split);
	assert(ir_resume_advance(split, 3, 2) == IR_RESUME_PENDING && ir_resume_work_steps(split) == 2);
	const struct ir_term *saved = ir_resume_snapshot(split); assert(saved);
	assert(ir_resume_advance(split, 0, 1000) == IR_RESUME_PENDING && ir_resume_snapshot(split) == saved && ir_resume_work_steps(split) == 2);
	char *serialized = save(&runtime, saved);
	ir_resume_destroy(split);
	split = ir_resume_start(&runtime.checkpoints, saved); assert(split);
	assert(ir_resume_advance(split, 2, 1000) == IR_RESUME_VALIDATING && !ir_resume_work_steps(split));
	assert(ir_resume_snapshot(split) == saved);
	assert(ir_resume_advance(split, 1000, total - 2) == IR_RESUME_SUCCEEDED);
	assert(ir_resume_work_steps(split) == total - 2);
	struct ir_checkpoint_view split_view; assert(ir_checkpoint_view(&runtime.checkpoints, ir_resume_snapshot(split), &split_view));
	assert(split_view.prefix == completed.prefix && ir_alpha_equal(split_view.residual, completed.residual) == 1);
	ir_resume_destroy(split); ir_resume_destroy(whole);

	struct ir_checkpoint_view forged; assert(ir_checkpoint_view(&runtime.checkpoints, saved, &forged));
	forged.residual = ir_sequent_term(&runtime.verifier, &(struct ir_sequent){IR_VALUE, runtime.verifier.empty_context, ir_universe(&runtime.pi, "0"), ir_universe(&runtime.pi, "0")});
	rejected(&runtime.checkpoints, record(&runtime, forged));
	assert(ir_checkpoint_view(&runtime.checkpoints, initial, &forged)); forged.prefix = UINT64_MAX;
	rejected(&runtime.checkpoints, record(&runtime, forged));
	assert(ir_checkpoint_view(&runtime.checkpoints, initial, &forged)); forged.strategy = ir_u64(&runtime.scalars, 0);
	rejected(&runtime.checkpoints, record(&runtime, forged));
	struct ir_resume *bound = ir_resume_start_bound(&runtime.checkpoints, initial, empty); assert(bound);
	assert(ir_resume_advance(bound, 0, 1000) == IR_RESUME_VALIDATING);
	assert(ir_resume_advance(bound, 1, 1000) == IR_RESUME_REJECTED && !ir_resume_work_steps(bound)); ir_resume_destroy(bound);
	struct ir_checkpoints changed = runtime.checkpoints; ++changed.version;
	rejected(&changed, initial);

	const struct ir_term *bad = proof(&runtime, runtime.verifier.proof_claim, 5, (const struct ir_term *[]){universe,
		runtime.verifier.sorts[IR_VALUE_TYPE], runtime.verifier.empty_context, ir_universe(&runtime.pi, "0"), ir_universe(&runtime.pi, "0")});
	struct ir_resume *failure = ir_resume_start(&runtime.checkpoints, ir_checkpoint_new(&runtime.checkpoints, bad)); assert(failure);
	assert(ir_resume_advance(failure, 1000, 1000) == IR_RESUME_FAILED && !ir_resume_result(failure, NULL));
	const struct ir_term *failed = ir_resume_snapshot(failure); ir_resume_destroy(failure);
	failure = ir_resume_start(&runtime.checkpoints, failed); assert(failure);
	assert(ir_resume_advance(failure, 1000, 0) == IR_RESUME_FAILED && !ir_resume_work_steps(failure)); ir_resume_destroy(failure);
	assert(ir_checkpoint_view(&runtime.checkpoints, failed, &forged)); ++forged.prefix;
	rejected(&runtime.checkpoints, record(&runtime, forged));

	const struct ir_object *x = ir_object_create(runtime.graph, IR_BINDER, NULL, NULL), *y = ir_object_create(runtime.graph, IR_BINDER, NULL, NULL);
	const struct ir_term *u1 = proof(&runtime, runtime.pi_rules.universe, 2, (const struct ir_term *[]){empty, ir_universe(&runtime.pi, "1")});
	const struct ir_term *gx = proof(&runtime, runtime.verifier.proof_context_extend, 3, (const struct ir_term *[]){empty, u1, ir_reference(runtime.graph, x)});
	const struct ir_term *vx = proof(&runtime, runtime.verifier.proof_variable, 2, (const struct ir_term *[]){gx, ir_reference(runtime.graph, x)});
	bound = ir_resume_start(&runtime.checkpoints, ir_checkpoint_new(&runtime.checkpoints, vx)); assert(bound);
	assert(ir_resume_advance(bound, 1000, 2) == IR_RESUME_PENDING);
	assert(ir_checkpoint_view(&runtime.checkpoints, ir_resume_snapshot(bound), &forged));
	forged.residual = ir_substitute(runtime.graph, forged.residual, 1, &(struct ir_binding){x, ir_reference(runtime.graph, y)});
	ir_resume_destroy(bound); rejected(&runtime.checkpoints, record(&runtime, forged));

	/* Metadata after reload is inert; native prefixes are reconstructed fresh. */
	assert(ir_runtime_destroy(&runtime) && ir_runtime_init(&runtime));
	struct ir_module loaded; ir_module_init(&loaded, &runtime.pi);
	assert(ir_module_read(&loaded, serialized, strlen(serialized), 0, NULL, NULL));
	const struct ir_term *restored = ir_module_export(&loaded, "job", 3); assert(restored);
	char *resaved = save(&runtime, restored); assert(!strcmp(serialized, resaved)); free(serialized); free(resaved);
	split = ir_resume_start(&runtime.checkpoints, restored); assert(split);
	assert(ir_resume_advance(split, 1000, total - 2) == IR_RESUME_SUCCEEDED && ir_resume_work_steps(split) == total - 2);
	assert(ir_resume_result(split, &result) && result.subject == ir_universe(&runtime.pi, "0")); ir_resume_destroy(split);
	ir_module_destroy(&loaded);

	/* New native rules invalidate an old catalog even if they are unused. */
	initial = ir_checkpoint_new(&runtime.checkpoints, runtime.verifier.proof_empty_context);
	struct extra extra = {0};
	const struct ir_object *loop = ir_object_create(runtime.graph, IR_SEMANTIC, &extra_owner, NULL);
	const struct ir_object *wait = ir_object_create(runtime.graph, IR_SEMANTIC, &extra_owner, NULL);
	extra.loop = ir_reference(runtime.graph, loop); extra.wait = ir_reference(runtime.graph, wait);
	assert(ir_language_register(&runtime.language, "checkpoint_test_loop_v1", extra.loop) && ir_language_register(&runtime.language, "checkpoint_test_wait_v1", extra.wait));
	const struct ir_term *operation = ir_verifier_register(&runtime.verifier, "proof_checkpoint_pending_test_v1", &extra_owner, 2, 1, &extra, pending);
	assert(operation && ir_verifier_compute(&runtime.verifier, (struct ir_rule){&extra_owner, &extra, reduce}));
	rejected(&runtime.checkpoints, initial);
	const struct ir_term *pending_proof = proof(&runtime, operation, 2, (const struct ir_term *[]){runtime.verifier.proof_empty_context, extra.loop});
	initial = ir_checkpoint_new(&runtime.checkpoints, pending_proof);
	whole = ir_resume_start(&runtime.checkpoints, initial); assert(whole);
	assert(ir_resume_advance(whole, 1000, 13) == IR_RESUME_PENDING && ir_resume_work_steps(whole) == 13);
	assert(ir_checkpoint_view(&runtime.checkpoints, ir_resume_snapshot(whole), &completed));
	split = ir_resume_start(&runtime.checkpoints, initial); assert(split);
	assert(ir_resume_advance(split, 1000, 8) == IR_RESUME_PENDING); saved = ir_resume_snapshot(split); ir_resume_destroy(split);
	split = ir_resume_start(&runtime.checkpoints, saved); assert(split);
	assert(ir_resume_advance(split, 4, 1000) == IR_RESUME_VALIDATING && !ir_resume_work_steps(split));
	assert(ir_resume_advance(split, 1000, 5) == IR_RESUME_PENDING && ir_resume_work_steps(split) == 5);
	assert(ir_checkpoint_view(&runtime.checkpoints, ir_resume_snapshot(split), &split_view));
	assert(split_view.prefix == completed.prefix && ir_alpha_equal(split_view.residual, completed.residual) == 1);
	ir_resume_destroy(split); ir_resume_destroy(whole);
	pending_proof = proof(&runtime, operation, 2, (const struct ir_term *[]){runtime.verifier.proof_empty_context, extra.wait});
	whole = ir_resume_start(&runtime.checkpoints, ir_checkpoint_new(&runtime.checkpoints, pending_proof)); assert(whole);
	assert(ir_resume_advance(whole, 1000, 1000) == IR_RESUME_BLOCKED && !ir_resume_result(whole, NULL));
	saved = ir_resume_snapshot(whole); ir_resume_destroy(whole);
	whole = ir_resume_start(&runtime.checkpoints, saved); assert(whole);
	assert(ir_resume_advance(whole, 1000, 1000) == IR_RESUME_BLOCKED && !ir_resume_work_steps(whole)); ir_resume_destroy(whole);
	assert(ir_runtime_destroy(&runtime));
	puts("checkpoint: fresh prefix admission, zero/split budgets, forged states, versions/catalogs, failed/blocked work and inert reconstruction passed");
	return 0;
}
