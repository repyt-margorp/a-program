#include "elaborator.h"
#include "compile.h"
#include "module_cli.h"
#include "store.h"

#include <stdio.h>

/* Descriptive inspection only. No checking, reduction or assurance publication. */
static int inspect(void *state, const struct ir_module *input,
	struct ir_module *output, struct ir_diagnostic *diagnostic)
{
	struct ir_runtime *runtime = state;
	const struct ir_term *failure = ir_module_export(input, "failure", 7);
	const struct ir_term *head, *a[6], *family, *motive;
	struct ir_sequent type, frame;
	if (!failure || !ir_spine(failure, 6, &head, a) ||
		!ir_inferred_view(&runtime->inferred, a[5], NULL, &type) ||
		!ir_inferred_view(&runtime->inferred, a[2], NULL, &frame) ||
		!ir_datatype_motive_view(&runtime->induction_rules, &frame, &family, &motive, NULL)) {
		diagnostic->message = "expected an induction branch-body failure"; return 0;
	}
	const char *label = ir_label_view(a[3], IR_LABEL_CONSTRUCTOR);
	struct ir_datatype_branch_description description = {0};
	int status = ir_datatype_describe_branch(&runtime->data_compute, family, a[3], motive, 0, &description);
	printf("label=%s describe=%d fields=%zu\n", label ? label : "unknown", status, description.count);
	int result = 0;
	if (status != 1) goto done;
	const struct ir_term *raw = a[4];
	size_t supplied = 0;
	while (raw && raw->kind == IR_LAMBDA && raw->as.lambda.body->kind == IR_LAMBDA) {
		++supplied; raw = raw->as.lambda.body->as.lambda.body;
	}
	printf("supplied=%zu malformed_tail=%d\n", supplied, raw && raw->kind == IR_LAMBDA);
	raw = a[4];
	size_t omitted = supplied <= description.count ? description.count - supplied : 0;
	for (size_t i = 0; i < description.count; ++i) {
		const struct ir_datatype_branch_field *field = &description.fields[i];
		int used = -1;
		if (i >= omitted && raw && raw->kind == IR_LAMBDA && raw->as.lambda.body->kind == IR_LAMBDA) {
			used = ir_free_occurs(raw->as.lambda.body->as.lambda.body, raw->as.lambda.body->as.lambda.binder);
			raw = raw->as.lambda.body->as.lambda.body;
		}
		printf("field=%zu index=%d ih=%d source_ih_used=%d omitted=%d\n",
			i, field->index, field->ih_domain != NULL, used, i < omitted);
		char *name = ir_graph_allocate(runtime->graph, 64);
		if (!name) goto done;
		snprintf(name, 64, "field_%zu_domain", i);
		if (!ir_module_emit(output, NULL, IR_DEFINITION, name, field->domain, NULL)) goto done;
		if (field->ih_domain) {
			name = ir_graph_allocate(runtime->graph, 64);
			if (!name) goto done;
			snprintf(name, 64, "field_%zu_ih", i);
			if (!ir_module_emit(output, NULL, IR_DEFINITION, name, field->ih_domain, NULL)) goto done;
		}
	}
	const struct ir_term *bound = NULL;
	printf("branch_bind=%d\n", ir_datatype_branch_bind(runtime->graph, &description, a[4], 0, &bound));
	result = ir_module_emit(output, NULL, IR_DEFINITION, "expected_type", type.subject, NULL) &&
		ir_module_emit(output, NULL, IR_DEFINITION, "source_branch", a[4], NULL) &&
		ir_module_emit(output, NULL, IR_DEFINITION, "family", family, NULL);
done:
	ir_datatype_branch_description_destroy(&description); return result;
}

int main(int argc, char **argv)
{
	struct ir_runtime runtime = {0}; struct ir_elaborator elaborator = {0}; struct ir_compiler compiler = {0};
	if (!ir_runtime_init(&runtime)) return 1;
	int result = 1;
	if (ir_elaborator_init(&elaborator, &runtime) &&
		ir_compiler_init(&compiler, &elaborator.core, &runtime.scalars, 0, NULL) &&
		ir_compiler_profile(&compiler, &runtime.checkpoints))
		result = ir_module_command(argc, argv, &runtime.pi, "untrusted branch description", &runtime, inspect, NULL);
	ir_elaborator_destroy(&elaborator); ir_runtime_destroy(&runtime); return result;
}
