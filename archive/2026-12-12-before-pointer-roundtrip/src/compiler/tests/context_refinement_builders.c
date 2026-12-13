#include "elaborator.h"
#include "declaration.h"
#include "datatype_signature.h"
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

/* Inert descriptors exercise candidate allocation only. They grant no proof.
 * Public-client controls independently verify the resulting native evidence. */
static size_t trial(size_t after, int use_parameter)
{
	struct ir_runtime r; struct ir_elaborator e;
	assert(ir_runtime_init(&r) && ir_elaborator_init(&e, &r));
	struct ir_datatypes *data = &r.datatypes;
	const struct ir_term *self = key(&r), *schema_self = key(&r), *index = key(&r);
	const struct ir_term *field = key(&r), *ih = key(&r), *q = key(&r), *p = key(&r);
	const struct ir_term *hole = key(&r), *child = key(&r), *child_ih = key(&r);
	const struct ir_term *formal = key(&r), *formal_self = key(&r);
	const struct ir_term *zero = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "zero", 4);
	const struct ir_term *succ = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "succ", 4);
	const struct ir_term *box = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "box", 3);
	const struct ir_term *bound = ir_universe(&r.pi, "0");
	const struct ir_term *tail = data->schemas_empty;
	if (use_parameter >= 4) tail = ir_datatype_schemas_push(data,
		ir_datatype_schema(data, succ, self->as.reference,
			ir_pi_type(&r.pi, self, field->as.reference, returning(&r, self))), tail);
	const struct ir_term *rows = ir_datatype_schemas_push(data,
		ir_datatype_schema(data, zero, self->as.reference, returning(&r, self)), tail);
	const struct ir_term *nat = ir_datatype_family(data, ir_declaration(&r.language), bound, data->indices_empty, rows);
	const struct ir_term *domain = ir_datatype_type(data, nat, data->indices_empty);
	const struct ir_term *signature = ir_datatype_indices_push(data, domain, bound, index->as.reference, data->indices_empty);
	const struct ir_term *result_index = use_parameter >= 4 ? ir_datatype_value(data, nat, succ,
		ir_datatype_arguments_push(data, field, data->arguments_empty)) : field;
	const struct ir_term *result = ir_datatype_code_apply(data, &r.cbpv, schema_self,
		ir_datatype_arguments_push(data, result_index, data->indices_empty));
	const struct ir_term *constructor = returning(&r, result);
	if (use_parameter >= 12) {
		const struct ir_term *recursive = ir_datatype_code_apply(data, &r.cbpv, schema_self,
			ir_datatype_arguments_push(data, field, data->indices_empty));
		if (use_parameter % 2) {
			recursive = ir_pi_type(&r.pi, domain, hole->as.reference, returning(&r, recursive));
			recursive = ir_cbpv_apply(&r.cbpv, IR_CBPV_U, 1, &recursive);
		}
		constructor = ir_pi_type(&r.pi, recursive, child->as.reference, constructor);
	}
	rows = ir_datatype_schemas_push(data, ir_datatype_schema(data, box, schema_self->as.reference,
		ir_pi_type(&r.pi, domain, field->as.reference, constructor)), data->schemas_empty);
	const struct ir_term *family = ir_datatype_family(data, ir_declaration(&r.language), bound, signature, rows);
	const struct ir_term *fiber = ir_datatype_type(data, family, ir_datatype_arguments_push(data, index, data->indices_empty));
	int pattern = use_parameter == 4 || use_parameter == 5 || use_parameter >= 14;
	const struct ir_term *actual_index = pattern ? ir_datatype_value(data, nat, succ,
		ir_datatype_arguments_push(data, index, data->arguments_empty)) : index;
	const struct ir_term *actual_fiber = ir_datatype_type(data, family,
		ir_datatype_arguments_push(data, actual_index, data->indices_empty));
	const struct ir_term *context = ir_context_extend(&r.verifier, r.verifier.empty_context, domain, index->as.reference);
	context = ir_context_extend(&r.verifier, context, fiber, q->as.reference);
	context = ir_context_extend(&r.verifier, context, actual_fiber, p->as.reference);
	const struct ir_term *context_descriptor = ir_inferred_term(&r.inferred, r.verifier.proof_empty_context,
		&(struct ir_sequent){IR_CONTEXT, r.verifier.empty_context, context, r.verifier.no_classifier});
	const struct ir_term *value = ir_inferred_term(&r.inferred, r.verifier.proof_empty_context,
		&(struct ir_sequent){IR_VALUE, context, p, actual_fiber});
	const struct ir_term *motive = ir_datatype_type(data, family,
		ir_datatype_arguments_push(data, formal, data->indices_empty));
	motive = ir_lambda(r.graph, formal->as.reference,
		ir_lambda(r.graph, formal_self->as.reference, returning(&r, motive)));
	if (use_parameter == 7) motive = ir_lambda(r.graph, formal->as.reference,
		ir_lambda(r.graph, formal_self->as.reference, returning(&r, domain)));
	const struct ir_term *body = use_parameter == 0 || use_parameter == 6 || use_parameter == 7 || use_parameter == 9 ? p : q;
	if (use_parameter >= 12) {
		const struct ir_term *force = ir_cbpv_apply(&r.cbpv, IR_CBPV_FORCE, 1, &child_ih);
		body = ir_application(r.graph, force, body);
		body = ir_lambda(r.graph, child->as.reference, ir_lambda(r.graph, child_ih->as.reference, body));
	}
	const struct ir_term *raw = ir_lambda(r.graph, field->as.reference, ir_lambda(r.graph, ih->as.reference, body));
	const struct ir_term *branches = ir_datatype_branches_push(data,
		ir_datatype_branch(data, box, raw), data->branches_empty);
	const struct ir_term *formed = ir_inferred_term(&r.inferred, r.verifier.proof_empty_context,
		&(struct ir_sequent){IR_VALUE_TYPE, context, domain, bound});
	const struct ir_term *request = ir_elaboration_apply(&e.core, use_parameter == 5 || use_parameter >= 14 ? e.match.refine_code : e.match.refine,
		use_parameter == 5 || use_parameter >= 14 ? 7 : 6,
		(const struct ir_term *[]){context_descriptor, e.core.empty, family, motive, branches, value, formed});
	const struct ir_term *classifier = use_parameter == 3 ? returning(&r,
		ir_datatype_type(data, family, ir_datatype_arguments_push(data, field, data->indices_empty))) : returning(&r, domain);
	const struct ir_term *preimage = ir_datatype_branch_preimage(e.induction.rules->compute, family, box,
		ir_datatype_arguments_push(data, field, data->arguments_empty), classifier);
	if (use_parameter >= 10 && use_parameter < 12) {
		const struct ir_term *type = ir_inferred_term(&r.inferred, r.verifier.proof_empty_context,
			&(struct ir_sequent){IR_VALUE_TYPE, context, actual_fiber, bound});
		const struct ir_term *expected = ir_inferred_term(&r.inferred, r.verifier.proof_empty_context,
			&(struct ir_sequent){IR_COMPUTATION_TYPE, context, returning(&r, domain), bound});
		request = use_parameter == 10 ? ir_elaboration_apply(&e.core, e.match.domain, 6,
			(const struct ir_term *[]){context_descriptor, e.core.empty, motive, branches, value, type}) :
			ir_elaboration_apply(&e.core, e.match.check_scrutinee, 5,
				(const struct ir_term *[]){context_descriptor, e.core.empty, branches, expected, value});
	}
	assert(request);
	struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	struct ir_reduction out = {0};
	int status;
	if (use_parameter >= 10 && use_parameter < 12) {
		status = ir_compute_step(r.graph, r.verifier.computations,
			r.verifier.computation_count, request, IR_WEAK_HEAD, &out.term);
	} else if (use_parameter >= 6 && use_parameter < 10) {
		const struct ir_term *plan = ir_elaboration_match_lower(&e.match,
			context_descriptor, e.core.empty, family, use_parameter == 9 ? hole : motive, branches, p);
		status = plan ? 1 : -2;
		if (plan && use_parameter == 9) {
			const struct ir_term *continuation = ir_lambda(r.graph, hole->as.reference, plan);
			const struct ir_term *application = continuation ? ir_application(r.graph, continuation, motive) : NULL;
			status = application ? ir_compute_step(r.graph, r.verifier.computations,
				r.verifier.computation_count, application, IR_WEAK_HEAD, &plan) : -2;
		}
		if (status == 1) {
			const struct ir_term *head;
			if (ir_spine(plan, 2, &head, NULL) && head == e.core.attempt) out.term = plan;
			else status = ir_compute_step(r.graph, r.verifier.computations,
				r.verifier.computation_count, plan, IR_WEAK_HEAD, &out.term);
		}
	} else status = use_parameter < 2 || use_parameter >= 4 ?
		ir_elaboration_match_refine_reduce(&e.match, r.graph, request, &out) :
		ir_elaboration_match_constant_preimage(&e.match, family, preimage, classifier);
	int failed = ir_memory_end(&memory);
	if (after == SIZE_MAX) {
		assert(!failed);
		if (use_parameter < 2 || use_parameter >= 4) assert(status == 1 && out.term);
		else assert(status == (use_parameter == 2));
		if (use_parameter >= 6 && use_parameter < 10) {
			const struct ir_term *head, *choices[2];
			assert(ir_spine(out.term, 2, &head, choices) && head == e.core.attempt);
			int priority = use_parameter == 6 || use_parameter == 9;
			assert(ir_spine(choices[0], priority ? 6 : 3, &head, NULL));
			assert(head == (priority ? e.match.refine : e.core.context));
		}
	}
	else assert(failed && status < 0 && !out.term);
	size_t count = memory.attempts;
	ir_elaborator_destroy(&e); assert(ir_runtime_destroy(&r)); return count;
}

/* The completion proposes syntax only. CLI controls check its native proof;
 * every allocation failure must preserve both authored output pointers. */
static size_t parameter_trial(size_t after, int both)
{
	struct ir_runtime r; struct ir_elaborator e;
	assert(ir_runtime_init(&r) && ir_elaborator_init(&e, &r));
	struct ir_datatypes *data = &r.datatypes;
	const struct ir_term *a = key(&r), *b = key(&r), *x = key(&r), *y = key(&r), *self = key(&r);
	const struct ir_term *actual = key(&r), *second = key(&r), *formal = key(&r), *ih = key(&r), *z = key(&r);
	const struct ir_term *domain = ir_universe(&r.pi, "0"), *bound = ir_universe(&r.pi, "1");
	const struct ir_term *signature = ir_datatype_indices_push(data, domain, bound, b->as.reference, data->indices_empty);
	signature = ir_datatype_indices_push(data, domain, bound, a->as.reference, signature);
	const struct ir_term *arguments = ir_datatype_arguments_push(data, y, data->indices_empty);
	arguments = ir_datatype_arguments_push(data, x, arguments);
	const struct ir_term *output = ir_datatype_code_apply(data, &r.cbpv, self, arguments);
	const struct ir_term *row_type = ir_pi_type(&r.pi, domain, y->as.reference, returning(&r, output));
	row_type = ir_pi_type(&r.pi, domain, x->as.reference, row_type);
	const struct ir_term *label = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "box", 3);
	const struct ir_term *rows = ir_datatype_schemas_push(data,
		ir_datatype_schema(data, label, self->as.reference, row_type), data->schemas_empty);
	const struct ir_term *family = ir_datatype_family(data, ir_declaration(&r.language), bound, signature, rows);
	const struct ir_term *indices = ir_datatype_arguments_push(data, second, data->indices_empty);
	indices = ir_datatype_arguments_push(data, actual, indices);
	const struct ir_term *motive = ir_lambda(r.graph, z->as.reference, returning(&r, actual));
	const struct ir_term *body = actual;
	if (!both) {
		motive = ir_lambda(r.graph, formal->as.reference, motive);
		body = ir_lambda(r.graph, formal->as.reference, ir_lambda(r.graph, ih->as.reference, body));
	}
	const struct ir_term *branches = ir_datatype_branches_push(data,
		ir_datatype_branch(data, label, body), data->branches_empty);
	const struct ir_term *old_motive = motive, *old_branches = branches;
	assert(family && indices && motive && branches);
	struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	int status = ir_elaboration_match_parameters(&e.match, family, indices, &motive, &branches);
	int failed = ir_memory_end(&memory);
	size_t attempts = memory.attempts;
	if (after == SIZE_MAX) assert(!failed && status == 1 && motive != old_motive && branches != old_branches);
	else {
		assert(failed && status < 0 && motive == old_motive && branches == old_branches);
		assert(ir_elaboration_match_parameters(&e.match, family, indices, &motive, &branches) == 1);
	}
	const struct ir_term *instance = ir_datatype_motive_instance(data, motive, indices, z);
	const struct ir_term *expected = returning(&r, actual);
	assert(instance && expected && ir_alpha_equal(instance, expected) == 1);
	ir_elaborator_destroy(&e); assert(ir_runtime_destroy(&r)); return attempts;
}

int main(void)
{
	size_t parameter_total = 0;
	for (int both = 0; both < 2; ++both) {
		size_t count = parameter_trial(SIZE_MAX, both); assert(count);
		for (size_t i = 0; i < count; ++i) parameter_trial(i, both);
		parameter_total += count;
	}
	printf("match-parameter-builders: one/two omitted parameters and %zu allocation failures/retries preserve authored pointers and motive instantiation\n", parameter_total);
	size_t total = 0;
	for (int use_parameter = 0; use_parameter < 16; ++use_parameter) {
		size_t count = trial(SIZE_MAX, use_parameter); assert(count);
		for (size_t i = 0; i < count; ++i) trial(i, use_parameter);
		total += count;
	}
	printf("context-refinement-builders: variable/constructor contexts, dependent-self priority, direct/pointwise generalized IHs, constant/ambient guards, preimages and %zu isolated allocation failures preserve failure and teardown\n", total);
	return 0;
}
