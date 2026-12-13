#include "datatype_relation.h"
#include "datatype_induction.h"
#include "datatype_signature.h"
#include "declaration.h"
#include "elaborator.h"
#include "memory.h"
#include "module.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint64_t inference_limit = 1000000;
static uint64_t synthesis_steps, verification_steps;

static const struct ir_term *key(struct ir_runtime *r)
{
	return ir_reference(r->graph, ir_object_create(r->graph, IR_BINDER, NULL, NULL));
}

static const struct ir_term *return_type(struct ir_runtime *r, const struct ir_term *type, int total)
{
	return ir_cbpv_apply(&r->cbpv, IR_CBPV_F, 3, (const struct ir_term *[]){
		total ? r->cbpv.total : r->cbpv.unspecified, r->cbpv.empty_effects, type});
}

static const struct ir_term *normal(struct ir_runtime *r, const struct ir_term *term)
{
	struct ir_compute work;
	ir_compute_init(&work, r->graph, r->conversion.rules, r->conversion.rule_count, term, IR_NORMAL_FORM);
	enum ir_compute_status status = ir_compute_advance(&work, 100000);
	if (status != IR_COMPUTE_DONE) fprintf(stderr, "relation normal status %d after %llu\n", status, (unsigned long long)work.steps);
	assert(status == IR_COMPUTE_DONE); return work.term;
}

static struct ir_sequent infer(struct ir_runtime *r, struct ir_elaborator *e,
	const struct ir_term **environment, const struct ir_term *term, const struct ir_term **descriptor)
{
	const struct ir_term *request = ir_elaboration_request(&e->core,
		r->verifier.proof_empty_context, *environment, term); assert(request);
	struct ir_compute work;
	ir_compute_init(&work, r->graph, r->verifier.computations, r->verifier.computation_count, request, IR_WEAK_HEAD);
	enum ir_compute_status status = ir_compute_advance(&work, 1000000);
	while (status == IR_COMPUTE_PENDING && work.steps < inference_limit) {
		fprintf(stderr, "relation inference continuing after %llu transitions\n", (unsigned long long)work.steps);
		status = ir_compute_advance(&work, 1000000);
	}
	if (status != IR_COMPUTE_DONE) {
		fprintf(stderr, "relation infer status %d after %llu\n", status, (unsigned long long)work.steps);
		struct ir_module diagnostic; ir_module_init(&diagnostic, &r->pi); diagnostic.artifact = 1;
		struct ir_diagnostic error;
		assert(ir_module_emit(&diagnostic, NULL, IR_DEFINITION, "failed", work.term, NULL));
		assert(ir_module_write(stderr, &diagnostic, &error)); ir_module_destroy(&diagnostic);
	}
	assert(status == IR_COMPUTE_DONE);
	const struct ir_term *certificate = ir_inferred_claim(&r->inferred, work.term); assert(certificate);
	assert(ir_verifier_exportable(&r->verifier, certificate) == 1);
	struct ir_verification *verification = ir_verification_start(&r->verifier, certificate); assert(verification);
	struct ir_sequent result;
	status = ir_verification_advance(verification, 1000000);
	while (status == IR_COMPUTE_PENDING && ir_verification_steps(verification) < inference_limit)
		status = ir_verification_advance(verification, 1000000);
	if (work.steps > 1000000 || ir_verification_steps(verification) > 1000000)
		fprintf(stderr, "relation proof transitions: synthesis=%llu verification=%llu\n",
			(unsigned long long)work.steps, (unsigned long long)ir_verification_steps(verification));
	if (status != IR_COMPUTE_DONE) fprintf(stderr, "relation native status %d\n", status);
	assert(status == IR_COMPUTE_DONE && ir_verification_result(verification, &result));
	synthesis_steps = work.steps; verification_steps = ir_verification_steps(verification);
	ir_verification_destroy(verification);
	*environment = ir_elaboration_binding(&e->core, *environment, result.subject, work.term);
	if (descriptor) *descriptor = work.term;
	assert(*environment); return result;
}

static const struct ir_term *family(struct ir_runtime *r, int mode, const struct ir_term **recursive_label,
	const struct ir_term **prerequisite)
{
	struct ir_datatypes *data = &r->datatypes;
	const struct ir_term *self = key(r), *a = key(r), *b = key(r), *child = key(r);
	const struct ir_term *u0 = ir_universe(&r->pi, "0"), *u1 = ir_universe(&r->pi, "1");
	if (mode >= 5) {
		const struct ir_term *signature = data->indices_empty, *values = data->indices_empty;
		const struct ir_term *bound = mode == 5 ? u1 : u0;
		if (mode == 6) {
			const struct ir_term *i = key(r);
			signature = ir_datatype_indices_push(data, ir_universe(&r->pi, "9"), ir_universe(&r->pi, "10"),
				i->as.reference, signature);
			values = ir_datatype_arguments_push(data, ir_universe(&r->pi, "8"), values);
		}
		const struct ir_term *fiber = ir_datatype_code_apply(data, &r->cbpv, self, values);
		const struct ir_term *leaf = return_type(r, fiber, 1);
		if (mode == 5) {
			const struct ir_term *partial = return_type(r, u0, 0);
			const struct ir_term *quoted = ir_cbpv_apply(&r->cbpv, IR_CBPV_U, 1, &partial);
			leaf = ir_pi_type(&r->pi, quoted, a->as.reference, leaf);
		}
		const struct ir_term *step = ir_pi_type(&r->pi, fiber, child->as.reference, return_type(r, fiber, 1));
		const struct ir_term *zero = ir_label(&r->scalars, IR_LABEL_CONSTRUCTOR, "zero", 4);
		const struct ir_term *node = ir_label(&r->scalars, IR_LABEL_CONSTRUCTOR, "node", 4);
		*recursive_label = node;
		const struct ir_term *rows = ir_datatype_schemas_push(data, ir_datatype_schema(data, zero, self->as.reference, leaf),
			ir_datatype_schemas_push(data, ir_datatype_schema(data, node, self->as.reference, step), data->schemas_empty));
		return ir_datatype_family(data, ir_declaration(&r->language), bound, signature, rows);
	}
	const struct ir_term *signature = data->indices_empty, *indices = data->indices_empty;
	const struct ir_term *bound = mode && mode != 3 ? u1 : u0;
	const struct ir_term *nat = NULL;
	if (mode >= 3) {
		const struct ir_term *unused;
		nat = family(r, 0, &unused, NULL);
		if (prerequisite) *prerequisite = nat;
	}
	if (mode && mode != 3) {
		const struct ir_term *i = key(r);
		if (mode == 2) {
			const struct ir_term *j = key(r);
			signature = ir_datatype_indices_push(data, i, u0, j->as.reference, signature);
			indices = ir_datatype_arguments_push(data, b, indices);
		}
		signature = ir_datatype_indices_push(data, u0, u1, i->as.reference, signature);
		indices = ir_datatype_arguments_push(data, a, indices);
	}
	if (mode == 3) {
		const struct ir_term *i = key(r), *type = ir_datatype_type(data, nat, data->indices_empty);
		signature = ir_datatype_indices_push(data, type, u0, i->as.reference, signature);
		indices = ir_datatype_arguments_push(data, a, indices);
	}
	const struct ir_term *fiber = ir_datatype_code_apply(data, &r->cbpv, self, indices);
	const struct ir_term *result = return_type(r, fiber, 1);
	const struct ir_term *leaf = result, *step = ir_pi_type(&r->pi, fiber, child->as.reference, result);
	if (mode == 2) {
		leaf = ir_pi_type(&r->pi, a, b->as.reference, leaf);
		step = ir_pi_type(&r->pi, a, b->as.reference, step);
	}
	if (mode && mode != 3) {
		leaf = ir_pi_type(&r->pi, u0, a->as.reference, leaf);
		step = ir_pi_type(&r->pi, u0, a->as.reference, step);
	}
	const struct ir_term *zero = ir_label(&r->scalars, IR_LABEL_CONSTRUCTOR, "zero", 4);
	const struct ir_term *node = ir_label(&r->scalars, IR_LABEL_CONSTRUCTOR, "node", 4);
	if (mode == 3) {
		const struct ir_term *type = ir_datatype_type(data, nat, data->indices_empty);
		const struct ir_term *z = ir_datatype_value(data, nat, zero, data->arguments_empty);
		const struct ir_term *n = ir_datatype_value(data, nat, node,
			ir_datatype_arguments_push(data, a, data->arguments_empty));
		leaf = return_type(r, ir_datatype_code_apply(data, &r->cbpv, self,
			ir_datatype_arguments_push(data, z, data->indices_empty)), 1);
		step = ir_pi_type(&r->pi, type, a->as.reference,
			ir_pi_type(&r->pi, fiber, child->as.reference, return_type(r,
				ir_datatype_code_apply(data, &r->cbpv, self,
					ir_datatype_arguments_push(data, n, data->indices_empty)), 1)));
	}
	if (mode == 4) {
		const struct ir_term *type = ir_datatype_type(data, nat, data->indices_empty);
		const struct ir_term *target = ir_datatype_code_apply(data, &r->cbpv, self,
			ir_datatype_arguments_push(data, type, data->indices_empty));
		step = ir_pi_type(&r->pi, u0, a->as.reference,
			ir_pi_type(&r->pi, fiber, child->as.reference, return_type(r, target, 1)));
	}
	*recursive_label = node;
	const struct ir_term *rows = ir_datatype_schemas_push(data, ir_datatype_schema(data, zero, self->as.reference, leaf),
		ir_datatype_schemas_push(data, ir_datatype_schema(data, node, self->as.reference, step), data->schemas_empty));
	return ir_datatype_family(data, ir_declaration(&r->language), bound, signature, rows);
}

static void typed_case(int mode, const char *output, int reflexivity)
{
	struct ir_runtime r; struct ir_elaborator e;
	assert(ir_runtime_init(&r) && ir_elaborator_init(&e, &r));
	const struct ir_term *label, *prerequisite = NULL, *original = family(&r, mode, &label, &prerequisite);
	const struct ir_term *environment = e.core.empty;
	assert(original);
	if (prerequisite) infer(&r, &e, &environment,
		ir_datatype_code(&r.datatypes, prerequisite, r.datatypes.indices_empty), NULL);
	const struct ir_term *original_descriptor, *relation_descriptor, *branch_descriptor, *reflexivity_descriptor = NULL;
	infer(&r, &e, &environment, ir_datatype_code(&r.datatypes, original, r.datatypes.indices_empty), &original_descriptor);
	const struct ir_term *relation = ir_datatype_relation(&r.data_compute, original); assert(relation);
	const struct ir_term *again = ir_datatype_relation(&r.data_compute, original); assert(again);
	assert(ir_alpha_equal(relation, again) == 1);
	relation = normal(&r, relation);
	infer(&r, &e, &environment, ir_datatype_code(&r.datatypes, relation, r.datatypes.indices_empty), &relation_descriptor);
	const struct ir_term *signature, *schemas, *seal, *old_seal;
	assert(ir_datatype_family_view(&r.datatypes, relation, &seal, NULL, &signature, &schemas));
	assert(ir_datatype_family_view(&r.datatypes, original, &old_seal, NULL, NULL, NULL) && seal == old_seal);
	size_t index_count = 0; const struct ir_term *cursor = signature;
	while (cursor != r.datatypes.indices_empty) {
		assert(ir_datatype_indices_view(&r.datatypes, cursor, NULL, NULL, NULL, &cursor)); ++index_count;
	}
	size_t arity = mode == 0 || mode == 5 ? 0 : mode == 2 ? 2 : 1;
	assert(index_count == 3 * arity + 2);
	const struct ir_term *body, *domains[9];
	const struct ir_object *self, *fields_keys[9];
	assert(ir_datatype_schema_lookup(&r.datatypes, schemas, label, &self, &body) == 1);
	body = normal(&r, body);
	size_t fields = 0;
	while (ir_pi_view(&r.pi, body, NULL, NULL, NULL)) {
		assert(fields < 9);
		assert(ir_pi_view(&r.pi, body, &domains[fields], &fields_keys[fields], &body)); ++fields;
	}
	assert(fields == 3 * (mode >= 5 ? 1 : arity + 1));
	const struct ir_term *recursive_indices, *result_indices, *parts[3];
	assert(ir_datatype_self_indices(&r.datatypes, &r.cbpv, self, signature,
		domains[fields - 1], &recursive_indices) == 1);
	assert(ir_cbpv_view(&r.cbpv, IR_CBPV_F, body, parts));
	assert(parts[0] == r.cbpv.total && parts[1] == r.cbpv.empty_effects);
	assert(ir_datatype_self_indices(&r.datatypes, &r.cbpv, self, signature, parts[2], &result_indices) == 1);
	const struct ir_term *recursive_values[8], *result_values[8];
	for (size_t i = 0; i < index_count; ++i) {
		assert(ir_datatype_arguments_view(&r.datatypes, recursive_indices, &recursive_values[i], &recursive_indices));
		assert(ir_datatype_arguments_view(&r.datatypes, result_indices, &result_values[i], &result_indices));
	}
	assert(recursive_indices == r.datatypes.indices_empty && result_indices == r.datatypes.indices_empty);
	if (mode < 5)
		for (size_t i = 0; i < 3 * arity; ++i) assert(ir_reference_is(recursive_values[i], fields_keys[i]));
	assert(ir_reference_is(recursive_values[index_count - 2], fields_keys[fields - 3]));
	assert(ir_reference_is(recursive_values[index_count - 1], fields_keys[fields - 2]));
	if (mode == 1 || mode == 2)
		for (size_t i = 0; i < 3 * arity; ++i) assert(ir_reference_is(result_values[i], fields_keys[i]));
	if (mode == 2) {
		const struct ir_term *head, *arguments[2];
		assert(ir_spine(domains[5], 2, &head, arguments) && ir_reference_is(head, fields_keys[2]));
		assert(ir_reference_is(arguments[0], fields_keys[3]) && ir_reference_is(arguments[1], fields_keys[4]));
	}
	if (mode == 3) {
		const struct ir_term *relation_family, *origin;
		assert(ir_datatype_value_view(&r.datatypes, result_values[2], &relation_family, NULL, NULL));
		assert(ir_datatype_relation_origin(&r.data_compute, relation_family, &origin) == 1);
		assert(ir_alpha_equal(origin, prerequisite) == 1);
		assert(ir_free_occurs(result_values[2], fields_keys[2]) == 1);
	}
	if (mode == 4) {
		const struct ir_term *expected = ir_hott_act(&r.hott,
			ir_datatype_type(&r.datatypes, prerequisite, r.datatypes.indices_empty));
		assert(ir_alpha_equal(result_values[2], expected) == 1);
		assert(ir_free_occurs(result_values[2], fields_keys[2]) == 0);
	}
	if (mode == 6) {
		const struct ir_term *level = ir_universe(&r.pi, "8"), *canonical = ir_hott_act(&r.hott, level);
		assert(ir_alpha_equal(recursive_values[0], level) == 1 && ir_alpha_equal(recursive_values[1], level) == 1);
		assert(ir_alpha_equal(recursive_values[2], canonical) == 1 && ir_alpha_equal(result_values[2], canonical) == 1);
	}
	if (reflexivity) {
		const struct ir_term *program = ir_datatype_relation_reflexivity(&r.data_compute, original, relation);
		assert(program);
		fprintf(stderr, "relation reflexivity case %d\n", mode);
		struct ir_sequent reflected = infer(&r, &e, &environment, program, &reflexivity_descriptor);
		fprintf(stderr, "relation reflexivity proof %d: synthesis=%llu verification=%llu\n", mode,
			(unsigned long long)synthesis_steps, (unsigned long long)verification_steps);
		assert(reflected.kind == IR_COMPUTATION);
		if (mode == 6) {
			const struct ir_term *type_descriptor;
			struct ir_sequent formed = infer(&r, &e, &environment, reflected.classifier, &type_descriptor);
			assert(formed.kind == IR_COMPUTATION_TYPE && formed.classifier == ir_universe(&r.pi, "10"));
			const struct ir_term *proof = ir_inferred_claim(&r.inferred, type_descriptor);
			proof = ir_proof(&r.verifier, r.pi_rules.type_value, 1, &proof);
			struct ir_verification *verification = ir_verification_start(&r.verifier, proof); assert(verification);
			assert(ir_verification_advance(verification, 1000000) == IR_COMPUTE_ERROR);
			ir_verification_destroy(verification);
		}
	}
	/* An ordinary indexed relation uses the existing recursive IH contract.
	 * Partial motives retain partial quoted IHs; no HOTT eliminator is added. */
	const struct ir_term *z = key(&r), *motive = ir_lambda(r.graph, z->as.reference,
		return_type(&r, ir_universe(&r.pi, "0"), 0));
	motive = ir_datatype_motive_lift(&r.datatypes, relation, motive); assert(motive);
	const struct ir_term *branch = ir_datatype_branch_type(&r.data_compute, relation, label, motive); assert(branch);
	branch = normal(&r, branch);
	assert(infer(&r, &e, &environment, branch, &branch_descriptor).kind == IR_COMPUTATION_TYPE);
	cursor = branch;
	for (size_t i = 0; i < fields; ++i) assert(ir_pi_view(&r.pi, cursor, NULL, NULL, &cursor));
	const struct ir_term *ih;
	assert(ir_pi_view(&r.pi, cursor, &ih, NULL, NULL) && ir_cbpv_view(&r.cbpv, IR_CBPV_U, ih, &ih));
	assert(ir_cbpv_view(&r.cbpv, IR_CBPV_F, ih, parts) && parts[0] == r.cbpv.unspecified);
	if (output) {
		struct ir_module artifact; ir_module_init(&artifact, &r.pi); artifact.artifact = 1;
		const struct ir_term *ordinary = normal(&r, ir_datatype_relation_description(&r.datatypes, original));
		const struct ir_term *ordinary_descriptor;
		infer(&r, &e, &environment, ir_datatype_code(&r.datatypes, ordinary, r.datatypes.indices_empty), &ordinary_descriptor);
		assert(ir_module_emit(&artifact, NULL, IR_DEFINITION, "Original", original_descriptor, NULL));
		assert(ir_module_emit(&artifact, NULL, IR_DEFINITION, "Relation", relation_descriptor, NULL));
		assert(ir_module_emit(&artifact, NULL, IR_DEFINITION, "OrdinaryRelation", ordinary_descriptor, NULL));
		assert(ir_module_emit(&artifact, NULL, IR_DEFINITION, "Branch", branch_descriptor, NULL));
		if (reflexivity_descriptor)
			assert(ir_module_emit(&artifact, NULL, IR_DEFINITION, "Reflexivity", reflexivity_descriptor, NULL));
		struct ir_diagnostic diagnostic;
		assert(ir_module_save(output, &artifact, &diagnostic)); ir_module_destroy(&artifact);
	}
	ir_elaborator_destroy(&e); assert(ir_runtime_destroy(&r));
}

static size_t allocation_trial(size_t after, int mode)
{
	struct ir_runtime r; assert(ir_runtime_init(&r));
	const struct ir_term *label, *original = family(&r, mode, &label, NULL); assert(original);
	struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	const struct ir_term *relation = ir_datatype_relation(&r.data_compute, original);
	int failed = ir_memory_end(&memory);
	if (after == SIZE_MAX) assert(!failed && relation);
	else assert(failed && !relation);
	size_t count = memory.attempts; assert(ir_runtime_destroy(&r)); return count;
}

static size_t reflexivity_allocations(size_t after, int mode)
{
	struct ir_runtime r; assert(ir_runtime_init(&r));
	const struct ir_term *label, *original = family(&r, mode, &label, NULL);
	const struct ir_term *relation = ir_datatype_relation(&r.data_compute, original); assert(relation);
	struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	const struct ir_term *program = ir_datatype_relation_reflexivity(&r.data_compute, original, relation);
	int failed = ir_memory_end(&memory);
	if (after == SIZE_MAX) assert(!failed && program);
	else assert(failed && !program);
	size_t count = memory.attempts; assert(ir_runtime_destroy(&r)); return count;
}

static void guards(int reflexivity);

static void reflexivity_guards(void)
{
	struct ir_runtime r; struct ir_elaborator e;
	assert(ir_runtime_init(&r) && ir_elaborator_init(&e, &r));
	const struct ir_term *environment = e.core.empty, *label;
	const struct ir_term *original = family(&r, 0, &label, NULL);
	const struct ir_term *relation = normal(&r, ir_datatype_relation(&r.data_compute, original));
	infer(&r, &e, &environment, ir_datatype_code(&r.datatypes, original, r.datatypes.indices_empty), NULL);
	infer(&r, &e, &environment, ir_datatype_code(&r.datatypes, relation, r.datatypes.indices_empty), NULL);
	const struct ir_term *z = key(&r), *type = ir_datatype_type(&r.datatypes, original, r.datatypes.indices_empty);
	const struct ir_term *partial = ir_lambda(r.graph, z->as.reference, return_type(&r, type, 0));
	assert(ir_datatype_branch_type(&r.data_compute, original, label, partial));
	assert(!ir_datatype_branch_diagonal(&r.data_compute, original, label, partial, relation));
	const struct ir_term *other = family(&r, 0, &label, NULL);
	const struct ir_term *foreign = normal(&r, ir_datatype_relation(&r.data_compute, other));
	infer(&r, &e, &environment, ir_datatype_code(&r.datatypes, other, r.datatypes.indices_empty), NULL);
	infer(&r, &e, &environment, ir_datatype_code(&r.datatypes, foreign, r.datatypes.indices_empty), NULL);
	const struct ir_term *bad = ir_datatype_relation_reflexivity(&r.data_compute, original, foreign); assert(bad);
	const struct ir_term *request = ir_elaboration_request(&e.core, r.verifier.proof_empty_context, environment, bad);
	struct ir_compute work;
	ir_compute_init(&work, r.graph, r.verifier.computations, r.verifier.computation_count, request, IR_WEAK_HEAD);
	assert(ir_compute_advance(&work, 1000000) == IR_COMPUTE_ERROR);
	ir_elaborator_destroy(&e); assert(ir_runtime_destroy(&r));
	guards(1);
}

static void guards(int reflexivity)
{
	struct ir_runtime r; struct ir_elaborator e;
	assert(ir_runtime_init(&r) && ir_elaborator_init(&e, &r));
	const struct ir_term *environment = e.core.empty, *label;
	const struct ir_term *original = family(&r, 0, &label, NULL), *seal, *bound, *indices, *rows;
	assert(ir_datatype_family_view(&r.datatypes, original, &seal, &bound, &indices, &rows));
	const struct ir_term *first = ir_datatype_relation(&r.data_compute, original); assert(first);
	const struct ir_term *other = ir_datatype_family(&r.datatypes, ir_declaration(&r.language), bound, indices, rows);
	other = ir_datatype_relation(&r.data_compute, other);
	assert(other && ir_alpha_equal(first, other) == 0);
	/* Even phantom captures remain in the endpoint family metadata. */
	const struct ir_term *captured[2];
	for (size_t i = 0; i < 2; ++i) {
		const struct ir_term *value = ir_universe(&r.pi, i ? "1" : "0");
		const struct ir_term *captures = ir_datatype_captures_push(&r.datatypes, value, r.datatypes.captures_empty);
		const struct ir_term *schemas = ir_datatype_captured_schemas(&r.datatypes, captures, rows);
		const struct ir_term *input = ir_datatype_family(&r.datatypes, seal, bound, indices, schemas);
		infer(&r, &e, &environment, ir_datatype_code(&r.datatypes, input, r.datatypes.indices_empty), NULL);
		captured[i] = normal(&r, ir_datatype_relation(&r.data_compute, input));
		infer(&r, &e, &environment, ir_datatype_code(&r.datatypes, captured[i], r.datatypes.indices_empty), NULL);
		if (reflexivity) infer(&r, &e, &environment,
			ir_datatype_relation_reflexivity(&r.data_compute, input, captured[i]), NULL);
	}
	assert(ir_alpha_equal(captured[0], captured[1]) == 0);
	const struct ir_term *empty = ir_datatype_family(&r.datatypes, seal, bound, indices, r.datatypes.schemas_empty);
	infer(&r, &e, &environment, ir_datatype_code(&r.datatypes, empty, r.datatypes.indices_empty), NULL);
	const struct ir_term *relation = ir_datatype_relation(&r.data_compute, empty); assert(relation);
	infer(&r, &e, &environment, ir_datatype_code(&r.datatypes, normal(&r, relation), r.datatypes.indices_empty), NULL);
	if (reflexivity) infer(&r, &e, &environment,
		ir_datatype_relation_reflexivity(&r.data_compute, empty, normal(&r, relation)), NULL);
	/* Raw malformed/unsupported descriptions grant no admission. */
	const struct ir_term *self = key(&r), *a = key(&r), *b = key(&r);
	const struct ir_term *bad[] = {
		return_type(&r, self, 0),
		ir_pi_type(&r.pi, self, a->as.reference, ir_pi_type(&r.pi, a, b->as.reference, return_type(&r, self, 1))),
		ir_pi_type(&r.pi, ir_cbpv_apply(&r.cbpv, IR_CBPV_U, 1,
			(const struct ir_term *[]){return_type(&r, self, 1)}), a->as.reference, return_type(&r, self, 1))
	};
	for (size_t i = 0; i < sizeof(bad)/sizeof(*bad); ++i) {
		const struct ir_term *schema = ir_datatype_schema(&r.datatypes, label, self->as.reference, bad[i]);
		const struct ir_term *schemas = ir_datatype_schemas_push(&r.datatypes, schema, r.datatypes.schemas_empty);
		const struct ir_term *input = ir_datatype_family(&r.datatypes, seal, bound, indices, schemas);
		assert(!ir_datatype_relation(&r.data_compute, input));
	}
	ir_elaborator_destroy(&e); assert(ir_runtime_destroy(&r));
}

static size_t scoped_trial(size_t after, int mode, const char *output)
{
	struct ir_runtime r; struct ir_elaborator e;
	assert(ir_runtime_init(&r) && ir_elaborator_init(&e, &r));
	struct ir_datatypes *data = &r.datatypes;
	const struct ir_term *x = key(&r), *a = key(&r), *b = key(&r), *p = key(&r), *q = key(&r);
	const struct ir_term *self = key(&r), *field = key(&r), *child = key(&r);
	const struct ir_term *level = ir_universe(&r.pi, "0");
	const struct ir_term *label = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "box", 3);
	const struct ir_term *signature = data->indices_empty, *values = data->indices_empty;
	if (mode == 3) {
		const struct ir_term *i = key(&r);
		signature = ir_datatype_indices_push(data, x, level, i->as.reference, signature);
		values = ir_datatype_arguments_push(data, field, values);
	}
	const struct ir_term *fiber = ir_datatype_code_apply(data, &r.cbpv, self, values);
	const struct ir_term *body = return_type(&r, fiber, 1);
	if (mode == 2) body = ir_pi_type(&r.pi, fiber, child->as.reference, body);
	if (mode != 1) body = ir_pi_type(&r.pi, x, field->as.reference, body);
	const struct ir_term *rows = ir_datatype_schemas_push(data,
		ir_datatype_schema(data, label, self->as.reference, body), data->schemas_empty);
	const struct ir_term *captures = ir_datatype_captures_push(data, x, data->captures_empty);
	rows = ir_datatype_captured_schemas(data, captures, rows);
	const struct ir_term *original = ir_datatype_family(data, ir_declaration(&r.language), level, signature, rows);
	struct ir_boundary entry = {x->as.reference, a, b, p};
	struct ir_action_scope scope = {.hott = &r.hott, .count = 1, .boundaries = &entry, .body = original,
		.environment = ir_hott_boundary(&r.hott, r.hott.empty, a, b, p),
		.abstraction = ir_lambda(r.graph, x->as.reference, original)};
	struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	const struct ir_term *relation = ir_datatype_relation_description_scoped(&r.data_compute, &scope);
	int failed = ir_memory_end(&memory);
	size_t attempts = memory.attempts;
	if (after != SIZE_MAX) {
		assert(failed && !relation);
		ir_elaborator_destroy(&e); assert(ir_runtime_destroy(&r)); return attempts;
	}
	assert(!failed && relation);
	entry.witness = q;
	scope.environment = ir_hott_boundary(&r.hott, r.hott.empty, a, b, q);
	const struct ir_term *other = ir_datatype_relation_description_scoped(&r.data_compute, &scope);
	assert(other && ir_alpha_equal(normal(&r, relation), normal(&r, other)) == 0);
	const struct ir_term *unused = key(&r);
	struct ir_boundary extended[] = {entry, {unused->as.reference, a, b, q}};
	struct ir_action_scope extra = scope;
	extra.count = 2; extra.boundaries = extended;
	extra.environment = ir_hott_boundary(&r.hott, scope.environment, a, b, q);
	extra.abstraction = ir_lambda(r.graph, x->as.reference, ir_lambda(r.graph, unused->as.reference, original));
	const struct ir_term *same = ir_datatype_relation_description_scoped(&r.data_compute, &extra);
	assert(same && ir_alpha_equal(normal(&r, other), normal(&r, same)) == 1);
	const struct ir_term *foreign = ir_datatype_family(data, ir_declaration(&r.language), level, signature, rows);
	extra = scope; extra.body = foreign;
	extra.abstraction = ir_lambda(r.graph, x->as.reference, foreign);
	const struct ir_term *distinct = ir_datatype_relation_description_scoped(&r.data_compute, &extra);
	assert(distinct && ir_alpha_equal(normal(&r, other), normal(&r, distinct)) == 0);
	extra = scope; extra.left = a;
	assert(!ir_datatype_relation_description_scoped(&r.data_compute, &extra));
	extra = scope; extra.boundaries = NULL;
	assert(!ir_datatype_relation_description_scoped(&r.data_compute, &extra));
	relation = normal(&r, relation);
	assert(ir_free_occurs(relation, x->as.reference) == 0);
	assert(ir_free_occurs(relation, q->as.reference) == 0);
	assert(ir_datatype_relation_origin(&r.data_compute, relation, NULL) == 0);
	const struct ir_term *environment = e.core.empty;
	const struct ir_term *witness_type = ir_hott_instance(&r.hott, ir_hott_act(&r.hott, level), a, b);
	const struct ir_term *program = ir_datatype_code(data, relation, data->indices_empty);
	const struct ir_term *domains[] = {level, level, witness_type, witness_type};
	const struct ir_term *variables[] = {a, b, p, q};
	for (size_t i = 4; program && i; --i)
		program = ir_typed_lambda(&r.pi, domains[i - 1], variables[i - 1]->as.reference, program);
	const struct ir_term *descriptor;
	assert(infer(&r, &e, &environment, program, &descriptor).kind == IR_COMPUTATION);
	if (mode == 0) {
		const struct ir_term *wrong_type = ir_hott_instance(&r.hott, ir_hott_act(&r.hott, level), a, a);
		const struct ir_term *bad = ir_datatype_code(data, relation, data->indices_empty);
		for (size_t i = 4; bad && i; --i)
			bad = ir_typed_lambda(&r.pi, i == 3 ? wrong_type : domains[i - 1], variables[i - 1]->as.reference, bad);
		const struct ir_term *request = ir_elaboration_request(&e.core, r.verifier.proof_empty_context, e.core.empty, bad);
		struct ir_compute work;
		ir_compute_init(&work, r.graph, r.verifier.computations, r.verifier.computation_count, request, IR_WEAK_HEAD);
		assert(ir_compute_advance(&work, 1000000) == IR_COMPUTE_ERROR);
	}
	if (output) {
		struct ir_module artifact; ir_module_init(&artifact, &r.pi); artifact.artifact = 1;
		assert(ir_module_emit(&artifact, NULL, IR_DEFINITION, "Scoped", descriptor, NULL));
		const struct ir_term *original_function = ir_typed_lambda(&r.pi, level, x->as.reference,
			ir_datatype_code(data, original, data->indices_empty));
		const struct ir_term *original_descriptor;
		infer(&r, &e, &environment, original_function, &original_descriptor);
		assert(ir_module_emit(&artifact, NULL, IR_DEFINITION, "Original", original_descriptor, NULL));
		struct ir_diagnostic diagnostic;
		assert(ir_module_save(output, &artifact, &diagnostic)); ir_module_destroy(&artifact);
	}
	ir_elaborator_destroy(&e); assert(ir_runtime_destroy(&r)); return attempts;
}

int main(int argc, char **argv)
{
	if ((argc == 2 || argc == 3) && !strcmp(argv[1], "--scoped")) {
		size_t counts[4];
		for (int mode = 0; mode < 4; ++mode) {
			counts[mode] = scoped_trial(SIZE_MAX, mode, argc == 3 && mode == 3 ? argv[2] : NULL);
			for (size_t i = 0; i < counts[mode]; ++i) scoped_trial(i, mode, NULL);
		}
		if (argc == 2)
			printf("relation-scoped: typed varying/phantom/recursive/indexed captures, selected witnesses, nominal/unused-boundary guards and %zu/%zu/%zu/%zu construction faults passed\n", counts[0], counts[1], counts[2], counts[3]);
		return 0;
	}
	if (argc >= 2 && (!strcmp(argv[1], "--reflexivity") || !strcmp(argv[1], "--reflexivity-tests") ||
		!strcmp(argv[1], "--reflexivity-case"))) inference_limit = 6000000;
	if (argc == 3 && !strcmp(argv[1], "--reflexivity-case")) {
		assert(argv[2][0] >= '0' && argv[2][0] <= '6' && !argv[2][1]);
		typed_case(argv[2][0] - '0', NULL, 1); return 0;
	}
	if (argc == 3 && !strcmp(argv[1], "--reflexivity")) { typed_case(2, argv[2], 1); return 0; }
	if (argc == 2 && (!strcmp(argv[1], "--reflexivity") || !strcmp(argv[1], "--reflexivity-tests"))) {
		/* The make target first constructs/independently checks the full
		 * dependent-index fixture. Avoid constructing that expensive theorem
		 * again while its CLI consumers run; they freshly check its evidence. */
		for (int mode = 0; mode < 7; ++mode)
			if (mode != 2 || !strcmp(argv[1], "--reflexivity")) typed_case(mode, NULL, 1);
		reflexivity_guards();
		size_t counts[4]; const int modes[] = {0, 2, 3, 4};
		for (size_t j = 0; j < 4; ++j) {
			counts[j] = reflexivity_allocations(SIZE_MAX, modes[j]);
			for (size_t i = 0; i < counts[j]; ++i) reflexivity_allocations(i, modes[j]);
		}
		printf("relation-reflexivity: native checked original induction, full canonical index diagonals, recursive IH extraction without quality promotion, rejected foreign relation and %zu/%zu/%zu/%zu construction faults passed\n", counts[0], counts[1], counts[2], counts[3]);
		return 0;
	}
	if (argc == 2) { typed_case(2, argv[1], 0); return 0; }
	assert(argc == 1);
	for (int mode = 0; mode < 5; ++mode) {
		typed_case(mode, NULL, 0);
	}
	guards(0);
	size_t plain = allocation_trial(SIZE_MAX, 0), dependent = allocation_trial(SIZE_MAX, 2);
	size_t value = allocation_trial(SIZE_MAX, 3), changed = allocation_trial(SIZE_MAX, 4);
	for (size_t i = 0; i < plain; ++i) allocation_trial(i, 0);
	for (size_t i = 0; i < dependent; ++i) allocation_trial(i, 2);
	for (size_t i = 0; i < value; ++i) allocation_trial(i, 3);
	for (size_t i = 0; i < changed; ++i) allocation_trial(i, 4);
	printf("datatype-relation: finite dependent/code/value/changed indices, selected witnesses, native schemas and partial recursive IHs, nominal/capture guards and %zu uniform/%zu dependent/%zu value/%zu changed construction faults passed\n", plain, dependent, value, changed);
	return 0;
}
