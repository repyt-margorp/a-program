#include "runtime.h"
#include "declaration.h"
#include "memory.h"
#include "datatype_relation.h"

#include <assert.h>
#include <stdio.h>

static const struct ir_term *variable(struct ir_runtime *r)
{
	return ir_reference(r->graph, ir_object_create(r->graph, IR_BINDER, NULL, NULL));
}

/* Raw equations create no evidence. Native checking is covered separately by
 * constructor_action.py. Exercise the common driver and every transient fault. */
static size_t trial(size_t failure_after, int varying, int second, int constructor)
{
	struct ir_runtime r; assert(ir_runtime_init(&r));
	const struct ir_term *x = variable(&r), *left = variable(&r), *right = variable(&r);
	const struct ir_term *p = variable(&r), *q = variable(&r), *self = variable(&r);
	const struct ir_term *label = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "one", 3);
	const struct ir_term *result = ir_cbpv_apply(&r.cbpv, IR_CBPV_F, 3,
		(const struct ir_term *[]){r.cbpv.total, r.cbpv.empty_effects, self});
	const struct ir_term *schema = ir_pi_type(&r.pi, self, x->as.reference, result);
	schema = ir_datatype_schema(&r.datatypes, label, self->as.reference, schema);
	const struct ir_term *rows = ir_datatype_schemas_push(&r.datatypes, schema, r.datatypes.schemas_empty);
	if (varying) {
		const struct ir_term *captures = ir_datatype_captures_push(&r.datatypes, x, r.datatypes.captures_empty);
		rows = ir_datatype_captured_schemas(&r.datatypes, captures, rows);
	}
	const struct ir_term *family = ir_datatype_family(&r.datatypes, ir_declaration(&r.language),
		ir_universe(&r.pi, "0"), r.datatypes.indices_empty, rows);
	const struct ir_term *args = ir_datatype_arguments_push(&r.datatypes, x, r.datatypes.arguments_empty);
	const struct ir_term *value = ir_datatype_value(&r.datatypes, family, label, args);
	const struct ir_term *boundary = ir_hott_boundary(&r.hott, r.hott.empty, left, right, second ? q : p);
	const struct ir_term *term = ir_hott_scoped(&r.hott, boundary, ir_lambda(r.graph, x->as.reference, value));
	if (constructor) term = ir_hott_act(&r.hott, ir_datatype_constructor(&r.datatypes, family, label));
	assert(term);
	struct ir_compute compute;
	ir_compute_init(&compute, r.graph, r.conversion.rules, r.conversion.rule_count, term, IR_NORMAL_FORM);
	struct ir_memory_scope memory; ir_memory_begin(&memory, failure_after);
	enum ir_compute_status status = ir_compute_advance(&compute, 1000);
	int failed = ir_memory_end(&memory);
	if (failure_after != SIZE_MAX) assert(failed && status == IR_COMPUTE_FAULT);
	else {
		assert(!failed && status == IR_COMPUTE_DONE);
		if (constructor) assert(ir_typed_lambda_view(&r.pi, compute.term, NULL, NULL, NULL));
		else if (varying) assert(ir_alpha_equal(compute.term, term) == 1);
		else {
			const struct ir_term *relation, *origin, *actual_label, *triples;
			assert(ir_datatype_value_view(&r.datatypes, compute.term, &relation, &actual_label, &triples));
			assert(ir_datatype_relation_origin(&r.data_compute, relation, &origin) == 1);
			assert(ir_alpha_equal(origin, family) == 1 && actual_label == label);
			const struct ir_term *expected[] = {left, right, second ? q : p};
			for (size_t i = 0; i < 3; ++i) {
				const struct ir_term *field;
				assert(ir_datatype_arguments_view(&r.datatypes, triples, &field, &triples));
				assert(ir_alpha_equal(field, expected[i]) == 1);
			}
			assert(triples == r.datatypes.arguments_empty);
		}
	}
	size_t count = memory.attempts;
	assert(ir_runtime_destroy(&r)); return count;
}

int main(void)
{
	size_t count = trial(SIZE_MAX, 0, 0, 0); assert(count);
	trial(SIZE_MAX, 0, 1, 0); trial(SIZE_MAX, 1, 0, 0);
	for (size_t i = 0; i < count; ++i) trial(i, 0, 0, 0);
	size_t constructor = trial(SIZE_MAX, 0, 0, 1); assert(constructor);
	for (size_t i = 0; i < constructor; ++i) trial(i, 0, 0, 1);
	printf("datatype-action: selected centers, ordered endpoints, nominal capture dependence and %zu path/%zu constructor shared-driver allocation faults passed\n", count, constructor);
	return 0;
}
