#ifndef __MEMORY_H__
#define __MEMORY_H__

#include <stddef.h>
#include <stdint.h>

/* Temporary host diagnostics, not language data or proof authority. Scopes
 * nest in one thread and must end in reverse order. SIZE_MAX disables fault
 * injection; a finite value fails one allocation after that many attempts.
 * Every failed allocation marks all enclosing scopes. Standard free applies
 * to every returned pointer; realloc failure preserves the original pointer. */
struct ir_memory_scope {
	struct ir_memory_scope *parent;
	size_t until_failure, attempts;
	int failed;
};
void ir_memory_begin(struct ir_memory_scope *, size_t failure_after);
int ir_memory_end(struct ir_memory_scope *);
void ir_memory_fail(void);
void *ir_malloc(size_t);
void *ir_calloc(size_t count, size_t size);
void *ir_realloc(void *, size_t);

#endif
