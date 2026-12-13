#include "memory.h"

#include <stdlib.h>

static _Thread_local struct ir_memory_scope *current;

void ir_memory_begin(struct ir_memory_scope *scope, size_t failure_after)
{
	*scope = (struct ir_memory_scope){.parent = current, .until_failure = failure_after};
	current = scope;
}

int ir_memory_end(struct ir_memory_scope *scope)
{
	if (current != scope) return -1;
	current = scope->parent; return scope->failed;
}

void ir_memory_fail(void)
{
	for (struct ir_memory_scope *scope = current; scope; scope = scope->parent) scope->failed = 1;
}

static int attempt(void)
{
	int allowed = 1;
	for (struct ir_memory_scope *scope = current; scope; scope = scope->parent) {
		if (scope->attempts != SIZE_MAX) ++scope->attempts;
		if (!scope->until_failure) { allowed = 0; scope->until_failure = SIZE_MAX; }
		else if (scope->until_failure != SIZE_MAX) --scope->until_failure;
	}
	if (!allowed) ir_memory_fail();
	return allowed;
}

void *ir_malloc(size_t size)
{
	if (!attempt()) return NULL;
	void *result = malloc(size ? size : 1);
	if (!result) ir_memory_fail();
	return result;
}

void *ir_calloc(size_t count, size_t size)
{
	if (!attempt()) return NULL;
	if (count && size > SIZE_MAX / count) { ir_memory_fail(); return NULL; }
	void *result = calloc(count && size ? count : 1, count && size ? size : 1);
	if (!result) ir_memory_fail();
	return result;
}

void *ir_realloc(void *storage, size_t size)
{
	if (!attempt()) return NULL;
	void *result = realloc(storage, size ? size : 1);
	if (!result) ir_memory_fail();
	return result;
}
