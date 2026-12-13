#include "elaboration_match.h"
#include "memory.h"
#include "scalar.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

int ir_test_entry(int, char **);
int __real_ir_elaboration_match_refine_reduce(struct ir_elaboration_match *, struct ir_graph *,
	const struct ir_term *, struct ir_reduction *);
int __real_ir_elaboration_match_hint_reduce(struct ir_elaboration_match *, struct ir_graph *,
	const struct ir_term *, struct ir_reduction *);

static const char *requested;
static uint64_t selected, counters[3];
static size_t limit;
static const char *const phases[] = {"refine", "refine-code", "hint"};

/* Scope only the real selected builder call. The source evaluator and native
 * verification are unchanged, and nominal output must match the regular CLI. */
static int invoke(size_t phase, int (*reduce)(struct ir_elaboration_match *, struct ir_graph *,
	const struct ir_term *, struct ir_reduction *), struct ir_elaboration_match *owner,
	struct ir_graph *graph, const struct ir_term *term, struct ir_reduction *out)
{
	uint64_t ordinal = ++counters[phase];
	int all = !strcmp(requested, "all");
	if (!all && strcmp(requested, phases[phase])) return reduce(owner, graph, term, out);
	struct ir_memory_scope scope;
	ir_memory_begin(&scope, !all && selected == ordinal ? limit : SIZE_MAX);
	int status = reduce(owner, graph, term, out);
	int failed = ir_memory_end(&scope);
	if (scope.attempts || failed)
		fprintf(stderr, "builder-fault: phase=%s invocation=%" PRIu64 " failed=%d attempts=%zu status=%d\n",
			phases[phase], ordinal, failed, scope.attempts, status);
	if (failed) { *out = (struct ir_reduction){0}; return -2; }
	return status;
}

int __wrap_ir_elaboration_match_refine_reduce(struct ir_elaboration_match *owner, struct ir_graph *graph,
	const struct ir_term *term, struct ir_reduction *out)
{
	const struct ir_term *head, *arguments[7];
	if (ir_spine(term, 6, &head, arguments) && head == owner->refine)
		return invoke(0, __real_ir_elaboration_match_refine_reduce, owner, graph, term, out);
	if (ir_spine(term, 7, &head, arguments) && head == owner->refine_code)
		return invoke(1, __real_ir_elaboration_match_refine_reduce, owner, graph, term, out);
	return __real_ir_elaboration_match_refine_reduce(owner, graph, term, out);
}

int __wrap_ir_elaboration_match_hint_reduce(struct ir_elaboration_match *owner, struct ir_graph *graph,
	const struct ir_term *term, struct ir_reduction *out)
{
	const struct ir_term *head, *arguments[8];
	if ((ir_spine(term, 8, &head, arguments) || ir_spine(term, 7, &head, arguments)) && head == owner->hint_branch)
		return invoke(2, __real_ir_elaboration_match_hint_reduce, owner, graph, term, out);
	return __real_ir_elaboration_match_hint_reduce(owner, graph, term, out);
}

int main(int argc, char **argv)
{
	uint64_t after;
	if (argc < 6 || !ir_u64_parse(argv[2], strlen(argv[2]), &selected) ||
		!ir_u64_parse(argv[3], strlen(argv[3]), &after) || after > SIZE_MAX) return 90;
	requested = argv[1]; limit = (size_t)after;
	if (strcmp(requested, "all") && strcmp(requested, "refine") &&
		strcmp(requested, "refine-code") && strcmp(requested, "hint")) return 90;
	return ir_test_entry(argc - 3, argv + 3);
}
