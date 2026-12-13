#include "source_rebuild.h"
#include "memory.h"
#include "scalar.h"

#include <stdio.h>
#include <string.h>

int ir_test_entry(int, char **);
int __real_ir_module_source_read(struct ir_module *, const struct ir_source_view *,
	size_t, const struct ir_module *const *, struct ir_diagnostic *);
const struct ir_term *__real_ir_compile_source_restart(struct ir_compiler *,
	const struct ir_term *, const struct ir_source_view *, struct ir_module *, struct ir_diagnostic *);

static const char *phase;
static size_t limit;

int __wrap_ir_module_source_read(struct ir_module *output, const struct ir_source_view *source,
	size_t count, const struct ir_module *const *imports, struct ir_diagnostic *diagnostic)
{
	if (strcmp(phase, "parse")) return __real_ir_module_source_read(output, source, count, imports, diagnostic);
	struct ir_memory_scope scope; ir_memory_begin(&scope, limit);
	int result = __real_ir_module_source_read(output, source, count, imports, diagnostic);
	int failed = ir_memory_end(&scope);
	fprintf(stderr, "rebuild-fault: phase=parse failed=%d attempts=%zu result=%d\n", failed, scope.attempts, result);
	return result;
}

const struct ir_term *__wrap_ir_compile_source_restart(struct ir_compiler *compiler,
	const struct ir_term *plan, const struct ir_source_view *source,
	struct ir_module *output, struct ir_diagnostic *diagnostic)
{
	if (strcmp(phase, "restart")) return __real_ir_compile_source_restart(compiler, plan, source, output, diagnostic);
	struct ir_memory_scope scope; ir_memory_begin(&scope, limit);
	const struct ir_term *result = __real_ir_compile_source_restart(compiler, plan, source, output, diagnostic);
	int failed = ir_memory_end(&scope);
	fprintf(stderr, "rebuild-fault: phase=restart failed=%d attempts=%zu result=%d\n", failed, scope.attempts, result != NULL);
	return result;
}

int main(int argc, char **argv)
{
	uint64_t after;
	if (argc < 5 || !ir_u64_parse(argv[2], strlen(argv[2]), &after) || after > SIZE_MAX) return 90;
	phase = argv[1]; limit = (size_t)after;
	if (strcmp(phase, "parse") && strcmp(phase, "restart")) return 90;
	return ir_test_entry(argc - 2, argv + 2);
}
