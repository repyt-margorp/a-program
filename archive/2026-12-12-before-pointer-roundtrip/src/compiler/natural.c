#include "natural.h"
#include "core.h"
#include "memory.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

int ir_natural_read(const char *text, size_t length, struct ir_natural *out)
{
	if (!text || !length || (length > 1 && text[0] == '0')) return 0;
	for (size_t i = 0; i < length; ++i) if (text[i] < '0' || text[i] > '9') return 0;
	if (out) *out = (struct ir_natural){text, length};
	return 1;
}

int ir_natural_compare(const struct ir_natural *left, const struct ir_natural *right)
{
	if (left->length != right->length) return left->length > right->length ? 1 : -1;
	int result = memcmp(left->digits, right->digits, left->length);
	return (result > 0) - (result < 0);
}

const struct ir_natural *ir_natural_max(const struct ir_natural *left, const struct ir_natural *right)
{
	return ir_natural_compare(left, right) >= 0 ? left : right;
}

static struct ir_natural *allocate(struct ir_graph *graph, size_t length)
{
	if (length > SIZE_MAX - sizeof(struct ir_natural) - 1) { ir_memory_fail(); return NULL; }
	struct ir_natural *value = ir_graph_allocate(graph, sizeof(*value) + length + 1);
	if (!value) return NULL;
	char *digits = (char *)(value + 1);
	*value = (struct ir_natural){digits, length}; digits[length] = 0;
	return value;
}

const struct ir_natural *ir_natural_copy(struct ir_graph *graph, const struct ir_natural *input)
{
	struct ir_natural *value = allocate(graph, input->length);
	if (value) memcpy((char *)value->digits, input->digits, input->length);
	return value;
}

const struct ir_natural *ir_natural_successor(struct ir_graph *graph, const struct ir_natural *input)
{
	size_t carry = input->length;
	while (carry && input->digits[carry - 1] == '9') --carry;
	if (!carry && input->length == SIZE_MAX) { ir_memory_fail(); return NULL; }
	struct ir_natural *value = allocate(graph, input->length + !carry);
	if (!value) return NULL;
	char *digits = (char *)value->digits;
	if (!carry) {
		digits[0] = '1'; memset(digits + 1, '0', input->length);
	} else {
		memcpy(digits, input->digits, input->length);
		++digits[carry - 1]; memset(digits + carry, '0', input->length - carry);
	}
	return value;
}

const struct ir_natural *ir_natural_from_u64(struct ir_graph *graph, uint64_t number)
{
	char digits[21];
	int length = snprintf(digits, sizeof(digits), "%" PRIu64, number);
	if (length < 1 || (size_t)length >= sizeof(digits)) return NULL;
	return ir_natural_copy(graph, &(struct ir_natural){digits, (size_t)length});
}

int ir_natural_to_u64(const struct ir_natural *natural, uint64_t *out)
{
	uint64_t value = 0;
	for (size_t i = 0; i < natural->length; ++i) {
		unsigned digit = (unsigned)(natural->digits[i] - '0');
		if (value > (UINT64_MAX - digit) / 10) return 0;
		value = value * 10 + digit;
	}
	if (out) *out = value;
	return 1;
}
