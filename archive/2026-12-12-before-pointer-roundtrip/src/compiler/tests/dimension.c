#include "dimension.h"
#include "module.h"

#include <assert.h>
#include <string.h>

int main(void)
{
	struct ir_graph *graph = ir_graph_create();
	struct ir_language language;
	ir_language_init(&language, graph);
	struct ir_dimensions dimensions;
	assert(graph && ir_dimensions_init(&dimensions, &language));
	const struct ir_term *maps[512];
	size_t count = 0;
	for (size_t source = 0; source <= 3; ++source) {
		for (size_t target = 0; target <= 3; ++target) {
			size_t combinations = 1;
			for (size_t i = 0; i < target; ++i) combinations *= source + 2;
			for (size_t code = 0; code < combinations; ++code) {
				size_t coordinates[3], remaining = code;
				for (size_t i = 0; i < target; ++i) { coordinates[i] = remaining % (source + 2); remaining /= source + 2; }
				const struct ir_term *map = ir_dimension_map(&dimensions, source, target, coordinates);
				if (map) { assert(count < 512); maps[count++] = map; }
			}
		}
	}
	size_t pairs = 0;
	for (size_t i = 0; i < count; ++i) {
		const struct ir_dimension *a = ir_dimension_view(maps[i]);
		assert(ir_dimension_compose(&dimensions, ir_dimension_identity(&dimensions, a->target), maps[i]) == maps[i]);
		assert(ir_dimension_compose(&dimensions, maps[i], ir_dimension_identity(&dimensions, a->source)) == maps[i]);
		const struct ir_term *inverse = ir_dimension_inverse(&dimensions, maps[i]);
		if (inverse) {
			assert(ir_dimension_inverse(&dimensions, inverse) == maps[i]);
			assert(ir_dimension_compose(&dimensions, maps[i], inverse) == ir_dimension_identity(&dimensions, a->source));
		}
		for (size_t j = 0; j < count; ++j) {
			const struct ir_dimension *b = ir_dimension_view(maps[j]);
			const struct ir_term *composition = ir_dimension_compose(&dimensions, maps[i], maps[j]);
			assert((composition != NULL) == (a->source == b->target));
			if (!composition) continue;
			++pairs;
			for (size_t k = 0; k < count; k += 19) {
				const struct ir_dimension *c = ir_dimension_view(maps[k]);
				if (b->source != c->target) continue;
				assert(ir_dimension_compose(&dimensions, composition, maps[k]) ==
					ir_dimension_compose(&dimensions, maps[i], ir_dimension_compose(&dimensions, maps[j], maps[k])));
			}
		}
	}
	size_t repeated[] = {2, 2}, escaped[] = {3};
	assert(!ir_dimension_map(&dimensions, 1, 2, repeated));
	assert(!ir_dimension_map(&dimensions, 1, 1, escaped));
	assert(!ir_language_resolve(&language, "D_1_2_2_2", 9));
	assert(!ir_language_resolve(&language, "D_01_0", 6));
	const struct ir_term *id = ir_dimension_identity(&dimensions, 3);
	const struct ir_object *x = ir_object_create(graph, IR_BINDER, NULL, NULL);
	const struct ir_term *beta = ir_application(graph, ir_lambda(graph, x, ir_reference(graph, x)), id);
	const struct ir_term *request = ir_application(graph, ir_application(graph, dimensions.compose, beta), id);
	struct ir_rule rule = ir_dimension_rule(&dimensions);
	struct ir_compute work;
	ir_compute_init(&work, graph, &rule, 1, request, IR_WEAK_HEAD);
	assert(ir_compute_advance(&work, 3) == IR_COMPUTE_DONE && work.steps == 2 && work.term == id);
	struct ir_pi pi;
	assert(ir_pi_init(&pi, &language));
	struct ir_module module;
	ir_module_init(&module, &pi);
	const char *source = "main := #dimension_inverse #D_3_3_4_2_3;";
	struct ir_diagnostic diagnostic;
	assert(ir_module_read(&module, source, strlen(source), 0, NULL, &diagnostic));
	ir_compute_init(&work, graph, &rule, 1, ir_module_export(&module, "main", 4), IR_WEAK_HEAD);
	assert(ir_compute_advance(&work, 2) == IR_COMPUTE_DONE && work.steps == 1);
	assert(ir_dimension_compose(&dimensions, work.term,
		ir_language_resolve(&language, "D_3_3_4_2_3", 11)) == id);
	ir_module_destroy(&module); ir_language_destroy(&language); ir_graph_destroy(graph);
	printf("dimension: %zu maps, %zu composable pairs, identities/inverses/associativity and common-driver contraction passed\n", count, pairs);
	return 0;
}
