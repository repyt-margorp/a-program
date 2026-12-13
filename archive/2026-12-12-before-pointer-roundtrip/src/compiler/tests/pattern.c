#include "pattern.h"
#include "memory.h"

#include <assert.h>
#include <stdio.h>

static const struct ir_term *key(struct ir_graph *g)
{ return ir_reference(g, ir_object_create(g, IR_BINDER, NULL, NULL)); }

static size_t fault_trial(size_t after)
{
	struct ir_graph *g = ir_graph_create(); assert(g);
	const struct ir_term *h = key(g), *x = key(g), *y = key(g), *a = key(g);
	const struct ir_term *pattern = ir_lambda(g, x->as.reference, ir_application(g, h, x));
	const struct ir_term *actual = ir_lambda(g, y->as.reference, ir_application(g, a, y));
	struct ir_binding binding = {h->as.reference, NULL};
	struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	int status = ir_pattern_match(g, pattern, actual, 1, &h->as.reference, &binding);
	int failed = ir_memory_end(&memory); size_t count = memory.attempts;
	if (after == SIZE_MAX) assert(!failed && status == 1 && binding.value == a);
	else assert(failed && status == -1);
	ir_graph_destroy(g); return count;
}

int main(void)
{
	struct ir_graph *g = ir_graph_create(); assert(g);
	const struct ir_term *h = key(g), *x = key(g), *y = key(g), *a = key(g), *b = key(g);
	struct ir_binding binding = {h->as.reference, NULL};
	const struct ir_term *pattern = ir_lambda(g, x->as.reference, ir_application(g, h, x));
	const struct ir_term *actual = ir_lambda(g, y->as.reference, ir_application(g, a, y));
	assert(ir_pattern_match(g, pattern, actual, 1, &h->as.reference, &binding) == 1 && binding.value == a);
	assert(ir_pattern_match(g, h, b, 1, &h->as.reference, &binding) == 0);
	binding.value = NULL;
	assert(ir_pattern_match(g, ir_lambda(g, x->as.reference, h), ir_lambda(g, y->as.reference, y), 1, &h->as.reference, &binding) == 0);
	binding.value = NULL;
	assert(ir_pattern_match(g, ir_application(g, h, h), ir_application(g, a, b), 1, &h->as.reference, &binding) == 0);
	binding.value = NULL;
	assert(ir_pattern_match(g, h, ir_application(g, h, a), 1, &h->as.reference, &binding) == 0);
	binding.value = NULL;
	assert(ir_pattern_match(g, ir_lambda(g, h->as.reference, h), ir_lambda(g, y->as.reference, y), 1, &h->as.reference, &binding) == 1 && !binding.value);
	assert(ir_pattern_match(g, a, b, 1, &h->as.reference, &binding) == 0);
	pattern = actual = a;
	for (size_t i = 0; i < 1024; ++i) {
		pattern = ir_application(g, pattern, h); actual = ir_application(g, actual, b);
	}
	assert(ir_pattern_match(g, pattern, actual, 1, &h->as.reference, &binding) == 1 && binding.value == b);
	ir_graph_destroy(g);
	size_t count = fault_trial(SIZE_MAX); assert(count);
	for (size_t i = 0; i < count; ++i) fault_trial(i);
	printf("pattern: alpha/scoped one-way holes, nominal keys, repeated conflicts, escaping/cyclic rejection, deep matching and %zu allocation faults passed\n", count);
	return 0;
}
