#include "runtime.h"
#include "elaborator.h"
#include "compile.h"
#include "module_cli.h"
#include "store.h"

#include <stdio.h>
#include <stdlib.h>

/* Locate structural differences using Core's actual alpha/substitution
 * operations. Opening both lambda bodies at one fresh variable preserves the
 * bound correspondence. This diagnostic admits no equation or judgement. */
struct ancestor { const struct ir_term *left, *right; const struct ancestor *parent; };
struct pair { const struct ir_term *left, *right; size_t depth; const struct ancestor *parent; };

static void describe(struct ir_language *language, const struct ir_term *term)
{
	size_t arity = 0;
	while (term->kind == IR_APPLICATION) { ++arity; term = term->as.application.function; }
	const char *name = term->kind == IR_REFERENCE ? ir_language_name(language, term->as.reference) : NULL;
	fprintf(stderr, "%s/%zu(kind=%d)", name ? name : "unnamed", arity, term->kind);
}

static int compare(void *state, const struct ir_module *input,
	struct ir_module *output, struct ir_diagnostic *diagnostic)
{
	struct ir_runtime *runtime = state;
	const struct ir_term *left = ir_module_export(input, "left", 4), *right = ir_module_export(input, "right", 5);
	if (!left || !right) { diagnostic->message = "missing left/right roots"; return 0; }
	struct pair *stack = NULL; size_t count = 0, capacity = 0, differences = 0;
	int result = 0;
	if (!ir_reserve((void **)&stack, &capacity, 1, sizeof(*stack))) goto done;
	stack[count++] = (struct pair){left, right, 0, NULL};
	while (count && differences < 16) {
		struct pair pair = stack[--count]; left = pair.left; right = pair.right;
		int same = ir_alpha_equal(left, right);
		if (same < 0) goto done;
		if (same) continue;
		struct ancestor *ancestor = ir_graph_allocate(runtime->graph, sizeof(*ancestor));
		if (!ancestor) goto done;
		*ancestor = (struct ancestor){left, right, pair.parent};
		if (!ir_reserve((void **)&stack, &capacity, count + 2, sizeof(*stack))) goto done;
		const struct ir_term *lh = left, *rh = right; size_t la = 0, ra = 0;
		while (lh->kind == IR_APPLICATION) { ++la; lh = lh->as.application.function; }
		while (rh->kind == IR_APPLICATION) { ++ra; rh = rh->as.application.function; }
		int aligned = lh->kind != IR_REFERENCE || rh->kind != IR_REFERENCE ||
			(lh->as.reference == rh->as.reference && la == ra);
		if (aligned && left->kind == IR_APPLICATION && right->kind == IR_APPLICATION) {
			stack[count++] = (struct pair){left->as.application.argument, right->as.application.argument, pair.depth + 1, ancestor};
			stack[count++] = (struct pair){left->as.application.function, right->as.application.function, pair.depth + 1, ancestor};
			continue;
		}
		if (left->kind == IR_LAMBDA && right->kind == IR_LAMBDA) {
			const struct ir_term *fresh = ir_reference(runtime->graph, ir_object_create(runtime->graph, IR_BINDER, NULL, NULL));
			const struct ir_term *l = fresh ? ir_substitute(runtime->graph, left->as.lambda.body, 1,
				&(struct ir_binding){left->as.lambda.binder, fresh}) : NULL;
			const struct ir_term *r = fresh ? ir_substitute(runtime->graph, right->as.lambda.body, 1,
				&(struct ir_binding){right->as.lambda.binder, fresh}) : NULL;
			if (!l || !r) goto done;
			stack[count++] = (struct pair){l, r, pair.depth + 1, ancestor}; continue;
		}
		char *a = ir_graph_allocate(runtime->graph, 64), *b = ir_graph_allocate(runtime->graph, 64);
		if (!a || !b) goto done;
		snprintf(a, 64, "left_%zu", differences); snprintf(b, 64, "right_%zu", differences);
		fprintf(stderr, "difference %zu depth=%zu kinds=%d/%d\n", differences, pair.depth, left->kind, right->kind);
		int exported = 0;
		for (const struct ancestor *prior = pair.parent; prior; prior = prior->parent) {
			fputs(" ancestor ", stderr); describe(&runtime->language, prior->left);
			fputs(" versus ", stderr); describe(&runtime->language, prior->right); fputc('\n', stderr);
			const struct ir_term *head = prior->left; size_t arity = 0;
			while (head->kind == IR_APPLICATION) { ++arity; head = head->as.application.function; }
			if (!exported && !differences && head == runtime->datatypes.induction && arity >= 4) {
				if (!ir_module_emit(output, NULL, IR_DEFINITION, "outer_left", prior->left, NULL) ||
					!ir_module_emit(output, NULL, IR_DEFINITION, "outer_right", prior->right, NULL)) goto done;
				exported = 1;
			}
		}
		if (!ir_module_emit(output, NULL, IR_DEFINITION, a, left, NULL) ||
			!ir_module_emit(output, NULL, IR_DEFINITION, b, right, NULL)) goto done;
		++differences;
	}
	fprintf(stderr, "untrusted structural differences=%zu\n", differences); result = 1;
done:
	free(stack); return result;
}

int main(int argc, char **argv)
{
	struct ir_runtime runtime; struct ir_elaborator elaborator = {0}; struct ir_compiler compiler = {0};
	if (!ir_runtime_init(&runtime)) return 1;
	int status = 1;
	if (ir_elaborator_init(&elaborator, &runtime) &&
		ir_compiler_init(&compiler, &elaborator.core, &runtime.scalars, 0, NULL) &&
		ir_compiler_profile(&compiler, &runtime.checkpoints))
		status = ir_module_command(argc, argv, &runtime.pi, "untrusted structural comparison", &runtime, compare, NULL);
	ir_elaborator_destroy(&elaborator); ir_runtime_destroy(&runtime); return status;
}
