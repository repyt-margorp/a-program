#ifndef A_PROGRAM_IR_REWRITE_STORE_H
#define A_PROGRAM_IR_REWRITE_STORE_H

#include <stddef.h>

/* Exact, collision-resolving keys. first must be non-NULL. The table owns only
 * its entry array; all keys/values are borrowed. No semantic equality is used. */
struct ir_entry { const void *first, *second, *value; size_t scope; };
struct ir_table { struct ir_entry *entries; size_t capacity, count; };
struct ir_entry *ir_table_find(const struct ir_table *table,
	const void *first, const void *second, size_t scope);
int ir_table_prepare(struct ir_table *table);
int ir_table_put(struct ir_table *table, const void *first,
	const void *second, size_t scope, const void *value);
/* Drop borrowed entries while retaining allocated capacity. */
void ir_table_clear(struct ir_table *table);
int ir_reserve(void **storage, size_t *capacity, size_t count, size_t size);

#endif
