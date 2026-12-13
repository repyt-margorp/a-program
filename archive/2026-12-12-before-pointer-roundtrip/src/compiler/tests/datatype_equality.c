#include "datatype_relation.h"
#include "datatype_induction.h"
#include "datatype_signature.h"
#include "declaration.h"
#include "elaborator.h"
#include "memory.h"
#include "module.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static const struct ir_term *key(struct ir_runtime *r)
{
	const struct ir_object *object = ir_object_create(r->graph, IR_BINDER, NULL, NULL);
	return object ? ir_reference(r->graph, object) : NULL;
}

static const struct ir_term *return_type(struct ir_runtime *r, const struct ir_term *type)
{
	return type ? ir_cbpv_apply(&r->cbpv, IR_CBPV_F, 3,
		(const struct ir_term *[]){r->cbpv.total, r->cbpv.empty_effects, type}) : NULL;
}

static const struct ir_term *family(struct ir_runtime *r, int indexed, const struct ir_term **label)
{
	struct ir_datatypes *data = &r->datatypes;
	const struct ir_term *self = key(r), *a = key(r), *b = key(r);
	const struct ir_term *u0 = ir_universe(&r->pi, "0"), *u1 = ir_universe(&r->pi, "1");
	const struct ir_term *indices = data->indices_empty, *arguments = data->indices_empty;
	if (indexed) {
		indices = ir_datatype_indices_push(data, u0, u1, a->as.reference, indices);
		arguments = ir_datatype_arguments_push(data, b, arguments);
	}
	const struct ir_term *instance = ir_datatype_code_apply(data, &r->cbpv, self, arguments);
	const struct ir_term *body = return_type(r, instance);
	if (indexed) body = ir_pi_type(&r->pi, u0, b->as.reference, body);
	*label = ir_label(&r->scalars, IR_LABEL_CONSTRUCTOR, "box", 3);
	const struct ir_term *row = ir_datatype_schema(data, *label, self->as.reference, body);
	const struct ir_term *rows = row ? ir_datatype_schemas_push(data, row, data->schemas_empty) : NULL;
	return rows ? ir_datatype_family(data, ir_declaration(&r->language), indexed ? u1 : u0, indices, rows) : NULL;
}

static struct ir_sequent check(struct ir_runtime *r, const struct ir_term *proof, int valid)
{
	assert(proof);
	if (valid) assert(ir_verifier_exportable(&r->verifier, proof) == 1);
	struct ir_verification *work = ir_verification_start(&r->verifier, proof); assert(work);
	enum ir_compute_status status = ir_verification_advance(work, 3000000);
	struct ir_sequent result = {0};
	if (valid) {
		if (status != IR_COMPUTE_DONE) fprintf(stderr, "recipe native status %d\n", status);
		assert(status == IR_COMPUTE_DONE && ir_verification_result(work, &result));
	} else assert(status == IR_COMPUTE_ERROR);
	ir_verification_destroy(work); return result;
}

static const struct ir_term *infer(struct ir_runtime *r, struct ir_elaborator *e,
	const struct ir_term **environment, const struct ir_term *term, struct ir_sequent *sequent)
{
	const struct ir_term *request = ir_elaboration_request(&e->core, r->verifier.proof_empty_context, *environment, term);
	struct ir_compute work;
	ir_compute_init(&work, r->graph, r->verifier.computations, r->verifier.computation_count, request, IR_WEAK_HEAD);
	enum ir_compute_status status = ir_compute_advance(&work, 3000000);
	if (status != IR_COMPUTE_DONE) {
		fprintf(stderr, "recipe source status %d after %llu\n", status, (unsigned long long)work.steps);
		struct ir_module failed; ir_module_init(&failed, &r->pi); failed.artifact = 1;
		struct ir_diagnostic diagnostic = {0};
		assert(ir_module_emit(&failed, NULL, IR_DEFINITION, "requested", term, NULL));
		assert(ir_module_emit(&failed, NULL, IR_DEFINITION, "failed", work.term, NULL));
		assert(ir_module_save("/tmp/a-program-relation-description-unit-failure.a", &failed, &diagnostic));
		ir_module_destroy(&failed);
	}
	assert(status == IR_COMPUTE_DONE);
	const struct ir_term *proof = ir_inferred_claim(&r->inferred, work.term); assert(proof);
	struct ir_sequent result = check(r, proof, 1);
	*environment = ir_elaboration_binding(&e->core, *environment, result.subject, work.term); assert(*environment);
	if (sequent) *sequent = result;
	return proof;
}

static void reject_source(struct ir_runtime *r, struct ir_elaborator *e,
	const struct ir_term *environment, const struct ir_term *term)
{
	const struct ir_term *request = ir_elaboration_request(&e->core, r->verifier.proof_empty_context, environment, term);
	struct ir_compute work;
	ir_compute_init(&work, r->graph, r->verifier.computations, r->verifier.computation_count, request, IR_WEAK_HEAD);
	assert(ir_compute_advance(&work, 3000000) == IR_COMPUTE_ERROR);
}

struct premise_query {
	const struct ir_term *operation, *selected;
	size_t position;
};

static int select_premise(void *state, const struct ir_proof_rule *rule, const struct ir_term *const *arguments)
{
	struct premise_query *query = state;
	if (rule->operation != query->operation) return 0;
	query->selected = arguments[query->position]; return 1;
}

static const struct ir_term *premise(struct ir_runtime *r, const struct ir_term *proof,
	const struct ir_term *operation, size_t position)
{
	struct premise_query query = {operation, NULL, position};
	const struct ir_term *selected;
	assert(ir_proof_find(&r->verifier, proof, select_premise, &query, &selected) == 1 && query.selected);
	return query.selected;
}

static const struct ir_term *recipe(struct ir_runtime *r, const struct ir_term *code,
	const struct ir_term *rows, const struct ir_term *original)
{
	return ir_proof(&r->verifier, r->data_rules.relation_schemas, 3,
		(const struct ir_term *[]){code, rows, original});
}

static const struct ir_term *normal(struct ir_runtime *r, const struct ir_term *term)
{
	struct ir_compute work;
	ir_compute_init(&work, r->graph, r->conversion.rules, r->conversion.rule_count, term, IR_NORMAL_FORM);
	assert(ir_compute_advance(&work, 1000000) == IR_COMPUTE_DONE); return work.term;
}

static size_t allocations(size_t after)
{
	struct ir_runtime r; assert(ir_runtime_init(&r));
	const struct ir_term *label, *original = family(&r, 1, &label); assert(original);
	struct ir_memory_scope memory;
	ir_memory_begin(&memory, after);
	const struct ir_term *result = ir_datatype_relation(&r.data_compute, original);
	size_t count = memory.attempts;
	int failed = ir_memory_end(&memory);
	if (after == SIZE_MAX) assert(result && !failed);
	else assert(!result && failed);
	assert(ir_runtime_destroy(&r)); return count;
}

static size_t native_allocations(const char *text, size_t length, size_t after)
{
	struct ir_runtime r; assert(ir_runtime_init(&r));
	struct ir_module artifact; ir_module_init(&artifact, &r.pi);
	struct ir_diagnostic diagnostic = {0};
	assert(ir_module_read(&artifact, text, length, 0, NULL, &diagnostic));
	const struct ir_term *proof = ir_module_export(&artifact, "Recipe", 6); assert(proof);
	struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	struct ir_verification *verification = ir_verification_start(&r.verifier, proof);
	enum ir_compute_status status = verification ?
		ir_verification_advance(verification, 3000000) : IR_COMPUTE_FAULT;
	int failed = ir_memory_end(&memory);
	if (after == SIZE_MAX) {
		assert(!failed && status == IR_COMPUTE_DONE && ir_verification_result(verification, NULL));
	} else assert(failed && status == IR_COMPUTE_FAULT &&
		(!verification || !ir_verification_result(verification, NULL)));
	if (verification) ir_verification_destroy(verification);
	size_t count = memory.attempts;
	ir_module_destroy(&artifact); assert(ir_runtime_destroy(&r)); return count;
}

int main(int argc, char **argv)
{
	assert(argc <= 2);
	struct ir_runtime r; struct ir_elaborator e;
	assert(ir_runtime_init(&r) && ir_elaborator_init(&e, &r));
	struct ir_datatypes *data = &r.datatypes;
	const struct ir_term *environment = e.core.empty, *label;
	const struct ir_term *original = family(&r, 1, &label), *seal, *bound, *signature, *rows;
	assert(original && ir_datatype_family_view(data, original, &seal, NULL, NULL, NULL));
	fprintf(stderr, "recipe native case: original code\n");
	const struct ir_term *original_code = ir_datatype_code(data, original, data->indices_empty);
	const struct ir_term *code_p = infer(&r, &e, &environment, original_code, NULL);
	const struct ir_term *expanded = ir_datatype_relation_description(data, original); assert(expanded);
	expanded = normal(&r, expanded);
	assert(ir_datatype_family_view(data, expanded, NULL, &bound, &signature, &rows));
	fprintf(stderr, "recipe native case: ordinary expansion\n");
	const struct ir_term *expanded_p = infer(&r, &e, &environment, ir_datatype_code(data, expanded, data->indices_empty), NULL);
	const struct ir_term *rows_p = premise(&r, expanded_p, r.data_rules.code, 0);
	fprintf(stderr, "recipe native case: native introduction\n");
	const struct ir_term *recipe_p = recipe(&r, code_p, rows_p, original);
	struct ir_sequent described = check(&r, recipe_p, 1);
	assert(ir_datatype_relation_schemas_view(data, described.subject, NULL));
	const struct ir_term *relation = ir_datatype_relation(&r.data_compute, original); assert(relation);
	assert(ir_datatype_relation_origin(&r.data_compute, relation, NULL) == 1);
	assert(ir_datatype_relation_origin(&r.data_compute, normal(&r, relation), NULL) == 1);
	fprintf(stderr, "recipe native case: source reconstruction\n");
	const struct ir_term *relation_p = infer(&r, &e, &environment, ir_datatype_code(data, relation, data->indices_empty), NULL);
	const struct ir_term *other = family(&r, 1, &label); assert(other);
	fprintf(stderr, "recipe native case: foreign code premise\n");
	const struct ir_term *other_p = infer(&r, &e, &environment, ir_datatype_code(data, other, data->indices_empty), NULL);
	check(&r, recipe(&r, other_p, rows_p, original), 0);
	check(&r, recipe(&r, code_p, premise(&r, code_p, r.data_rules.code, 0), original), 0);
	const struct ir_term *signature_p = premise(&r, rows_p, r.data_rules.schema, 0);
	const struct ir_term *empty_rows = ir_proof(&r.verifier, r.data_rules.schemas_empty, 1, &signature_p);
	check(&r, empty_rows, 1); check(&r, recipe(&r, code_p, empty_rows, original), 0);
	const struct ir_term *extra_label = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "extra", 5);
	const struct ir_term *row_body_p = premise(&r, rows_p, r.data_rules.schema, 1);
	const struct ir_term *row_self = premise(&r, rows_p, r.data_rules.schema, 3);
	const struct ir_term *extra_row = ir_proof(&r.verifier, r.data_rules.schema, 4,
		(const struct ir_term *[]){signature_p, row_body_p, extra_label, row_self});
	check(&r, extra_row, 1);
	const struct ir_term *extra_rows = ir_proof(&r.verifier, r.data_rules.schemas_push, 2,
		(const struct ir_term *[]){extra_row, rows_p});
	check(&r, extra_rows, 1); check(&r, recipe(&r, code_p, extra_rows, original), 0);
	check(&r, ir_proof(&r.verifier, r.data_rules.schemas_push, 2,
		(const struct ir_term *[]){extra_row, recipe_p}), 0);
	check(&r, ir_proof(&r.verifier, r.data_rules.code, 2,
		(const struct ir_term *[]){ir_sequent_term(&r.verifier, &described), seal}), 0);
	const struct ir_term *forced = ir_cbpv_apply(&r.cbpv, IR_CBPV_FORCE, 1, &original_code);
	fprintf(stderr, "recipe native case: computation premise\n");
	check(&r, recipe(&r, infer(&r, &e, &environment, forced, NULL), rows_p, original), 0);
	const struct ir_term *u0_p = infer(&r, &e, &environment, ir_universe(&r.pi, "0"), NULL);
	const struct ir_term *context = ir_proof(&r.verifier, r.verifier.proof_context_of, 1, &code_p);
	const struct ir_term *variable = key(&r);
	context = ir_proof(&r.verifier, r.verifier.proof_context_extend, 3, (const struct ir_term *[]){context, u0_p, variable});
	const struct ir_term *weakened = ir_proof(&r.verifier, r.verifier.proof_weaken, 2, (const struct ir_term *[]){rows_p, context});
	check(&r, weakened, 1); check(&r, recipe(&r, code_p, weakened, original), 0);
	const struct ir_term *wrong = ir_datatype_family(data, seal, ir_universe(&r.pi, "2"), signature, rows);
	fprintf(stderr, "recipe native case: changed universe\n");
	const struct ir_term *wrong_p = infer(&r, &e, &environment, ir_datatype_code(data, wrong, data->indices_empty), NULL);
	check(&r, recipe(&r, code_p, premise(&r, wrong_p, r.data_rules.code, 0), original), 0);
	const struct ir_term *old_signature;
	assert(ir_datatype_family_view(data, original, NULL, NULL, &old_signature, NULL));
	reject_source(&r, &e, environment, ir_datatype_code(data,
		ir_datatype_family(data, seal, bound, old_signature, described.subject), data->indices_empty));
	reject_source(&r, &e, environment, ir_datatype_code(data,
		ir_datatype_family(data, seal, ir_universe(&r.pi, "2"), signature, described.subject), data->indices_empty));
	const struct ir_term *foreign = ir_datatype_family(data, ir_declaration(&r.language), bound, signature, described.subject);
	fprintf(stderr, "recipe native case: foreign declaration\n");
	infer(&r, &e, &environment, ir_datatype_code(data, foreign, data->indices_empty), NULL);
	assert(ir_datatype_relation_origin(&r.data_compute, foreign, NULL) == 0);
	const struct ir_term *unit_label, *unit = family(&r, 0, &unit_label); assert(unit);
	const struct ir_term *unit_type = ir_datatype_type(data, unit, data->indices_empty);
	fprintf(stderr, "recipe native case: closed constructor argument\n");
	infer(&r, &e, &environment, unit_type, NULL);
	const struct ir_term *old_arguments = ir_datatype_arguments_push(data, unit_type, data->arguments_empty);
	const struct ir_term *old_value = ir_datatype_value(data, original, label, old_arguments);
	const struct ir_term *witness = ir_hott_act(&r.hott, unit_type);
	const struct ir_term *triples = ir_datatype_arguments_push(data, unit_type,
		ir_datatype_arguments_push(data, unit_type, ir_datatype_arguments_push(data, witness, data->arguments_empty)));
	const struct ir_term *value = ir_datatype_value(data, relation, label, triples);
	struct ir_sequent admitted;
	fprintf(stderr, "recipe native case: canonical constructor value\n");
	infer(&r, &e, &environment, value, &admitted); assert(ir_alpha_equal(value, admitted.subject) == 1);
	const struct ir_term *normalized_value = ir_datatype_value(data, normal(&r, relation), label, triples);
	assert(ir_alpha_equal(normal(&r, value), normal(&r, normalized_value)) == 1);
	assert(ir_alpha_equal(normal(&r, value), normal(&r, ir_hott_act(&r.hott, old_value))) == 1);
	char *native_text; size_t native_length;
	{
		struct ir_module artifact; ir_module_init(&artifact, &r.pi); artifact.artifact = 1;
		assert(ir_module_emit(&artifact, NULL, IR_DEFINITION, "Original", code_p, NULL));
		assert(ir_module_emit(&artifact, NULL, IR_DEFINITION, "Ordinary", expanded_p, NULL));
		assert(ir_module_emit(&artifact, NULL, IR_DEFINITION, "Recipe", recipe_p, NULL));
		assert(ir_module_emit(&artifact, NULL, IR_DEFINITION, "Relation", relation_p, NULL));
		struct ir_diagnostic diagnostic = {0};
		if (argc == 2) assert(ir_module_save(argv[1], &artifact, &diagnostic));
		FILE *stream = tmpfile(); assert(stream && ir_module_write(stream, &artifact, &diagnostic));
		long length = ftell(stream); assert(length > 0);
		native_length = (size_t)length; native_text = malloc(native_length); assert(native_text);
		assert(!fseek(stream, 0, SEEK_SET) && fread(native_text, 1, native_length, stream) == native_length);
		assert(!fclose(stream));
		ir_module_destroy(&artifact);
	}
	ir_elaborator_destroy(&e); assert(ir_runtime_destroy(&r));
	size_t count = allocations(SIZE_MAX);
	for (size_t i = 0; i < count; ++i) allocations(i);
	size_t native_count = native_allocations(native_text, native_length, SIZE_MAX);
	for (size_t i = 0; i < native_count; ++i) native_allocations(native_text, native_length, i);
	free(native_text);
	printf("relation-description: checked canonical recipes, rejected code/rows/bound/phase/context forgeries, nominal origin, normalization/folding stability and %zu construction/%zu native verification faults passed\n", count, native_count);
	return 0;
}
