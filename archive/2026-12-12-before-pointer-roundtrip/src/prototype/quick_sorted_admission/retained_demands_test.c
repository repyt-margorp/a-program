#include "compute.h"

#include <assert.h>
#include <stdio.h>

struct fixture {
	const struct ir_term *wait, *outer, *tick, *invalid, *blocked, *fault;
	const struct ir_term *value, *signal, *fallback_head;
	size_t parent_calls;
};

static const struct ir_term *apply2(struct ir_graph *graph, const struct ir_term *head,
	const struct ir_term *first, const struct ir_term *second)
{
	return ir_application(graph, ir_application(graph, head, first), second);
}

static int ready(const void *state, const struct ir_term *term)
{
	return term == ((const struct fixture *)state)->signal;
}

static int outer_ready(const void *state, const struct ir_term *term)
{
	const struct fixture *fixture = state;
	const struct ir_term *head, *arguments[2];
	return ir_spine(term, 2, &head, arguments) && head == fixture->wait && ready(state, arguments[0]);
}

static int reduce(void *state, struct ir_graph *graph, const struct ir_term *term, struct ir_reduction *out)
{
	struct fixture *fixture = state;
	if (term == fixture->invalid) return -1;
	if (term == fixture->blocked) return 3;
	if (term == fixture->fault) return -2;
	const struct ir_term *head, *arguments[2];
	if (ir_spine(term, 1, &head, arguments) && head == fixture->tick) {
		out->term = arguments[0]; return 1;
	}
	if (!ir_spine(term, 2, &head, arguments)) return 0;
	if (head != fixture->wait && head != fixture->outer) return 0;
	++fixture->parent_calls;
	int (*accept)(const void *, const struct ir_term *) = head == fixture->outer ? outer_ready : ready;
	if (accept(fixture, arguments[0])) { out->term = fixture->value; return 1; }
	// This recovery term is absent from the computation's residual.
	out->invalid = ir_application(graph, fixture->fallback_head, arguments[1]);
	return out->invalid ? ir_demand_until(out, 0, accept, fixture) : -2;
}

static void check(struct ir_graph *graph, struct fixture *fixture, const struct ir_rule *rule,
	const struct ir_term *operand, int nested, enum ir_compute_status expected,
	size_t baseline_calls, size_t retained_calls)
{
	int recovers = operand == fixture->invalid;
	for (size_t i = 0; i < 4; ++i) operand = ir_application(graph, fixture->tick, operand);
	const struct ir_term *input = apply2(graph, fixture->wait, operand, fixture->value);
	if (nested) input = apply2(graph, fixture->outer, input, fixture->value);
	assert(input);
	struct ir_compute baseline, retained;
	ir_compute_init(&baseline, graph, rule, 1, input, IR_WEAK_HEAD);
	ir_compute_init(&retained, graph, rule, 1, input, IR_WEAK_HEAD);
	assert(ir_compute_retain_demands(&retained));
	size_t calls[2] = {0};
	for (size_t i = 0; i < 8 && baseline.status == IR_COMPUTE_PENDING; ++i) {
		fixture->parent_calls = 0;
		enum ir_compute_status status = ir_compute_advance(&baseline, 1);
		calls[0] += fixture->parent_calls;
		fixture->parent_calls = 0;
		assert(ir_compute_advance(&retained, 0) == IR_COMPUTE_PENDING && !fixture->parent_calls);
		assert(ir_compute_advance(&retained, 1) == status);
		calls[1] += fixture->parent_calls;
		assert(retained.term == baseline.term && retained.steps == baseline.steps);
		const struct ir_term *roots[] = {fixture->wait, fixture->outer, fixture->tick,
			fixture->invalid, fixture->blocked, fixture->fault, fixture->value, fixture->signal,
			fixture->fallback_head, baseline.term, retained.term};
		assert(ir_graph_collect(graph, sizeof(roots) / sizeof(*roots), roots));
	}
	assert(retained.status == expected && calls[0] == baseline_calls && calls[1] == retained_calls);
	if (expected == IR_COMPUTE_DONE) {
		const struct ir_term *result = recovers ? ir_application(graph, fixture->fallback_head, fixture->value) : fixture->value;
		assert(retained.steps == 5 && retained.term == result);
	} else assert(retained.steps == 4);
	ir_compute_release_demands(&retained);
}

int main(void)
{
	static const char owner;
	struct ir_graph *graph = ir_graph_create();
	assert(graph);
	struct fixture fixture = {0};
	const struct ir_term **operations[] = {&fixture.wait, &fixture.outer, &fixture.tick,
		&fixture.invalid, &fixture.blocked, &fixture.fault};
	for (size_t i = 0; i < sizeof(operations) / sizeof(*operations); ++i) {
		*operations[i] = ir_reference(graph, ir_object_create(graph, IR_SEMANTIC, &owner, NULL));
		assert(*operations[i]);
	}
	fixture.value = ir_reference(graph, ir_object_create(graph, IR_BINDER, NULL, NULL));
	fixture.fallback_head = ir_reference(graph, ir_object_create(graph, IR_BINDER, NULL, NULL));
	fixture.signal = ir_application(graph, fixture.tick, fixture.value);
	assert(fixture.signal && fixture.fallback_head);
	struct ir_rule rule = {&owner, &fixture, reduce};
	check(graph, &fixture, &rule, fixture.signal, 0, IR_COMPUTE_DONE, 5, 2);
	check(graph, &fixture, &rule, fixture.signal, 1, IR_COMPUTE_DONE, 9, 3);
	check(graph, &fixture, &rule, fixture.invalid, 0, IR_COMPUTE_DONE, 5, 1);
	check(graph, &fixture, &rule, fixture.blocked, 0, IR_COMPUTE_BLOCKED, 5, 1);
	check(graph, &fixture, &rule, fixture.fault, 0, IR_COMPUTE_FAULT, 5, 1);
	check(graph, &fixture, &rule, fixture.fallback_head, 0, IR_COMPUTE_BLOCKED, 5, 1);
	ir_graph_destroy(graph);
	puts("retained demands: exact one-step traces, parent calls 5 to 2, nested readiness, collection, recovery, blocking and faults passed");
	return 0;
}
