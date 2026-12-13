#include "elaboration_datatype.h"
#include "pattern.h"

#include <stdio.h>

/* Diagnostic replacement for the ordinary specialization translation unit.
 * This observes the same proposals and changes no result or native rule. */
static size_t match_calls, remaining;

static int stats_match(struct ir_graph *graph, const struct ir_term *pattern,
	const struct ir_term *actual, size_t count, const struct ir_object *const *holes,
	struct ir_binding *bindings)
{
	int status = ir_pattern_match(graph, pattern, actual, count, holes, bindings);
	++match_calls; remaining = 0;
	for (size_t i = 0; i < count; ++i) if (!bindings[i].value) ++remaining;
	return status;
}

#define ir_pattern_match stats_match
#define ir_elaboration_datatype_specialize_reduce ordinary_specialize
#include "../../compiler/elaboration_datatype_context.c"
#undef ir_pattern_match
#undef ir_elaboration_datatype_specialize_reduce

int ir_elaboration_datatype_specialize_reduce(struct ir_elaboration_datatype *adapter,
	struct ir_graph *graph, const struct ir_term *term, struct ir_reduction *out)
{
	match_calls = 0; remaining = 0;
	int status = ordinary_specialize(adapter, graph, term, out);
	const struct ir_term *head, *a[5];
	if (ir_spine(term, 5, &head, a) && head == adapter->specialize && status != 2)
		fprintf(stderr, "schema-specialize: status=%d matches=%zu unbound=%zu\n", status, match_calls, remaining);
	return status;
}
