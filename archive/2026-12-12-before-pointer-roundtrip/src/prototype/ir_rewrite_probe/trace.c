#include "runtime.h"
#include "elaborator.h"
#include "compile.h"
#include "module_cli.h"
#include "store.h"

#include <stdio.h>
#include <stdlib.h>

// An untrusted diagnostic step through the existing common engine. This
// records demanded owner operations; it supplies no typing or equality rule.
struct traced_rule {
	struct ir_rule original;
	struct ir_language *language;
	const struct ir_term **failure;
	struct failures *failures;
};
struct failures { const struct ir_term **terms; size_t count, capacity; };

static int trace_reduce(void *state, struct ir_graph *graph,
	const struct ir_term *term, struct ir_reduction *out)
{
	struct traced_rule *trace = state;
	const struct ir_term *head = term;
	size_t arity = 0;
	while (head->kind == IR_APPLICATION) {
		++arity;
		head = head->as.application.function;
	}
	int result = trace->original.reduce ?
		trace->original.reduce(trace->original.state, graph, term, out) : -1;
	const char *name = head->kind == IR_REFERENCE ?
		ir_language_name(trace->language, head->as.reference) : NULL;
	fprintf(stderr, "%s arity=%zu result=%d", name ? name : "<unnamed>", arity, result);
	if (result == 2) fprintf(stderr, " demand=%zu alternative=%d", out->argument, out->invalid != NULL);
	fputc('\n', stderr);
	if (result == -1) {
		*trace->failure = term;
		struct failures *failures = trace->failures;
		if (!ir_reserve((void **)&failures->terms, &failures->capacity, failures->count + 1, sizeof(*failures->terms))) return -2;
		failures->terms[failures->count++] = term;
	}
	return result;
}

static int trace(void *state, const struct ir_module *input,
	struct ir_module *output, struct ir_diagnostic *diagnostic)
{
	struct ir_runtime *runtime = state;
	const struct ir_term *term = ir_module_export(input, "probe", 5);
	if (!term) { diagnostic->message = "missing probe root"; return 0; }
	size_t count = runtime->verifier.computation_count;
	struct traced_rule *states = calloc(count, sizeof(*states));
	struct ir_rule *rules = calloc(count, sizeof(*rules));
	if (!states || !rules) { free(states); free(rules); return 0; }
	const struct ir_term *failure = NULL;
	struct failures failures = {0};
	for (size_t i = 0; i < count; ++i) {
		states[i] = (struct traced_rule){runtime->verifier.computations[i], &runtime->language, &failure, &failures};
		rules[i] = (struct ir_rule){states[i].original.owner, &states[i], trace_reduce};
	}
	const struct ir_term *next = NULL;
	const char *configured = getenv("IR_TRACE_STEPS");
	uint64_t budget = configured ? strtoull(configured, NULL, 10) : 1;
	int result;
	if (budget > 1) {
		struct ir_compute work;
		ir_compute_init(&work, runtime->graph, rules, count, term, IR_WEAK_HEAD);
		ir_compute_advance(&work, budget); next = work.term;
		fprintf(stderr, "diagnostic status=%d steps=%llu failures=%zu\n", work.status, (unsigned long long)work.steps, failures.count);
		result = work.status == IR_COMPUTE_ERROR ? -1 : work.steps ? 1 : 0;
	} else result = ir_compute_step(runtime->graph, rules, count, term, IR_WEAK_HEAD, &next);
	fprintf(stderr, "diagnostic step=%d\n", result);
	free(states); free(rules);
	int saved = 1;
	for (size_t i = 0; saved && i < failures.count; ++i) {
		char *name = ir_graph_allocate(runtime->graph, 64);
		if (!name) { saved = 0; break; }
		snprintf(name, 64, "failure_%zu", i);
		saved = ir_module_emit(output, NULL, IR_DEFINITION, name, failures.terms[i], NULL);
	}
	free(failures.terms);
	if (!saved) return 0;
	/* Save only diagnostic code, never a checked sequent or assurance. */
	if (result == -1 && failure)
		return ir_module_emit(output, NULL, IR_DEFINITION, "probe", failure, NULL);
	return result == 1 && ir_module_emit(output, NULL, IR_DEFINITION, "probe", next, NULL);
}

int main(int argc, char **argv)
{
	struct ir_runtime runtime;
	struct ir_elaborator elaborator = {0};
	struct ir_compiler compiler = {0};
	if (!ir_runtime_init(&runtime)) return 1;
	int status = 1;
	if (ir_elaborator_init(&elaborator, &runtime) &&
		ir_compiler_init(&compiler, &elaborator.core, &runtime.scalars, 0, NULL) &&
		ir_compiler_profile(&compiler, &runtime.checkpoints))
		status = ir_module_command(argc, argv, &runtime.pi, "untrusted diagnostic step",
			&runtime, trace);
	ir_elaborator_destroy(&elaborator); ir_runtime_destroy(&runtime);
	return status;
}
