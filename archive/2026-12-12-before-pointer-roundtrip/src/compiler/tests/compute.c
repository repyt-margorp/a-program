#include "compute.h"
#include "module.h"
#include "memory.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

static const char test_owner;
struct operations {
	const struct ir_term *first, *demand, *value, *recover, *bad, *fault, *block, *alloc_bad;
};

static void init_operations(struct ir_graph *graph, struct operations *ops)
{
	const struct ir_term **slots[] = {&ops->first, &ops->demand, &ops->value, &ops->recover,
		&ops->bad, &ops->fault, &ops->block, &ops->alloc_bad};
	for (size_t i = 0; i < sizeof(slots)/sizeof(*slots); ++i) {
		*slots[i] = ir_reference(graph, ir_object_create(graph, IR_SEMANTIC, &test_owner, NULL));
		assert(*slots[i]);
	}
}

static int reduce(void *state, struct ir_graph *graph, const struct ir_term *term, struct ir_reduction *out)
{
	(void)graph;
	struct operations *ops = state;
	if (term == ops->bad) return -1;
	if (term == ops->fault) return -2;
	if (term == ops->block) return 3;
	if (term == ops->alloc_bad) { void *storage = ir_malloc(8); free(storage); return -1; }
	const struct ir_term *head, *arguments[2];
	if (!ir_spine(term, 2, &head, arguments)) return 0;
	if (head == ops->first) { out->term = arguments[0]; return 1; }
	if (head == ops->demand) {
		if (arguments[0] == ops->value) { out->term = arguments[1]; return 1; }
		out->argument = 0; return 2;
	}
	if (head == ops->recover) {
		if (arguments[0] == ops->value) { out->term = arguments[0]; return 1; }
		out->argument = 0; out->invalid = arguments[1]; return 2;
	}
	return 0;
}

static const struct ir_term *apply2(struct ir_graph *graph, const struct ir_term *f,
	const struct ir_term *a, const struct ir_term *b)
{
	return ir_application(graph, ir_application(graph, f, a), b);
}

static size_t recovery_fault(size_t after)
{
	struct ir_graph *graph = ir_graph_create(); assert(graph);
	struct operations ops; init_operations(graph, &ops);
	struct ir_rule rule = {&test_owner, &ops, reduce};
	const struct ir_term *input = ir_application(graph, ops.value,
		apply2(graph, ops.recover, ops.alloc_bad, ops.value));
	assert(input);
	const struct ir_term *output = input;
	struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	int status = ir_compute_step(graph, &rule, 1, input, IR_NORMAL_FORM, &output);
	int failed = ir_memory_end(&memory);
	if (after == SIZE_MAX) assert(!failed && status == 1 && output != input);
	else assert(failed && status == -2 && output == input);
	size_t count = memory.attempts; ir_graph_destroy(graph); return count;
}

int main(void)
{
	struct ir_graph *graph = ir_graph_create();
	const struct ir_object *x = ir_object_create(graph, IR_BINDER, NULL, NULL);
	const struct ir_term *vx = ir_reference(graph, x), *id = ir_lambda(graph, x, vx);
	const struct ir_term *self = ir_lambda(graph, x, ir_application(graph, vx, vx));
	const struct ir_term *omega = ir_application(graph, self, self);
	struct operations ops = {0};
	init_operations(graph, &ops);
	struct ir_rule rule = {&test_owner, &ops, reduce};
	struct ir_compute work;
	ir_compute_init(&work, graph, &rule, 1, omega, IR_WEAK_HEAD);
	assert(ir_compute_advance(&work, 0) == IR_COMPUTE_PENDING && !work.steps);
	assert(ir_compute_advance(&work, 17) == IR_COMPUTE_PENDING && work.steps == 17 && work.term == omega);

	const struct ir_term *lazy = apply2(graph, ops.first, ops.value, omega);
	ir_compute_init(&work, graph, &rule, 1, lazy, IR_NORMAL_FORM);
	assert(ir_compute_advance(&work, 2) == IR_COMPUTE_DONE && work.steps == 1 && work.term == ops.value);
	const struct ir_term *nested = ir_application(graph, id, ir_application(graph, id, ops.value));
	const struct ir_term *demanded = apply2(graph, ops.demand, nested, id);
	ir_compute_init(&work, graph, &rule, 1, demanded, IR_WEAK_HEAD);
	assert(ir_compute_advance(&work, 1) == IR_COMPUTE_PENDING && work.steps == 1);
	const struct ir_term *residual = work.term;
	assert(ir_compute_advance(&work, 10) == IR_COMPUTE_DONE && work.steps == 3 && work.term == id);
	struct ir_compute split;
	ir_compute_init(&split, graph, &rule, 1, residual, IR_WEAK_HEAD);
	assert(ir_compute_advance(&split, 10) == IR_COMPUTE_DONE && split.steps == 2 && split.term == work.term);
	const struct ir_term *blocked = apply2(graph, ops.demand, vx, ops.value);
	ir_compute_init(&work, graph, &rule, 1, blocked, IR_WEAK_HEAD);
	assert(ir_compute_advance(&work, 3) == IR_COMPUTE_BLOCKED && !work.steps && work.term == blocked);
	const struct ir_term *symbolic = apply2(graph, ops.demand, vx, ir_application(graph, id, ops.value));
	ir_compute_init(&work, graph, &rule, 1, symbolic, IR_NORMAL_FORM);
	assert(ir_compute_advance(&work, 3) == IR_COMPUTE_DONE && work.steps == 1 && work.term == blocked);

	const struct ir_term *under = ir_lambda(graph, x, ir_application(graph, id, vx));
	ir_compute_init(&work, graph, &rule, 1, under, IR_WEAK_HEAD);
	assert(ir_compute_advance(&work, 10) == IR_COMPUTE_DONE && work.term == under && !work.steps);
	ir_compute_init(&work, graph, &rule, 1, under, IR_NORMAL_FORM);
	assert(ir_compute_advance(&work, 10) == IR_COMPUTE_DONE && work.term == id && work.steps == 1);
	const struct ir_term *neutral = apply2(graph, ops.value, ir_application(graph, id, vx), ir_application(graph, id, id));
	ir_compute_init(&work, graph, &rule, 1, neutral, IR_NORMAL_FORM);
	assert(ir_compute_advance(&work, 10) == IR_COMPUTE_DONE && work.steps == 2);
	assert(work.term == apply2(graph, ops.value, vx, id));
	/* Only a logical failure of the selected primary contracts to fallback. */
	const struct ir_term *choice = apply2(graph, ops.recover, ir_application(graph, id, ops.bad), ops.value);
	ir_compute_init(&work, graph, &rule, 1, choice, IR_WEAK_HEAD);
	assert(ir_compute_advance(&work, 0) == IR_COMPUTE_PENDING && !work.steps && work.term == choice);
	assert(ir_compute_advance(&work, 1) == IR_COMPUTE_PENDING && work.steps == 1);
	const struct ir_term *choice_residual = work.term;
	ir_compute_init(&split, graph, &rule, 1, choice_residual, IR_WEAK_HEAD);
	assert(ir_compute_advance(&split, 5) == IR_COMPUTE_DONE && split.steps == 1 && split.term == ops.value);
	assert(ir_compute_advance(&work, 5) == IR_COMPUTE_DONE && work.steps == 2 && work.term == split.term);
	choice = apply2(graph, ops.recover, ops.value, ops.bad);
	ir_compute_init(&work, graph, &rule, 1, choice, IR_NORMAL_FORM);
	assert(ir_compute_advance(&work, 5) == IR_COMPUTE_DONE && work.steps == 1 && work.term == ops.value);
	choice = apply2(graph, ops.recover, apply2(graph, ops.recover, ops.bad, ops.bad), ops.value);
	ir_compute_init(&work, graph, &rule, 1, choice, IR_NORMAL_FORM);
	assert(ir_compute_advance(&work, 5) == IR_COMPUTE_DONE && work.steps == 2 && work.term == ops.value);
	choice = ir_lambda(graph, x, apply2(graph, ops.recover, ops.bad, vx));
	ir_compute_init(&work, graph, &rule, 1, choice, IR_NORMAL_FORM);
	assert(ir_compute_advance(&work, 5) == IR_COMPUTE_DONE && work.steps == 1 && work.term == id);
	for (size_t i = 0; i < 2; ++i) {
		const struct ir_term *waiting[] = {vx, ops.block};
		for (size_t j = 0; j < 2; ++j) {
			choice = apply2(graph, ops.recover, waiting[j], ops.bad);
			ir_compute_init(&work, graph, &rule, 1, choice, i ? IR_NORMAL_FORM : IR_WEAK_HEAD);
			assert(ir_compute_advance(&work, 5) == IR_COMPUTE_BLOCKED && !work.steps && work.term == choice);
		}
	}
	choice = apply2(graph, ops.recover, ops.fault, ops.value);
	ir_compute_init(&work, graph, &rule, 1, choice, IR_WEAK_HEAD);
	assert(ir_compute_advance(&work, 5) == IR_COMPUTE_FAULT && !work.steps && work.term == choice);
	choice = apply2(graph, ops.recover, omega, ops.value);
	ir_compute_init(&work, graph, &rule, 1, choice, IR_WEAK_HEAD);
	assert(ir_compute_advance(&work, 17) == IR_COMPUTE_PENDING && work.steps == 17 && work.term == choice);
	choice = apply2(graph, ops.first, ops.bad, apply2(graph, ops.recover, ops.bad, ops.value));
	ir_compute_init(&work, graph, &rule, 1, choice, IR_WEAK_HEAD);
	assert(ir_compute_advance(&work, 5) == IR_COMPUTE_ERROR && work.steps == 1 && work.term == ops.bad);
	const struct ir_term *dag = ops.value;
	for (size_t i = 0; i < 512; ++i) dag = ir_application(graph, dag, dag);
	ir_compute_init(&work, graph, &rule, 1, dag, IR_NORMAL_FORM);
	assert(ir_compute_advance(&work, 1) == IR_COMPUTE_DONE && !work.steps && work.term == dag);

	/* Save a public residual through the same IR, then continue from its code. */
	struct ir_language language;
	ir_language_init(&language, graph);
	assert(ir_language_register(&language, "first", ops.first));
	assert(ir_language_register(&language, "demand", ops.demand));
	assert(ir_language_register(&language, "value", ops.value));
	assert(ir_language_register(&language, "recover", ops.recover));
	assert(ir_language_register(&language, "bad", ops.bad));
	struct ir_pi pi;
	assert(ir_pi_init(&pi, &language));
	struct ir_module saved, loaded;
	ir_module_init(&saved, &pi); ir_module_init(&loaded, &pi);
	struct ir_statement statements[] = {{IR_DEFINITION, "main", residual, NULL},
		{IR_DEFINITION, "candidate", choice_residual, NULL}};
	saved.statements = malloc(sizeof(statements));
	assert(saved.statements); memcpy(saved.statements, statements, sizeof(statements)); saved.count = saved.capacity = 2;
	FILE *file = tmpfile();
	struct ir_diagnostic diagnostic;
	assert(file && ir_module_write(file, &saved, &diagnostic));
	long length = ftell(file);
	assert(length > 0 && !fseek(file, 0, SEEK_SET));
	char *text = malloc((size_t)length + 1);
	assert(text && fread(text, 1, (size_t)length, file) == (size_t)length);
	text[length] = 0;
	assert(ir_module_read(&loaded, text, (size_t)length, 0, NULL, &diagnostic));
	ir_compute_init(&work, graph, &rule, 1, ir_module_export(&loaded, "main", 4), IR_WEAK_HEAD);
	assert(ir_compute_advance(&work, 10) == IR_COMPUTE_DONE && work.steps == 2 && ir_alpha_equal(work.term, id) == 1);
	/* A fresh graph reconstructs the alternative from its code alone. */
	struct ir_graph *fresh_graph = ir_graph_create(); assert(fresh_graph);
	struct ir_language fresh_language; ir_language_init(&fresh_language, fresh_graph);
	struct operations fresh_ops; init_operations(fresh_graph, &fresh_ops);
	assert(ir_language_register(&fresh_language, "first", fresh_ops.first));
	assert(ir_language_register(&fresh_language, "demand", fresh_ops.demand));
	assert(ir_language_register(&fresh_language, "value", fresh_ops.value));
	assert(ir_language_register(&fresh_language, "recover", fresh_ops.recover));
	assert(ir_language_register(&fresh_language, "bad", fresh_ops.bad));
	struct ir_pi fresh_pi; assert(ir_pi_init(&fresh_pi, &fresh_language));
	struct ir_module fresh_module; ir_module_init(&fresh_module, &fresh_pi);
	assert(ir_module_read(&fresh_module, text, (size_t)length, 0, NULL, &diagnostic));
	struct ir_rule fresh_rule = {&test_owner, &fresh_ops, reduce};
	ir_compute_init(&work, fresh_graph, &fresh_rule, 1, ir_module_export(&fresh_module, "candidate", 9), IR_WEAK_HEAD);
	assert(ir_compute_advance(&work, 5) == IR_COMPUTE_DONE && work.steps == 1 && work.term == fresh_ops.value);
	ir_module_destroy(&fresh_module); ir_language_destroy(&fresh_language); ir_graph_destroy(fresh_graph);
	free(text); fclose(file);
	ir_module_destroy(&saved); ir_module_destroy(&loaded);
	ir_language_destroy(&language); ir_graph_destroy(graph);
	size_t faults = recovery_fault(SIZE_MAX); assert(faults);
	for (size_t i = 0; i < faults; ++i) recovery_fault(i);
	printf("compute: shared beta/owner driver, scoped invalid recovery, blocked/fault separation, residual code, split fuel, divergence and %zu recovery allocation faults passed\n", faults);
	return 0;
}
