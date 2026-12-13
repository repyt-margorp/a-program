#include "runtime.h"
#include "module_cli.h"
#include "dimension.h"
#include "source_result.h"

static int source(void *state, const struct ir_module *module, const char *path, struct ir_diagnostic *diagnostic)
{
	struct ir_runtime *runtime = state;
	return ir_source_result_save(&runtime->rewriter, module, path, diagnostic);
}

int main(int argc, char **argv)
{
	int status = 1;
	struct ir_runtime runtime;
	struct ir_dimensions dimensions;
	if (ir_runtime_init(&runtime) && ir_dimensions_init(&dimensions, &runtime.language))
		status = ir_module_command(argc, argv, &runtime.pi, "unverified IR", &runtime, NULL, source);
	ir_runtime_destroy(&runtime); return status;
}
