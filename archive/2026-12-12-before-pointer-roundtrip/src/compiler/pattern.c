#include "pattern.h"
#include "store.h"

#include <stdlib.h>

struct pair { const struct ir_term *pattern, *actual; };

int ir_pattern_match(struct ir_graph *graph, const struct ir_term *pattern, const struct ir_term *actual,
	size_t hole_count, const struct ir_object *const *holes, struct ir_binding *bindings)
{
	struct pair *work = NULL;
	const struct ir_object **bound = NULL;
	size_t count = 0, capacity = 0, bound_count = 0, bound_capacity = 0;
	int status = -1;
	if (!ir_reserve((void **)&work, &capacity, 1, sizeof(*work))) goto done;
	work[count++] = (struct pair){pattern, actual};
	while (count) {
		struct pair pair = work[--count];
		size_t hole = hole_count;
		for (size_t i = 0; i < hole_count; ++i)
			if (ir_reference_is(pair.pattern, holes[i])) { hole = i; break; }
		if (hole != hole_count) {
			if (bindings[hole].value) {
				int equal = ir_alpha_equal(bindings[hole].value, pair.actual);
				if (equal != 1) { status = equal < 0 ? -1 : 0; goto done; }
			} else {
				for (size_t i = 0; i < hole_count + bound_count; ++i) {
					const struct ir_object *key = i < hole_count ? holes[i] : bound[i - hole_count];
					int occurs = ir_free_occurs(pair.actual, key);
					if (occurs) { status = occurs < 0 ? -1 : 0; goto done; }
				}
				bindings[hole] = (struct ir_binding){holes[hole], pair.actual};
			}
			continue;
		}
		if (pair.pattern->kind != pair.actual->kind) { status = 0; goto done; }
		int closed = 1;
		for (size_t i = 0; closed && i < hole_count; ++i) {
			int occurs = ir_free_occurs(pair.pattern, holes[i]);
			if (occurs < 0) goto done;
			if (occurs) closed = 0;
		}
		if (closed) {
			int equal = ir_alpha_equal(pair.pattern, pair.actual);
			if (equal != 1) { status = equal < 0 ? -1 : 0; goto done; }
			continue;
		}
		if (pair.pattern->kind == IR_REFERENCE) { status = 0; goto done; }
		if (pair.pattern->kind == IR_APPLICATION) {
			if (!ir_reserve((void **)&work, &capacity, count + 2, sizeof(*work))) goto done;
			work[count++] = (struct pair){pair.pattern->as.application.argument, pair.actual->as.application.argument};
			work[count++] = (struct pair){pair.pattern->as.application.function, pair.actual->as.application.function};
		} else {
			if (!ir_reserve((void **)&bound, &bound_capacity, bound_count + 1, sizeof(*bound))) goto done;
			const struct ir_object *key = ir_object_create(graph, IR_BINDER, NULL, NULL);
			const struct ir_term *value = key ? ir_reference(graph, key) : NULL;
			const struct ir_term *left = value ? ir_substitute(graph, pair.pattern->as.lambda.body, 1,
				&(struct ir_binding){pair.pattern->as.lambda.binder, value}) : NULL;
			const struct ir_term *right = value ? ir_substitute(graph, pair.actual->as.lambda.body, 1,
				&(struct ir_binding){pair.actual->as.lambda.binder, value}) : NULL;
			if (!left || !right || !ir_reserve((void **)&work, &capacity, count + 1, sizeof(*work))) goto done;
			bound[bound_count++] = key; work[count++] = (struct pair){left, right};
		}
	}
	status = 1;
done:
	free(work); free(bound); return status;
}
