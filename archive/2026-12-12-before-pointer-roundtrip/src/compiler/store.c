#include "store.h"
#include "memory.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static size_t hash(const void *first, const void *second, size_t scope)
{
	uint64_t value = (uintptr_t)first;
	value ^= (uintptr_t)second + UINT64_C(0x9e3779b97f4a7c15) + (value << 6) + (value >> 2);
	value ^= scope + UINT64_C(0x9e3779b97f4a7c15) + (value << 6) + (value >> 2);
	value ^= value >> 30;
	value *= UINT64_C(0xbf58476d1ce4e5b9);
	return (size_t)(value ^ (value >> 27));
}

struct ir_entry *ir_table_find(const struct ir_table *table,
	const void *first, const void *second, size_t scope)
{
	if (!table->capacity) return NULL;
	size_t index = hash(first, second, scope) & (table->capacity - 1);
	while (table->entries[index].first) {
		struct ir_entry *entry = &table->entries[index];
		if (entry->first == first && entry->second == second && entry->scope == scope) return entry;
		index = (index + 1) & (table->capacity - 1);
	}
	return &table->entries[index];
}

int ir_table_prepare(struct ir_table *table)
{
	if (table->count < table->capacity / 2) return 1;
	size_t capacity = table->capacity ? table->capacity * 2 : 64;
	if (capacity < table->capacity || capacity > SIZE_MAX / sizeof(struct ir_entry)) { ir_memory_fail(); return 0; }
	struct ir_table replacement = {.entries = ir_calloc(capacity, sizeof(struct ir_entry)), .capacity = capacity};
	if (!replacement.entries) return 0;
	for (size_t i = 0; i < table->capacity; ++i) {
		struct ir_entry entry = table->entries[i];
		if (entry.first) *ir_table_find(&replacement, entry.first, entry.second, entry.scope) = entry;
	}
	replacement.count = table->count;
	free(table->entries);
	*table = replacement;
	return 1;
}

int ir_table_put(struct ir_table *table, const void *first, const void *second,
	size_t scope, const void *value)
{
	if (!first || !ir_table_prepare(table)) return 0;
	struct ir_entry *entry = ir_table_find(table, first, second, scope);
	if (!entry->first) ++table->count;
	*entry = (struct ir_entry){first, second, value, scope};
	return 1;
}

void ir_table_clear(struct ir_table *table)
{
	if (table->capacity) memset(table->entries, 0, table->capacity*sizeof(*table->entries));
	table->count = 0;
}

int ir_reserve(void **storage, size_t *capacity, size_t count, size_t size)
{
	if (!size) return 0;
	if (count <= *capacity) return 1;
	size_t next = *capacity ? *capacity : 32;
	while (next < count) {
		if (next > SIZE_MAX / 2) { ir_memory_fail(); return 0; }
		next *= 2;
	}
	if (next > SIZE_MAX / size) { ir_memory_fail(); return 0; }
	void *grown = ir_realloc(*storage, next * size);
	if (!grown) return 0;
	*storage = grown;
	*capacity = next;
	return 1;
}
