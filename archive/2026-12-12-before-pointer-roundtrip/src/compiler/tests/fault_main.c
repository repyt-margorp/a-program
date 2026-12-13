#include "memory.h"
#include "scalar.h"

#include <stdio.h>
#include <string.h>

/* Linked against the real CLI entry, with no production environment switch or
 * injected evaluator. Only the shared allocator sees this diagnostic scope. */
int ir_test_entry(int, char **);

int main(int argc, char **argv)
{
	uint64_t after;
	if (argc < 2 || !ir_u64_parse(argv[1], strlen(argv[1]), &after) || after > SIZE_MAX) return 90;
	struct ir_memory_scope scope; ir_memory_begin(&scope, (size_t)after);
	int status = ir_test_entry(argc - 1, argv + 1);
	int failed = ir_memory_end(&scope);
	fprintf(stderr, "allocation-test: failed=%d attempts=%zu status=%d\n", failed, scope.attempts, status);
	return status;
}
