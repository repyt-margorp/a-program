#include "runtime.h"

#include <assert.h>
#include <stdio.h>

static const char tick_owner, program_owner, loop_owner;
struct test_state { struct ir_runtime *runtime; const struct ir_term *loop, *empty, *cons; size_t ticks; };

static const struct ir_term *app(struct ir_runtime *r, const struct ir_term *head, size_t count,
	const struct ir_term *const *arguments)
{
	for (size_t i = 0; head && i < count; ++i) head = ir_application(r->graph, head, arguments[i]);
	return head;
}

static int tick(void *state, struct ir_verifier *v, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)arguments; (void)premises;
	++((struct test_state *)state)->ticks;
	conclusion->sequent = (struct ir_sequent){IR_CONTEXT, v->empty_context, v->empty_context, v->no_classifier}; return 1;
}
static int begin(void *state, struct ir_verifier *v, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)v; (void)premises;
	struct test_state *test = state;
	conclusion->computation = app(test->runtime, test->loop, 1, arguments); return conclusion->computation ? 2 : -1;
}
static int step(void *state, struct ir_graph *graph, const struct ir_term *term, struct ir_reduction *out)
{
	(void)graph;
	struct test_state *test = state;
	struct ir_runtime *r = test->runtime;
	const struct ir_term *head, *a[2], *entry[2];
	if (ir_spine(term, 1, &head, a) && head == test->loop) {
		if (a[0] == test->empty) {
			out->term = ir_sequent_term(&r->verifier, &(struct ir_sequent){IR_DATA, r->verifier.empty_context, test->empty, test->loop});
		} else {
			if (!ir_spine(a[0], 2, &head, entry) || head != test->cons) return -1;
			out->term = app(r, test->cons, 2, (const struct ir_term *[]){entry[1], entry[0]});
		}
		return out->term ? 1 : -1;
	}
	if (!ir_spine(term, 2, &head, a) || head != test->cons) return 0;
	if (!ir_sequent_view(&r->verifier, a[1], NULL)) { out->argument = 1; return 2; }
	out->term = app(r, test->loop, 1, a); return out->term ? 1 : -1;
}

static struct ir_sequent check(struct ir_runtime *r, const struct ir_term *proof, int valid)
{
	struct ir_verification *v = ir_verification_start(&r->verifier, proof); assert(v);
	enum ir_compute_status status = ir_verification_advance(v, 100000);
	assert(status == (valid ? IR_COMPUTE_DONE : IR_COMPUTE_ERROR) && !r->verifier.active_index);
	struct ir_sequent result = {0}; assert(ir_verification_result(v, &result) == valid);
	ir_verification_destroy(v); return result;
}

int main(void)
{
	struct ir_runtime r; assert(ir_runtime_init(&r));
	struct test_state test = {.runtime = &r};
	test.loop = ir_language_intrinsic(&r.language, "test_index_loop_v1", &loop_owner);
	test.empty = ir_language_intrinsic(&r.language, "test_index_empty_v1", &loop_owner);
	test.cons = ir_language_intrinsic(&r.language, "test_index_cons_v1", &loop_owner);
	assert(test.loop && test.empty && test.cons && ir_verifier_compute(&r.verifier, (struct ir_rule){&loop_owner, &test, step}));
	const struct ir_term *t = ir_verifier_register(&r.verifier, "test_index_tick_v1", &tick_owner, 0, 0, &test, tick); assert(t);
	struct ir_sequent ctx = check(&r, t, 1); size_t first = test.ticks; assert(first);
	check(&r, t, 1); assert(test.ticks > first);
	const struct ir_term *u = ir_proof(&r.verifier, r.pi_rules.universe, 2,
		(const struct ir_term *[]){r.verifier.proof_empty_context, ir_universe(&r.pi, "0")});
	struct ir_sequent universe = check(&r, u, 1);
	const struct ir_term *ctx_term = ir_sequent_term(&r.verifier, &ctx), *u_term = ir_sequent_term(&r.verifier, &universe);
	const struct ir_term *m1 = app(&r, r.verifier.premise, 3, (const struct ir_term *[]){r.verifier.empty_results, t, ctx_term});
	const struct ir_term *m2 = app(&r, r.verifier.premise, 3, (const struct ir_term *[]){m1, u, u_term});
	const struct ir_term *other = app(&r, r.verifier.premise, 3, (const struct ir_term *[]){r.verifier.empty_results, u, u_term});
	const struct ir_term *queries[4];
	queries[0] = app(&r, r.verifier.rule, 3, (const struct ir_term *[]){r.verifier.empty_work, m1, t});
	queries[1] = app(&r, r.verifier.rule, 3, (const struct ir_term *[]){r.verifier.empty_work, m2, u});
	queries[2] = app(&r, r.verifier.rule, 3, (const struct ir_term *[]){r.verifier.empty_work, other, u});
	queries[3] = queries[0];
	const struct ir_term *list = test.empty;
	for (size_t i = 4; i; --i) list = app(&r, test.cons, 2, (const struct ir_term *[]){queries[i - 1], list});
	const struct ir_term *op = ir_language_intrinsic(&r.language, "test_index_program_v1", &program_owner);
	assert(op && ir_verifier_program(&r.verifier, op, 1, 0, &test, begin));
	assert(check(&r, ir_proof(&r.verifier, op, 1, &list), 1).kind == IR_DATA);
	/* Rollback/switching cannot retain an entry absent from the requested head. */
	const struct ir_term *missing = app(&r, r.verifier.rule, 3, (const struct ir_term *[]){r.verifier.empty_work, m1, u});
	const struct ir_term *duplicate = app(&r, r.verifier.premise, 3, (const struct ir_term *[]){m1, t, ctx_term});
	const struct ir_term *bad_sequent = app(&r, r.verifier.premise, 3, (const struct ir_term *[]){m1, u, ir_universe(&r.pi, "0")});
	const struct ir_term *bad[] = {missing,
		app(&r, r.verifier.rule, 3, (const struct ir_term *[]){r.verifier.empty_work, duplicate, t}),
		app(&r, r.verifier.rule, 3, (const struct ir_term *[]){r.verifier.empty_work, bad_sequent, u})};
	for (size_t i = 0; i < 3; ++i) {
		list = app(&r, test.cons, 2, (const struct ir_term *[]){bad[i], test.empty});
		list = app(&r, test.cons, 2, (const struct ir_term *[]){queries[1], list});
		check(&r, ir_proof(&r.verifier, op, 1, &list), 0);
	}
	check(&r, queries[0], 0);
	/* Interleaved opaque checks have separate indexes and stable fresh results. */
	struct ir_verification *left = ir_verification_start(&r.verifier, t), *right = ir_verification_start(&r.verifier, u);
	assert(left && right);
	enum ir_compute_status a = IR_COMPUTE_PENDING, b = IR_COMPUTE_PENDING;
	while (a == IR_COMPUTE_PENDING || b == IR_COMPUTE_PENDING) {
		ir_graph_collect_after(r.graph, 1);
		if (a == IR_COMPUTE_PENDING) a = ir_verification_advance(left, 1);
		ir_graph_collect_after(r.graph, 1);
		if (b == IR_COMPUTE_PENDING) b = ir_verification_advance(right, 1);
		assert(!r.verifier.active_index);
	}
	assert(a == IR_COMPUTE_DONE && b == IR_COMPUTE_DONE);
	assert(ir_verification_result(left, &ctx) && ctx.kind == IR_CONTEXT);
	assert(ir_verification_result(right, &universe) && universe.subject == ir_universe(&r.pi, "0"));
	ir_verification_destroy(left); ir_verification_destroy(right);
	assert(ir_runtime_destroy(&r));
	puts("verify-index: exact heads, rollback/switching, rejected malformed/forged data, independent interleaved lifetimes and fresh callbacks passed");
	return 0;
}
