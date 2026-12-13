#include "natural.h"
#include "core.h"
#include "memory.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct ir_natural read(const char *text)
{
	struct ir_natural value;
	assert(ir_natural_read(text, strlen(text), &value)); return value;
}

static size_t allocations(size_t after)
{
	struct ir_graph *graph = ir_graph_create(); assert(graph);
	char digits[4097]; memset(digits, '9', sizeof(digits) - 1); digits[sizeof(digits) - 1] = 0;
	struct ir_natural input = read(digits);
	struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	const struct ir_natural *copy = ir_natural_copy(graph, &input);
	const struct ir_natural *next = copy ? ir_natural_successor(graph, copy) : NULL;
	int failed = ir_memory_end(&memory); size_t count = memory.attempts;
	if (after == SIZE_MAX) {
		assert(!failed && copy && next && next->length == 4097 && next->digits[0] == '1');
	} else assert(failed == 1 && !next);
	for (size_t i = 0; i < 4096; ++i) assert(digits[i] == '9');
	ir_graph_destroy(graph); return count;
}

int main(void)
{
	const char *bad[] = {"", "00", "01", "+1", "-1", "1_0", " 1", "1 ", "1.0", "1x", "x"};
	for (size_t i = 0; i < sizeof(bad)/sizeof(*bad); ++i) {
		struct ir_natural output = {"unchanged", 9};
		assert(!ir_natural_read(bad[i], strlen(bad[i]), &output));
		assert(!strcmp(output.digits, "unchanged") && output.length == 9);
	}
	assert(!ir_natural_read(NULL, 1, NULL));
	assert(!ir_natural_read("1\0", 2, NULL));
	struct ir_graph *graph = ir_graph_create(); assert(graph);
	const char *before[] = {"0", "8", "9", "99", "120099", "18446744073709551615", "9999999999999999999999999999999999999999"};
	const char *after[] = {"1", "9", "10", "100", "120100", "18446744073709551616", "10000000000000000000000000000000000000000"};
	for (size_t i = 0; i < sizeof(before)/sizeof(*before); ++i) {
		struct ir_natural input = read(before[i]);
		const struct ir_natural *copy = ir_natural_copy(graph, &input), *next = ir_natural_successor(graph, &input);
		assert(copy && next && copy->digits != input.digits && !strcmp(copy->digits, input.digits));
		assert(next->length == strlen(after[i]) && !strcmp(next->digits, after[i]));
		assert(ir_natural_compare(&input, next) == -1 && ir_natural_compare(next, &input) == 1);
		assert(!ir_natural_compare(&input, copy) && ir_natural_max(&input, next) == next);
		assert(ir_natural_max(next, &input) == next && ir_natural_max(&input, copy) == &input);
	}
	/* Compare all small pairs to a word oracle, without sharing decimal logic. */
	for (uint64_t i = 0; i < 128; ++i) {
		const struct ir_natural *a = ir_natural_from_u64(graph, i), *next = ir_natural_successor(graph, a);
		uint64_t value;
		assert(a && next && ir_natural_to_u64(a, &value) && value == i);
		assert(ir_natural_to_u64(next, &value) && value == i + 1);
		for (uint64_t j = 0; j < 128; ++j) {
			const struct ir_natural *b = ir_natural_from_u64(graph, j); assert(b);
			assert(ir_natural_compare(a, b) == (i > j) - (i < j));
		}
	}
	const struct ir_natural *maximum = ir_natural_from_u64(graph, UINT64_MAX); uint64_t word = 0;
	assert(maximum && ir_natural_to_u64(maximum, &word) && word == UINT64_MAX);
	const struct ir_natural *beyond = ir_natural_successor(graph, maximum); word = 17;
	assert(beyond && !ir_natural_to_u64(beyond, &word) && word == 17);
	char huge[4097]; memset(huge, '9', 4096); huge[4096] = 0;
	struct ir_natural input = read(huge); beyond = ir_natural_successor(graph, &input);
	assert(beyond && beyond->length == 4097 && beyond->digits[0] == '1' && !beyond->digits[4097]);
	for (size_t i = 1; i < beyond->length; ++i) assert(beyond->digits[i] == '0');
	assert(!ir_natural_to_u64(beyond, NULL));
	ir_graph_destroy(graph);
	size_t count = allocations(SIZE_MAX); assert(count);
	for (size_t i = 0; i < count; ++i) allocations(i);
	printf("natural: canonical decimals, 16384 ordered pairs, unbounded successor, checked word conversion and %zu allocation faults passed\n", count);
	return 0;
}
