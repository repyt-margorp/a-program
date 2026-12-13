#include "module_cli.h"
#include "memory.h"
#include "store.h"
#include "artifact.h"
#include "module_graph.h"

#include <stdlib.h>
#include <string.h>

static int load(struct ir_artifact *artifact, const char *path,
	size_t count, const struct ir_module *const *imports)
{
	struct ir_diagnostic diagnostic;
	if (ir_artifact_load(artifact, path, count, imports, &diagnostic)) return 1;
	fprintf(stderr, "%s:%zu:%zu: %s\n", path, diagnostic.line, diagnostic.column,
		diagnostic.message ? diagnostic.message : "input failure");
	return 0;
}

struct module_roots {
	struct ir_module *input, *output;
	struct ir_module **providers;
	size_t count;
};

static int visit_modules(void *state, int (*visit)(void *, const struct ir_term *), void *work)
{
	struct module_roots *modules = state;
	struct ir_diagnostic d = {0};
	struct ir_module_graph graph = {.scratch = ir_graph_create(), .diagnostic = &d, .visit = visit, .visit_state = work};
	int result = 0;
	if (!graph.scratch || !ir_module_graph_collect(&graph, modules->input) || !ir_module_graph_collect(&graph, modules->output)) goto done;
	for (size_t i = 0; i < modules->count; ++i)
		if (!ir_module_graph_collect(&graph, modules->providers[i])) goto done;
	result = 1;
done:
	ir_module_graph_destroy(&graph); return result;
}

int ir_module_command(int argc, char **argv, struct ir_pi *pi, const char *result_label,
	void *state, int (*transform)(void *, const struct ir_module *, struct ir_module *, struct ir_diagnostic *),
	int (*source)(void *, const struct ir_module *, const char *, struct ir_diagnostic *))
{
	int position = 1, status = 1, source_output = 0, dump = 0;
	struct ir_artifact input; ir_artifact_init(&input, pi);
	struct ir_module output; ir_module_init(&output, pi);
	struct ir_module **providers = NULL;
	struct ir_artifact **bundles = NULL;
	size_t count = 0, capacity = 0;
	size_t bundle_capacity = 0;
	struct ir_root_scope roots = {0};
	struct module_roots modules = {.output = &output};
	while (position < argc) {
		if (!transform && !source_output && !dump && !strcmp(argv[position], "--source")) {
			source_output = 1; ++position; continue;
		}
		if (!transform && !source_output && !dump && !strcmp(argv[position], "--dump")) { dump = 1; ++position; continue; }
		if (position + 1 >= argc || strcmp(argv[position], "--imports")) break;
		if (!ir_reserve((void **)&providers, &capacity, count + 1, sizeof(*providers)) ||
			!ir_reserve((void **)&bundles, &bundle_capacity, count + 1, sizeof(*bundles))) goto done;
		struct ir_artifact *provider = ir_calloc(1, sizeof(*provider));
		if (!provider) goto done;
		ir_artifact_init(provider, pi);
		if (!load(provider, argv[position + 1], count, (const struct ir_module *const *)providers)) {
			ir_artifact_destroy(provider); free(provider); goto done;
		}
		bundles[count] = provider; providers[count++] = ir_artifact_root(provider); position += 2;
	}
	if (argc - position != 2) {
		fprintf(stderr, "usage: %s %s[--imports provider.p-or-a] input.p-or-a output\n",
			argv[0], transform ? "" : "[--source|--dump] "); goto done;
	}
	if (!load(&input, argv[position], count, (const struct ir_module *const *)providers)) goto done;
	modules.input = ir_artifact_root(&input); modules.providers = providers; modules.count = count;
	if (!ir_graph_roots_begin(pi->language->graph, &roots, &modules, visit_modules)) goto done;
	struct ir_diagnostic diagnostic = {0};
	const struct ir_module *saved = modules.input;
	if (transform) {
		if (!transform(state, modules.input, &output, &diagnostic)) {
			fprintf(stderr, "%s: %s\n", argv[position], diagnostic.message ? diagnostic.message : "transformation failed"); goto done;
		}
		saved = &output;
	}
	if (!(source_output ? (source ? source(state, saved, argv[position + 1], &diagnostic)
		: ir_module_source_save(argv[position + 1], saved, &diagnostic))
		: dump ? ir_module_save(argv[position + 1], saved, &diagnostic)
		: ir_artifact_save(argv[position + 1], saved, &diagnostic))) {
		fprintf(stderr, "%s: %s\n", argv[position + 1], diagnostic.message ? diagnostic.message : "output failure"); goto done;
	}
	printf("%s: %zu statements saved\n", result_label, saved->count); status = 0;
done:
	ir_graph_roots_end(&roots);
	ir_module_destroy(&output); ir_artifact_destroy(&input);
	for (size_t i = count; i; --i) { ir_artifact_destroy(bundles[i - 1]); free(bundles[i - 1]); }
	free(bundles); free(providers); return status;
}
