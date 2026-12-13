#include "runtime.h"
#include "memory.h"

#include <assert.h>
#include <stdio.h>

struct query { const struct ir_term *operation; size_t visits; };
static const char program_owner;

static int select_operation(void *state, const struct ir_proof_rule *rule,
	const struct ir_term *const *arguments)
{
	(void)arguments;
	struct query *query = state;
	++query->visits;
	return rule->operation == query->operation;
}

static int program(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)state; (void)arguments; (void)premises;
	conclusion->sequent = (struct ir_sequent){IR_DATA, verifier->empty_context,
		verifier->empty_context, verifier->no_classifier};
	return 1;
}

static const struct ir_term *shared(struct ir_runtime *r, size_t count)
{
	const struct ir_term *term = r->verifier.proof_empty_context;
	for (size_t i = 0; term && i < count; ++i)
		term = ir_proof(&r->verifier, r->verifier.proof_require, 2,
			(const struct ir_term *[]){term, term});
	assert(term); return term;
}

static size_t allocation_trial(size_t after)
{
	struct ir_runtime r; assert(ir_runtime_init(&r));
	const struct ir_term *term = shared(&r, 256), *match;
	struct query query = {.operation = r.pi_rules.universe};
	struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	int found = ir_proof_find(&r.verifier, term, select_operation, &query, &match);
	int failed = ir_memory_end(&memory);
	if (after == SIZE_MAX) assert(!failed && !found && query.visits == 257);
	else assert(failed && found == -1);
	assert(!match && !r.verifier.active);
	size_t count = memory.attempts;
	assert(ir_runtime_destroy(&r)); return count;
}

int main(void)
{
	struct ir_runtime r; assert(ir_runtime_init(&r));
	const struct ir_term *u0 = ir_universe(&r.pi, "0"), *u1 = ir_universe(&r.pi, "1");
	const struct ir_term *universe = ir_proof(&r.verifier, r.pi_rules.universe, 2,
		(const struct ir_term *[]){r.verifier.proof_empty_context, u0});
	const struct ir_term *root = ir_proof(&r.verifier, r.verifier.proof_require, 2,
		(const struct ir_term *[]){universe, universe}), *match;
	struct query query = {.operation = r.pi_rules.universe};
	assert(ir_proof_find(&r.verifier, root, select_operation, &query, &match) == 1);
	assert(match == universe && query.visits == 2 && !r.verifier.active);
	/* Returned evidence must be found without traversing an unrelated large
	 * guard. This measures actual visited proof nodes, not wall-clock time. */
	const struct ir_term *guard = shared(&r, 4096);
	root = ir_proof(&r.verifier, r.verifier.proof_require, 2,
		(const struct ir_term *[]){guard, universe}); query.visits = 0;
	assert(ir_proof_find(&r.verifier, root, select_operation, &query, &match) == 1);
	assert(match == universe && query.visits == 2);
	/* If the returned branch lacks the requested operation, the guard is
	 * still traversed. Query order is not evidence or guard elimination. */
	root = ir_proof(&r.verifier, r.verifier.proof_require, 2,
		(const struct ir_term *[]){universe, r.verifier.proof_empty_context}); query.visits = 0;
	assert(ir_proof_find(&r.verifier, root, select_operation, &query, &match) == 1);
	assert(match == universe && query.visits == 3);
	/* A match inside an invalid producer is only a proposal. The independent
	 * checker still rejects that producer and its fabricated displayed kind. */
	root = ir_proof(&r.verifier, r.verifier.proof_claim, 5, (const struct ir_term *[]){universe,
		r.verifier.sorts[IR_COMPUTATION_TYPE], r.verifier.empty_context, u0, u1});
	assert(ir_proof_find(&r.verifier, root, select_operation, &query, &match) == 1 && match == universe);
	struct ir_verification *verification = ir_verification_start(&r.verifier, root); assert(verification);
	assert(ir_verification_advance(verification, 10000) == IR_COMPUTE_ERROR);
	ir_verification_destroy(verification);
	/* Raw parameters cannot smuggle apparent dependencies into discovery. */
	root = ir_proof(&r.verifier, r.verifier.proof_claim, 5, (const struct ir_term *[]){
		r.verifier.proof_empty_context, r.verifier.sorts[IR_CONTEXT], r.verifier.empty_context,
		r.verifier.empty_context, universe});
	query.visits = 0;
	assert(!ir_proof_find(&r.verifier, root, select_operation, &query, &match));
	assert(!match && query.visits == 2);
	/* Neither a program nor a malformed partial rule is a premise container. */
	const struct ir_term *op = ir_language_intrinsic(&r.language, "test_find_program_v1", &program_owner);
	assert(op && ir_verifier_program(&r.verifier, op, 1, 1, NULL, program));
	root = ir_proof(&r.verifier, op, 1, &universe); query.visits = 0;
	assert(!ir_proof_find(&r.verifier, root, select_operation, &query, &match) && !query.visits);
	root = ir_application(r.graph, r.verifier.proof_require, universe);
	assert(!ir_proof_find(&r.verifier, root, select_operation, &query, &match) && !query.visits);
	root = shared(&r, 4096); query.visits = 0;
	assert(!ir_proof_find(&r.verifier, root, select_operation, &query, &match));
	assert(query.visits == 4097 && !match);
	assert(ir_runtime_destroy(&r));
	size_t count = allocation_trial(SIZE_MAX); assert(count);
	for (size_t i = 0; i < count; ++i) allocation_trial(i);
	printf("proof-find: logical premise edges, shared DAG visits, raw/program/malformed exclusion, independent producer rejection and %zu allocation faults passed\n", count);
	return 0;
}
