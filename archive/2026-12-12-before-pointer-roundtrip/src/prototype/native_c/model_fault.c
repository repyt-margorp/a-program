#include "lower.h"
#include "artifact.h"
#include "memory.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

/* Description-only allocation/cleanup test. It never emits C or claims proof
 * admission. Executable tests independently admit complete native artifacts. */
static size_t trial(struct ir_runtime *r, const struct ir_sequent *entry, size_t failure)
{
	size_t before = ir_graph_term_count(r->graph);
	struct nc_program program = {0}; struct ir_memory_scope memory;
	ir_memory_begin(&memory, failure);
	int status = nc_program_init(&program, r) && nc_program_build(&program, entry->subject) && nc_program_list_abi(&program, entry);
	int failed = ir_memory_end(&memory);
	if (failure == SIZE_MAX) assert(status && !failed);
	else assert(!status && failed);
	assert(ir_graph_term_count(r->graph) == before);
	nc_program_destroy(&program); return memory.attempts;
}

int main(int argc, char **argv)
{
	assert(argc == 3);
	struct ir_runtime r; assert(ir_runtime_init(&r));
	struct ir_artifact artifact; ir_artifact_init(&artifact, &r.pi);
	struct ir_diagnostic diagnostic = {0};
	assert(ir_artifact_load(&artifact, argv[1], 0, NULL, &diagnostic));
	struct ir_module *module = ir_artifact_root(&artifact);
	const struct ir_term *selected = ir_module_export(module, argv[2], strlen(argv[2]));
	struct ir_sequent entry; assert(ir_inferred_view(&r.inferred, selected, NULL, &entry));
	size_t count = trial(&r, &entry, SIZE_MAX);
	for (size_t i = 0; i < count; ++i) trial(&r, &entry, i);
	assert(trial(&r, &entry, SIZE_MAX) == count);
	fprintf(stderr, "model allocation failures checked: %zu; retry and input graph preservation passed\n", count);
	ir_artifact_destroy(&artifact); assert(ir_runtime_destroy(&r)); return 0;
}
