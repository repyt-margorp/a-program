#include "compute.h"

#include <assert.h>
#include <stdio.h>
#include <time.h>

struct choice {
	const struct ir_term *select, *value;
};

static int reduce_choice(void *state, struct ir_graph *graph, const struct ir_term *term, struct ir_reduction *out)
{
	(void)graph;
	const struct choice *choice = state;
	const struct ir_term *head, *arguments[2];
	if (!ir_spine(term, 2, &head, arguments) || head != choice->select) return 0;
	if (arguments[0] != choice->value) { out->argument = 0; return 2; }
	out->term = arguments[0]; return 1;
}

int main(void)
{
	static const char owner;
	struct ir_graph *graph = ir_graph_create();
	assert(graph);
	const struct ir_object *x = ir_object_create(graph, IR_BINDER, NULL, NULL);
	const struct ir_term *variable = ir_reference(graph, x);
	const struct ir_term *identity = ir_lambda(graph, x, variable);
	const struct ir_term *self = ir_lambda(graph, x, ir_application(graph, variable, variable));
	const struct ir_term *divergent = ir_application(graph, self, self);
	const struct ir_term *spine = variable;
	for (size_t i = 0; i < 40000; ++i) spine = ir_application(graph, spine, divergent);
	assert(spine && divergent);
	const struct ir_term *output = NULL;
	clock_t start = clock();
	assert(ir_compute_step(graph, NULL, 0, spine, IR_WEAK_HEAD, &output) == 0 && !output);
	double seconds = (double)(clock() - start) / CLOCKS_PER_SEC;

	const struct ir_object *operation = ir_object_create(graph, IR_SEMANTIC, &owner, NULL);
	struct choice choice = {ir_reference(graph, operation), variable};
	struct ir_rule rule = {&owner, &choice, reduce_choice};
	const struct ir_term *argument = ir_application(graph, identity, choice.value);
	const struct ir_term *prefix = ir_application(graph, choice.select, argument);
	const struct ir_term *request = ir_application(graph, ir_application(graph, prefix, divergent), divergent);
	const struct ir_term *expected = ir_application(graph, choice.value, divergent);
	struct ir_compute work;
	ir_compute_init(&work, graph, &rule, 1, request, IR_WEAK_HEAD);
	assert(ir_compute_advance(&work, 1) == IR_COMPUTE_PENDING && work.steps == 1);
	const struct ir_term *ready = ir_application(graph, choice.select, choice.value);
	assert(work.term == ir_application(graph, ir_application(graph, ready, divergent), divergent));
	assert(ir_compute_advance(&work, 2) == IR_COMPUTE_DONE && work.steps == 2 && work.term == expected);
	ir_graph_destroy(graph);
	printf("demand spine: 40000 unused divergent arguments, one demanded dependency, and arity-sensitive dispatch passed in %.6f s\n", seconds);
	return 0;
}
