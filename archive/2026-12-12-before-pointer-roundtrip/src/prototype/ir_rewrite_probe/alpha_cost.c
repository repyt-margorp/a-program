#include "core.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

/* Structural diagnostic only: preserve reference identities and DAG sharing.
 * Object payloads/owners are unnecessary for Core alpha comparison. */
int main(int argc, char **argv)
{
	assert(argc == 3 || argc == 4);
	int substitute = argc == 4;
	FILE *input = fopen(argv[1], "r"); assert(input);
	size_t objects, count, left, right;
	assert(fscanf(input, "%zu %zu %zu %zu", &objects, &count, &left, &right) == 4);
	assert(objects && count && left < count && right < count);
	struct ir_graph *graph = ir_graph_create(); assert(graph);
	const struct ir_object **keys = calloc(objects, sizeof(*keys));
	const struct ir_term **terms = calloc(count, sizeof(*terms)); assert(keys && terms);
	for (size_t i = 0; i < objects; ++i) {
		keys[i] = ir_object_create(graph, IR_BINDER, NULL, NULL); assert(keys[i]);
	}
	for (size_t i = 0; i < count; ++i) {
		unsigned kind; size_t a, b;
		assert(fscanf(input, "%u %zu %zu", &kind, &a, &b) == 3);
		if (kind == IR_REFERENCE) {
			assert(a < objects); terms[i] = ir_reference(graph, keys[a]);
		} else if (kind == IR_LAMBDA) {
			assert(a < objects && b < i); terms[i] = ir_lambda(graph, keys[a], terms[b]);
		} else {
			assert(kind == IR_APPLICATION && a < i && b < i);
			terms[i] = ir_application(graph, terms[a], terms[b]);
		}
		assert(terms[i]);
	}
	size_t target = 0;
	if (substitute) assert(fscanf(input, "%zu", &target) == 1 && target < objects);
	assert(fclose(input) == 0 && ir_graph_term_count(graph) == count);
	char *end; unsigned long loops = strtoul(argv[2], &end, 10);
	assert(*argv[2] && !*end && loops && loops <= 1000000);
	clock_t start = clock();
	if (substitute) {
		for (unsigned long i = 0; i < loops; ++i)
			assert(ir_substitute(graph, terms[left], 1, &(struct ir_binding){keys[target], terms[right]}));
		printf("{\"terms\":%zu,\"objects\":%zu,\"loops\":%lu,\"new_terms\":%zu,\"cpu_seconds\":%.9f}\n",
			count, objects, loops, ir_graph_term_count(graph) - count, (double)(clock() - start) / CLOCKS_PER_SEC);
	} else {
		int result = ir_alpha_equal(terms[left], terms[right]); assert(result >= 0);
		for (unsigned long i = 0; i < loops; ++i) assert(ir_alpha_equal(terms[left], terms[right]) == result);
		printf("{\"terms\":%zu,\"objects\":%zu,\"loops\":%lu,\"equal\":%d,\"cpu_seconds\":%.9f}\n",
			count, objects, loops, result, (double)(clock() - start) / CLOCKS_PER_SEC);
	}
	free(keys); free(terms); ir_graph_destroy(graph); return 0;
}
