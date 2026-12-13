#include "elaborator.h"
#include "datatype_signature.h"
#include "declaration.h"
#include "memory.h"

#include <assert.h>
#include <stdio.h>

static const struct ir_term *key(struct ir_runtime *r)
{
	const struct ir_object *binder = ir_object_create(r->graph, IR_BINDER, NULL, NULL);
	return binder ? ir_reference(r->graph, binder) : NULL;
}

static const struct ir_term *returning(struct ir_runtime *r, const struct ir_term *type)
{
	return ir_cbpv_apply(&r->cbpv, IR_CBPV_F, 3,
		(const struct ir_term *[]){r->cbpv.total, r->cbpv.empty_effects, type});
}

static const struct ir_term *apply(struct ir_elaborator *e, const struct ir_term *operation,
	size_t count, const struct ir_term *const *arguments)
{
	return ir_elaboration_apply(&e->core, operation, count, arguments);
}

/* These are inert builder inputs, not admitted proofs. Public-client tests
 * separately establish the generated evidence's native validity. Starting a
 * fresh graph each time keeps interning from hiding an allocation failure. */
static size_t trial(size_t failure_after, int stage)
{
	struct ir_runtime r; struct ir_elaborator e;
	assert(ir_runtime_init(&r) && ir_elaborator_init(&e, &r));
	struct ir_datatypes *data = &r.datatypes;
	const struct ir_term *self = key(&r), *index = key(&r), *field = key(&r), *next_self = key(&r);
	const struct ir_term *zero = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "zero", 4);
	const struct ir_term *succ = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "succ", 4);
	const struct ir_term *base = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "base", 4);
	const struct ir_term *step = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "step", 4);
	const struct ir_term *bound = ir_universe(&r.pi, "0");
	const struct ir_term *rows = ir_datatype_schemas_push(data,
		ir_datatype_schema(data, zero, self->as.reference, returning(&r, self)),
		ir_datatype_schemas_push(data, ir_datatype_schema(data, succ, self->as.reference,
			ir_pi_type(&r.pi, self, index->as.reference, returning(&r, self))), data->schemas_empty));
	const struct ir_term *index_family = ir_datatype_family(data, ir_declaration(&r.language), bound, data->indices_empty, rows);
	const struct ir_term *domain = ir_datatype_type(data, index_family, data->indices_empty);
	const struct ir_term *zero_value = ir_datatype_value(data, index_family, zero, data->arguments_empty);
	const struct ir_term *pattern = ir_datatype_value(data, index_family, succ,
		ir_datatype_arguments_push(data, index, data->arguments_empty));
	if (stage == 7) pattern = index;
	const struct ir_term *actual = ir_datatype_value(data, index_family, succ,
		ir_datatype_arguments_push(data, zero_value, data->arguments_empty));
	const struct ir_term *signature = ir_datatype_indices_push(data, domain, bound, field->as.reference, data->indices_empty);
	const struct ir_term *base_type = ir_datatype_code_apply(data, &r.cbpv, next_self,
		ir_datatype_arguments_push(data, zero_value, data->indices_empty));
	const struct ir_term *step_type = ir_datatype_code_apply(data, &r.cbpv, next_self,
		ir_datatype_arguments_push(data, pattern, data->indices_empty));
	rows = ir_datatype_schemas_push(data, ir_datatype_schema(data, base, next_self->as.reference, returning(&r, base_type)),
		ir_datatype_schemas_push(data, ir_datatype_schema(data, step, next_self->as.reference,
			ir_pi_type(&r.pi, domain, index->as.reference,
				ir_pi_type(&r.pi, domain, field->as.reference, returning(&r, step_type)))), data->schemas_empty));
	const struct ir_term *family = ir_datatype_family(data, ir_declaration(&r.language), bound, signature, rows);
	const struct ir_term *classifier = ir_pi_type(&r.pi, domain, index->as.reference,
		ir_pi_type(&r.pi, domain, field->as.reference, returning(&r, domain)));
	const struct ir_term *body = ir_cbpv_apply(&r.cbpv, IR_CBPV_RETURN, 1, &field);
	const struct ir_term *function = ir_typed_lambda(&r.pi, domain, index->as.reference,
		ir_typed_lambda(&r.pi, domain, field->as.reference, body));
	const struct ir_term *descriptor = ir_inferred_term(&r.inferred, r.verifier.proof_empty_context,
		&(struct ir_sequent){IR_COMPUTATION, r.verifier.empty_context, function, classifier});
	const struct ir_term *value = ir_datatype_value(data, family, step,
		ir_datatype_arguments_push(data, zero_value, ir_datatype_arguments_push(data, zero_value, data->arguments_empty)));
	const struct ir_term *fiber = ir_datatype_type(data, family, ir_datatype_arguments_push(data, actual, data->indices_empty));
	const struct ir_term *scrutinee = ir_inferred_term(&r.inferred, r.verifier.proof_empty_context,
		&(struct ir_sequent){IR_VALUE, r.verifier.empty_context, value, fiber});
	const struct ir_term *branches = ir_datatype_branches_push(data, ir_datatype_branch(data, step, function), data->branches_empty);
	const struct ir_term *context = ir_elaboration_native(&e.core, r.verifier.proof_empty_context, 0, NULL);
	const struct ir_term *normal_pattern = apply(&e, r.conversion.normal_form, 1, &pattern);
	const struct ir_term *normal_actual = apply(&e, r.conversion.normal_form, 1, &actual);
	const struct ir_term *normal_domain = apply(&e, r.conversion.normal_form, 1, &domain);
	const struct ir_term *normal_zero = apply(&e, r.conversion.normal_form, 1, &zero_value);
	const struct ir_term *normal_request = ir_conversion_request(&r.conversion, zero_value);
	const struct ir_term *row = ir_datatype_branch(data, base, body);
	const struct ir_term *pair = ir_datatype_arguments_push(data, row,
		ir_datatype_arguments_push(data, stage == 4 || stage == 6 ? normal_request : normal_zero, data->arguments_empty));
	const struct ir_term *missing = ir_datatype_arguments_push(data, pair, data->arguments_empty);
	const struct ir_term *request;
	if (stage == 0) request = apply(&e, e.match.index_branch, 7,
		(const struct ir_term *[]){context, e.core.empty, family, branches, scrutinee, step, descriptor});
	else if (stage == 1) request = apply(&e, e.match.index_ready, 10,
		(const struct ir_term *[]){context, e.core.empty, family, branches, scrutinee, step,
			descriptor, normal_domain, normal_pattern, normal_actual});
	else if (stage == 2) request = apply(&e, e.match.index_code, 6,
		(const struct ir_term *[]){context, e.core.empty, family, scrutinee, branches, descriptor});
	else request = apply(&e, e.match.index_rows, stage == 4 ? 10 : 9,
		(const struct ir_term *[]){context, e.core.empty, family, scrutinee, function,
			stage == 5 ? data->arguments_empty : missing, branches, index_family, succ, normal_zero});
	assert(request);
	struct ir_memory_scope memory; ir_memory_begin(&memory, failure_after);
	struct ir_reduction out = {0};
	int status = stage >= 7 ? ir_elaboration_match_index_possible(&e.match, family, step) :
		ir_elaboration_match_index_reduce(&e.match, r.graph, request, &out);
	int failed = ir_memory_end(&memory);
	if (failure_after == SIZE_MAX && stage >= 7) assert(!failed && status == (stage == 8) && !out.term);
	else if (failure_after == SIZE_MAX) assert(!failed && status == 1 && out.term);
	else assert(failed && status == -1 && !out.term);
	size_t count = memory.attempts;
	ir_elaborator_destroy(&e); assert(ir_runtime_destroy(&r));
	return count;
}

int main(void)
{
	size_t total = 0;
	for (int stage = 0; stage < 9; ++stage) {
		size_t count = trial(SIZE_MAX, stage);
		printf("indexed-projection-builder stage %d allocations=%zu\n", stage, count);
		for (size_t i = 0; i < count; ++i) trial(i, stage);
		total += count;
	}
	printf("indexed-projection-builders: %zu branch/index-code/missing-row/motive allocation failures preserve failure and teardown\n", total);
	return 0;
}
