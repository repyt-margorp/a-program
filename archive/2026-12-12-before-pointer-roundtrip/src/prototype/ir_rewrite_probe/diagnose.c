#define _POSIX_C_SOURCE 200809L
#include "runtime.h"
#include "elaborator.h"
#include "compile.h"
#include "module_cli.h"
#include "store.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

/* Read-only diagnostic counters around existing computations. Optional root
 * identity bypass is an isolated A/B experiment, never an admitted proof. */
struct bucket {
	const char *name;
	uint64_t calls, elapsed, alpha_calls, alpha_elapsed, self_calls, self_elapsed;
	size_t new_terms;
};
struct wrapped_rule { struct ir_rule original; struct ir_runtime *runtime; };
/* Mirror the pinned private lookup layout solely for diagnostic parity with
 * ir_verification_advance. This index derives from IR results; it is no proof
 * receipt. The diagnostic never emits an assurance or admitted conclusion. */
struct ir_result_index { struct ir_table table; const struct ir_term *head; size_t epoch; };
static struct bucket buckets[512];
static size_t bucket_count;
static struct bucket *active;
static int identity_bypass;
static const struct ir_term *slow_left, *slow_right;
static uint64_t slow_elapsed;
static struct ir_table proof_seen, check_seen, completed;
static uint64_t proof_calls, repeated_proofs, check_calls, repeated_checks;
static uint64_t completed_rechecks;

#ifdef IR_DIAG_STRUCTURAL
struct traversal { uint64_t calls, elapsed, repeats; struct ir_table seen; };
static struct traversal substitution, occurrence, search;
#endif

static uint64_t now(void)
{
	struct timespec time;
	if (clock_gettime(CLOCK_MONOTONIC, &time)) abort();
	return (uint64_t)time.tv_sec*UINT64_C(1000000000) + (uint64_t)time.tv_nsec;
}

int __real_ir_alpha_equal(const struct ir_term *, const struct ir_term *);
int __wrap_ir_alpha_equal(const struct ir_term *left, const struct ir_term *right)
{
	uint64_t start = now();
	int result = identity_bypass && left == right ? 1 : __real_ir_alpha_equal(left, right);
	uint64_t elapsed = now() - start;
	if (active) {
		++active->alpha_calls; active->alpha_elapsed += elapsed;
		if (left == right) { ++active->self_calls; active->self_elapsed += elapsed; }
		if (elapsed > slow_elapsed) { slow_elapsed = elapsed; slow_left = left; slow_right = right; }
	}
	return result;
}

#ifdef IR_DIAG_STRUCTURAL
const struct ir_term *__real_ir_substitute(struct ir_graph *, const struct ir_term *, size_t, const struct ir_binding *);
const struct ir_term *__wrap_ir_substitute(struct ir_graph *graph, const struct ir_term *term,
	size_t count, const struct ir_binding *bindings)
{
	uint64_t start = now();
	const struct ir_term *result = __real_ir_substitute(graph, term, count, bindings);
	uint64_t elapsed = now() - start;
	if (active) {
		++substitution.calls; substitution.elapsed += elapsed;
		if (count == 1 && bindings) {
			size_t value = (size_t)(uintptr_t)bindings[0].value;
			struct ir_entry *old = ir_table_find(&substitution.seen, term, bindings[0].binder, value);
			if (old && old->first) ++substitution.repeats;
			else if (!ir_table_put(&substitution.seen, term, bindings[0].binder, value, term)) abort();
		}
	}
	return result;
}

int __real_ir_free_occurs(const struct ir_term *, const struct ir_object *);
int __wrap_ir_free_occurs(const struct ir_term *term, const struct ir_object *binder)
{
	uint64_t start = now();
	int result = __real_ir_free_occurs(term, binder);
	uint64_t elapsed = now() - start;
	if (active) {
		++occurrence.calls; occurrence.elapsed += elapsed;
		struct ir_entry *old = ir_table_find(&occurrence.seen, term, binder, 0);
		if (old && old->first) ++occurrence.repeats;
		else if (!ir_table_put(&occurrence.seen, term, binder, 0, term)) abort();
	}
	return result;
}

int __real_ir_proof_find(const struct ir_verifier *, const struct ir_term *,
	int (*)(void *, const struct ir_proof_rule *, const struct ir_term *const *), void *, const struct ir_term **);
int __wrap_ir_proof_find(const struct ir_verifier *verifier, const struct ir_term *certificate,
	int (*select)(void *, const struct ir_proof_rule *, const struct ir_term *const *),
	void *state, const struct ir_term **match)
{
	uint64_t start = now();
	int result = __real_ir_proof_find(verifier, certificate, select, state, match);
	uint64_t elapsed = now() - start;
	if (active) {
		++search.calls; search.elapsed += elapsed;
		struct ir_entry *old = ir_table_find(&search.seen, certificate, NULL, 0);
		if (old && old->first) ++search.repeats;
		else if (!ir_table_put(&search.seen, certificate, NULL, 0, certificate)) abort();
	}
	return result;
}
#endif

static struct bucket *bucket(const char *name)
{
	for (size_t i = 0; i < bucket_count; ++i) if (buckets[i].name == name) return &buckets[i];
	if (bucket_count == sizeof(buckets)/sizeof(*buckets)) abort();
	buckets[bucket_count].name = name;
	return &buckets[bucket_count++];
}

static int reduce(void *state, struct ir_graph *graph, const struct ir_term *term, struct ir_reduction *out)
{
	struct wrapped_rule *wrapper = state;
	struct ir_runtime *runtime = wrapper->runtime;
	const struct ir_term *head = term, *a[3], *work[2];
	while (head->kind == IR_APPLICATION) head = head->as.application.function;
	if (head == runtime->verifier.rule && ir_spine(term, 3, &head, a) &&
		ir_spine(a[0], 2, &head, work) && head == runtime->verifier.pending) {
		struct ir_entry *prior = ir_table_find(&proof_seen, work[0], NULL, 0);
		++proof_calls;
		if (prior && prior->first) ++repeated_proofs;
		else if (!ir_table_put(&proof_seen, work[0], NULL, 0, work[0])) abort();
		prior = ir_table_find(&completed, work[0], NULL, 0);
		if (prior && prior->first) ++completed_rechecks;
		head = work[0];
		while (head->kind == IR_APPLICATION) head = head->as.application.function;
	} else if (head == runtime->verifier.check && ir_spine(term, 1, &head, a)) {
		struct ir_entry *prior = ir_table_find(&check_seen, a[0], NULL, 0);
		++check_calls;
		if (prior && prior->first) ++repeated_checks;
		else if (!ir_table_put(&check_seen, a[0], NULL, 0, a[0])) abort();
	}
	const char *name = head->kind == IR_REFERENCE ? ir_language_name(&runtime->language, head->as.reference) : NULL;
	struct bucket *saved = active;
	active = bucket(name ? name : "unnamed");
	size_t before = ir_graph_term_count(graph);
	uint64_t start = now();
	int result = wrapper->original.reduce(wrapper->original.state, graph, term, out);
	++active->calls; active->elapsed += now() - start;
	active->new_terms += ir_graph_term_count(graph) - before;
	if (result == 1 && wrapper->original.owner == runtime->verifier.rule->as.reference->owner &&
		ir_spine(out->term, 3, &head, a) && head == runtime->verifier.rule) {
		const struct ir_term *memo[3];
		if (ir_spine(a[1], 3, &head, memo) && head == runtime->verifier.premise &&
			!ir_table_put(&completed, memo[1], NULL, 0, memo[2])) abort();
	}
	active = saved; return result;
}

static void count_nodes(const struct ir_term *root)
{
	struct ir_table seen = {0};
	const struct ir_term **stack = NULL;
	size_t capacity = 0, count = 0, lambdas = 0;
	if (!root || !ir_reserve((void **)&stack, &capacity, 1, sizeof(*stack))) abort();
	stack[count++] = root;
	while (count) {
		const struct ir_term *term = stack[--count];
		struct ir_entry *old = ir_table_find(&seen, term, NULL, 0);
		if (old && old->first) continue;
		if (!ir_table_put(&seen, term, NULL, 0, term)) abort();
		if (!ir_reserve((void **)&stack, &capacity, count + 2, sizeof(*stack))) abort();
		if (term->kind == IR_LAMBDA) { ++lambdas; stack[count++] = term->as.lambda.body; }
		else if (term->kind == IR_APPLICATION) {
			stack[count++] = term->as.application.function; stack[count++] = term->as.application.argument;
		}
	}
	fprintf(stderr, "slow_pair left_unique_nodes=%zu lambdas=%zu pointer_equal=%d seconds=%.6f\n",
		seen.count, lambdas, slow_left == slow_right, slow_elapsed/1e9);
	free(stack); free(seen.entries);
}

static int diagnose(void *state, const struct ir_module *input, struct ir_module *output, struct ir_diagnostic *diagnostic)
{
	struct ir_runtime *runtime = state;
	const struct ir_term *term = ir_module_export(input, "probe", 5);
	if (!term) { diagnostic->message = "missing probe"; return 0; }
	size_t count = runtime->verifier.computation_count;
	struct wrapped_rule *states = calloc(count, sizeof(*states));
	struct ir_rule *rules = calloc(count, sizeof(*rules));
	if (!states || !rules) abort();
	for (size_t i = 0; i < count; ++i) {
		states[i] = (struct wrapped_rule){runtime->verifier.computations[i], runtime};
		rules[i] = (struct ir_rule){states[i].original.owner, &states[i], reduce};
	}
	uint64_t budget = 5000;
	const char *configured = getenv("IR_DIAG_STEPS");
	if (configured) budget = strtoull(configured, NULL, 10);
	identity_bypass = getenv("IR_DIAG_IDENTITY") != NULL;
	struct ir_compute work; ir_compute_init(&work, runtime->graph, rules, count, term, IR_WEAK_HEAD);
	struct ir_result_index lookup = {0};
	struct ir_result_index *saved_index = runtime->verifier.active_index;
	runtime->verifier.active_index = &lookup;
	size_t initial_terms = ir_graph_term_count(runtime->graph);
	uint64_t start = now(); ir_compute_advance(&work, budget);
	runtime->verifier.active_index = saved_index;
	fprintf(stderr, "diagnosis steps=%" PRIu64 " status=%d identity=%d seconds=%.6f\n",
		work.steps, work.status, identity_bypass, (now() - start)/1e9);
	fprintf(stderr, "proof_reuse calls=%" PRIu64 " unique=%zu repeated=%" PRIu64
		" check_requests=%" PRIu64 " unique_check_roots=%zu repeated_checks=%" PRIu64 "\n",
		proof_calls, proof_seen.count, repeated_proofs, check_calls, check_seen.count, repeated_checks);
	fprintf(stderr, "completed_facts unique=%zu rechecks=%" PRIu64 "\n", completed.count, completed_rechecks);
	size_t owner_terms = 0;
	for (size_t i = 0; i < bucket_count; ++i) owner_terms += buckets[i].new_terms;
	fprintf(stderr, "graph initial_terms=%zu final_terms=%zu owner_new_terms=%zu\n",
		initial_terms, ir_graph_term_count(runtime->graph), owner_terms);
#ifdef IR_DIAG_STRUCTURAL
	const struct traversal *traversals[] = {&substitution, &occurrence, &search};
	const char *names[] = {"substitution_single_binding", "free_occurrence", "proof_search_root"};
	for (size_t i = 0; i < 3; ++i) {
		fprintf(stderr, "traversal=%s calls=%" PRIu64 " seconds=%.6f unique=%zu repeats=%" PRIu64 "\n",
			names[i], traversals[i]->calls, traversals[i]->elapsed/1e9,
			traversals[i]->seen.count, traversals[i]->repeats);
	}
#endif
	for (size_t i = 0; i < bucket_count; ++i) {
		const struct bucket *b = &buckets[i];
		fprintf(stderr, "operation=%s calls=%" PRIu64 " seconds=%.6f alpha_calls=%" PRIu64
			" alpha_seconds=%.6f self_calls=%" PRIu64 " self_seconds=%.6f new_terms=%zu\n", b->name,
			b->calls, b->elapsed/1e9, b->alpha_calls, b->alpha_elapsed/1e9, b->self_calls, b->self_elapsed/1e9,
			b->new_terms);
	}
	if (slow_left) count_nodes(slow_left);
	int result = ir_module_emit(output, NULL, IR_DEFINITION, "probe", work.term, NULL);
	const struct ir_term *claim = ir_inferred_claim(&runtime->inferred, work.term);
	if (claim) result = result && ir_module_emit(output, NULL, IR_DEFINITION, "certificate", claim, NULL);
	free(lookup.table.entries); free(proof_seen.entries); free(check_seen.entries);
	free(completed.entries);
#ifdef IR_DIAG_STRUCTURAL
	free(substitution.seen.entries); free(occurrence.seen.entries); free(search.seen.entries);
#endif
	free(states); free(rules); return result;
}

int main(int argc, char **argv)
{
	struct ir_runtime runtime; struct ir_elaborator elaborator = {0}; struct ir_compiler compiler = {0};
	if (!ir_runtime_init(&runtime)) return 1;
	int status = 1;
	if (ir_elaborator_init(&elaborator, &runtime) &&
		ir_compiler_init(&compiler, &elaborator.core, &runtime.scalars, 0, NULL) &&
		ir_compiler_profile(&compiler, &runtime.checkpoints))
		status = ir_module_command(argc, argv, &runtime.pi, "untrusted diagnosis", &runtime, diagnose);
	ir_elaborator_destroy(&elaborator); ir_runtime_destroy(&runtime); return status;
}
