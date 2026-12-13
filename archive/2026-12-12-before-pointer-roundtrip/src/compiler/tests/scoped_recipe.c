#include "datatype_relation.h"
#include "datatype_signature.h"
#include "declaration.h"
#include "elaborator.h"
#include "module.h"
#include "memory.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static const struct ir_term *key(struct ir_runtime *r)
{ return ir_reference(r->graph, ir_object_create(r->graph, IR_BINDER, NULL, NULL)); }
static const struct ir_term *p1(struct ir_runtime *r, const struct ir_term *op, const struct ir_term *a)
{ return ir_proof(&r->verifier, op, 1, &a); }
static const struct ir_term *p2(struct ir_runtime *r, const struct ir_term *op, const struct ir_term *a, const struct ir_term *b)
{ return ir_proof(&r->verifier, op, 2, (const struct ir_term *[]){a, b}); }
static const struct ir_term *p3(struct ir_runtime *r, const struct ir_term *op, const struct ir_term *a, const struct ir_term *b, const struct ir_term *c)
{ return ir_proof(&r->verifier, op, 3, (const struct ir_term *[]){a, b, c}); }
static const struct ir_term *var(struct ir_runtime *r, const struct ir_term *context, const struct ir_term *name)
{ return p2(r, r->verifier.proof_variable, context, name); }
static const struct ir_term *universe(struct ir_runtime *r, const struct ir_term *context)
{ return p2(r, r->pi_rules.universe, context, ir_universe(&r->pi, "0")); }

static struct ir_sequent check(struct ir_runtime *r, const struct ir_term *proof, int valid)
{
	assert(proof);
	struct ir_verification *work = ir_verification_start(&r->verifier, proof); assert(work);
	enum ir_compute_status status = ir_verification_advance(work, 3000000);
	struct ir_sequent result = {0};
	if (status != (valid ? IR_COMPUTE_DONE : IR_COMPUTE_ERROR)) fprintf(stderr, "scoped recipe expected %d status %d\n", valid, status);
	assert(status == (valid ? IR_COMPUTE_DONE : IR_COMPUTE_ERROR));
	assert(ir_verification_result(work, &result) == valid);
	ir_verification_destroy(work); return result;
}

static const struct ir_term *normal(struct ir_runtime *r, const struct ir_term *term)
{
	struct ir_compute work;
	ir_compute_init(&work, r->graph, r->conversion.rules, r->conversion.rule_count, term, IR_NORMAL_FORM);
	assert(ir_compute_advance(&work, 100000) == IR_COMPUTE_DONE); return work.term;
}

static const struct ir_term *infer(struct ir_runtime *r, struct ir_elaborator *e, const struct ir_term *context,
	const struct ir_term **environment, const struct ir_term *term)
{
	const struct ir_term *request = ir_elaboration_request(&e->core, context, *environment, term);
	struct ir_compute work;
	ir_compute_init(&work, r->graph, r->verifier.computations, r->verifier.computation_count, request, IR_WEAK_HEAD);
	enum ir_compute_status status = ir_compute_advance(&work, 3000000);
	if (status != IR_COMPUTE_DONE) fprintf(stderr, "scoped recipe source status %d after %llu\n", status, (unsigned long long)work.steps);
	assert(status == IR_COMPUTE_DONE);
	const struct ir_term *proof = ir_inferred_claim(&r->inferred, work.term);
	struct ir_sequent result = check(r, proof, 1);
	*environment = ir_elaboration_binding(&e->core, *environment, result.subject, work.term);
	assert(*environment); return proof;
}

struct rows_query { const struct ir_term *operation, *rows; };
static int select_rows(void *state, const struct ir_proof_rule *rule, const struct ir_term *const *arguments)
{
	struct rows_query *query = state;
	if (rule->operation != query->operation) return 0;
	query->rows = arguments[0]; return 1;
}

static const struct ir_term *rows_of(struct ir_runtime *r, const struct ir_term *code)
{
	struct rows_query query = {r->data_rules.code, NULL}; const struct ir_term *found;
	assert(ir_proof_find(&r->verifier, code, select_rows, &query, &found) == 1 && query.rows);
	return query.rows;
}

static const struct ir_term *recipe(struct ir_runtime *r, const struct ir_term *code,
	const struct ir_term *boundary, const struct ir_term *rows, const struct ir_term *original)
{
	return ir_proof(&r->verifier, r->data_hott.relation_schemas, 4,
		(const struct ir_term *[]){code, boundary, rows, original});
}

static void trial(int indexed, const char *output, char **text, size_t *length)
{
	struct ir_runtime r; struct ir_elaborator e;
	assert(ir_runtime_init(&r) && ir_elaborator_init(&e, &r));
	struct ir_datatypes *data = &r.datatypes;
	const struct ir_term *empty = r.verifier.proof_empty_context, *u0 = ir_universe(&r.pi, "0");
	const struct ir_term *x = key(&r), *a = key(&r), *b = key(&r), *p = key(&r), *q = key(&r);
	const struct ir_term *source = p3(&r, r.verifier.proof_context_extend, empty, universe(&r, empty), x);
	const struct ir_term *ga = p3(&r, r.verifier.proof_context_extend, empty, universe(&r, empty), a);
	const struct ir_term *gab = p3(&r, r.verifier.proof_context_extend, ga, universe(&r, ga), b);
	const struct ir_term *family_p = p1(&r, r.hott_rules.diagonal, universe(&r, gab));
	const struct ir_term *path_type = p3(&r, r.hott_rules.instance, family_p, var(&r, gab, a), var(&r, gab, b));
	const struct ir_term *gp = p3(&r, r.verifier.proof_context_extend, gab, path_type, p);
	const struct ir_term *target = p3(&r, r.verifier.proof_context_extend, gp,
		p2(&r, r.verifier.proof_weaken, path_type, gp), q);
	check(&r, source, 1); check(&r, target, 1);
	const struct ir_term *map = p1(&r, r.maps.proof_empty, target);
	const struct ir_term *left = p3(&r, r.maps.proof_extend, map, source, var(&r, target, a));
	const struct ir_term *right = p3(&r, r.maps.proof_extend, map, source, var(&r, target, b));
	const struct ir_term *prefix = p1(&r, r.boundaries.proof_empty, target);
	family_p = p1(&r, r.hott_rules.diagonal, universe(&r, target));
	const struct ir_term *boundaries[2];
	for (size_t i = 0; i < 2; ++i)
		boundaries[i] = ir_proof(&r.verifier, r.boundaries.proof_extend, 5,
			(const struct ir_term *[]){prefix, left, right, family_p, var(&r, target, i ? q : p)});
	const struct ir_term *self = key(&r), *field = key(&r), *index = key(&r);
	const struct ir_term *signature = data->indices_empty, *values = data->indices_empty;
	if (indexed == 1) {
		signature = ir_datatype_indices_push(data, x, u0, index->as.reference, signature);
		values = ir_datatype_arguments_push(data, field, values);
	}
	const struct ir_term *fiber = ir_datatype_code_apply(data, &r.cbpv, self, values);
	const struct ir_term *body = ir_cbpv_apply(&r.cbpv, IR_CBPV_F, 3,
		(const struct ir_term *[]){r.cbpv.total, r.cbpv.empty_effects, fiber});
	if (indexed != 2) body = ir_pi_type(&r.pi, x, field->as.reference, body);
	const struct ir_term *label = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "box", 3);
	const struct ir_term *rows = ir_datatype_schemas_push(data,
		ir_datatype_schema(data, label, self->as.reference, body), data->schemas_empty);
	rows = ir_datatype_captured_schemas(data, ir_datatype_captures_push(data, x, data->captures_empty), rows);
	const struct ir_term *seal = ir_declaration(&r.language);
	const struct ir_term *original = ir_datatype_family(data, seal, u0, signature, rows);
	const struct ir_term *environment = e.core.empty;
	const struct ir_term *code = infer(&r, &e, source, &environment, ir_datatype_code(data, original, data->indices_empty));
	struct ir_sequent source_code = check(&r, code, 1);
	if (source_code.kind == IR_VALUE_TYPE) {
		const struct ir_term *families[2];
		for (size_t i = 0; i < 2; ++i) {
			struct ir_sequent boundary_code = check(&r, boundaries[i], 1);
			const struct ir_term *operand = ir_inferred_term(&r.inferred, code, &source_code);
			const struct ir_term *boundary_value = ir_inferred_term(&r.inferred, boundaries[i], &boundary_code);
			const struct ir_term *context = ir_elaboration_prove_exact(&e.core, source);
			const struct ir_term *request = ir_elaboration_action(&e.core, context, environment, operand, boundary_value);
			struct ir_compute action;
			ir_compute_init(&action, r.graph, r.verifier.computations, r.verifier.computation_count, request, IR_WEAK_HEAD);
			enum ir_compute_status status = ir_compute_advance(&action, 3000000);
			if (status != IR_COMPUTE_DONE) fprintf(stderr, "derived type action status=%d steps=%llu mode=%d\n",
				status, (unsigned long long)action.steps, indexed);
			if (status != IR_COMPUTE_DONE) {
				struct ir_module failure; ir_module_init(&failure, &r.pi); failure.artifact = 1;
				struct ir_diagnostic diagnostic;
				assert(ir_module_emit(&failure, NULL, IR_DEFINITION, "Failed", action.term, NULL));
				assert(ir_module_save("/tmp/a-program-derived-type-action-failure.a", &failure, &diagnostic));
				ir_module_destroy(&failure);
			}
			assert(status == IR_COMPUTE_DONE);
			struct ir_sequent acted = check(&r, ir_inferred_claim(&r.inferred, action.term), 1);
			enum ir_judgement phase; const struct ir_term *bound;
			assert(ir_hott_family_view(&r.hott_rules, &acted, &phase, NULL, NULL, &bound) && phase == IR_VALUE_TYPE && bound == u0);
			struct ir_hott_boundary_view action_view;
			assert(ir_hott_boundary_view(&r.boundaries, &boundary_code, &action_view));
			const struct ir_term *expected = ir_hott_boundary_action(&r.boundaries, &action_view, source_code.context, source_code.subject);
			assert(ir_alpha_equal(acted.subject, normal(&r, expected)) == 1);
			families[i] = acted.subject;
		}
		assert(ir_alpha_equal(families[0], families[1]) == 0);
	}
	struct ir_hott_boundary_view view;
	struct ir_sequent boundary = check(&r, boundaries[0], 1);
	assert(ir_hott_boundary_view(&r.boundaries, &boundary, &view));
	const struct ir_term *template = ir_hott_boundary_action(&r.boundaries, &view, check(&r, source, 1).subject, original);
	const struct ir_term *expanded = normal(&r, ir_datatype_relation_description(data, template));
	const struct ir_term *expanded_code = infer(&r, &e, target, &environment, ir_datatype_code(data, expanded, data->indices_empty));
	const struct ir_term *rows_p = rows_of(&r, expanded_code);
	const struct ir_term *proof = recipe(&r, code, boundaries[0], rows_p, original);
	struct ir_sequent admitted = check(&r, proof, 1);
	assert(ir_alpha_equal(admitted.subject, normal(&r, ir_datatype_scoped_relation_schemas(data, template))) == 1);
	const struct ir_term *unused = key(&r);
	const struct ir_term *extra_environment = ir_hott_boundary(&r.hott, r.hott.empty, a, b, q);
	extra_environment = ir_hott_boundary(&r.hott, extra_environment, a, b, p);
	const struct ir_term *extra_abstraction = ir_lambda(r.graph, unused->as.reference,
		ir_lambda(r.graph, x->as.reference, original));
	const struct ir_term *extra_template = ir_hott_scoped(&r.hott, extra_environment, extra_abstraction);
	assert(ir_alpha_equal(normal(&r, ir_datatype_scoped_relation_schemas(data, extra_template)), normal(&r, admitted.subject)) == 1);
	const struct ir_term *gy = p3(&r, r.verifier.proof_context_extend, empty, universe(&r, empty), unused);
	const struct ir_term *gyx = p3(&r, r.verifier.proof_context_extend, gy, universe(&r, gy), x);
	const struct ir_term *source_map = p1(&r, r.maps.proof_empty, gyx);
	source_map = p3(&r, r.maps.proof_extend, source_map, source, var(&r, gyx, x));
	const struct ir_term *extended_code = p2(&r, r.maps.proof_substitute, code, source_map);
	const struct ir_term *yl = p3(&r, r.maps.proof_extend, map, gy, var(&r, target, a));
	const struct ir_term *yr = p3(&r, r.maps.proof_extend, map, gy, var(&r, target, b));
	const struct ir_term *by = ir_proof(&r.verifier, r.boundaries.proof_extend, 5,
		(const struct ir_term *[]){prefix, yl, yr, family_p, var(&r, target, q)});
	yl = p3(&r, r.maps.proof_extend, p1(&r, r.boundaries.proof_left, by), gyx, var(&r, target, a));
	yr = p3(&r, r.maps.proof_extend, p1(&r, r.boundaries.proof_right, by), gyx, var(&r, target, b));
	const struct ir_term *byx = ir_proof(&r.verifier, r.boundaries.proof_extend, 5,
		(const struct ir_term *[]){by, yl, yr, family_p, var(&r, target, p)});
	const struct ir_term *extended_proof = recipe(&r, extended_code, byx, rows_p, original);
	struct ir_sequent extended_recipe = check(&r, extended_proof, 1);
	assert(ir_alpha_equal(normal(&r, extended_recipe.subject), normal(&r, admitted.subject)) == 1);
	check(&r, recipe(&r, code, boundaries[1], rows_p, original), 0);
	check(&r, recipe(&r, expanded_code, boundaries[0], rows_p, original), 0);
	check(&r, recipe(&r, code, prefix, rows_p, original), 0);
	struct ir_sequent rows_sequent = check(&r, rows_p, 1);
	check(&r, recipe(&r, code, boundaries[0], ir_sequent_term(&r.verifier, &rows_sequent), original), 0);
	const struct ir_term *foreign = ir_datatype_family(data, ir_declaration(&r.language), u0, signature, rows);
	check(&r, recipe(&r, code, boundaries[0], rows_p, foreign), 0);
	const struct ir_term *relation_code = p2(&r, r.data_rules.code, proof, seal);
	struct ir_sequent formed = check(&r, relation_code, 1);
	/* Bare recipe data cannot be replaced with an ordinary row collection. */
	const struct ir_term *request = ir_elaboration_request(&e.core, target, e.core.empty, formed.subject);
	struct ir_compute reconstruction;
	ir_compute_init(&reconstruction, r.graph, r.verifier.computations, r.verifier.computation_count, request, IR_WEAK_HEAD);
	assert(ir_compute_advance(&reconstruction, 3000000) == IR_COMPUTE_ERROR);
	const struct ir_term *schema_descriptor = ir_inferred_term(&r.inferred, proof, &admitted);
	const struct ir_term *schema_environment = ir_elaboration_binding(&e.core, e.core.empty, admitted.subject, schema_descriptor);
	const struct ir_term *rebuilt = infer(&r, &e, target, &schema_environment, formed.subject);
	struct ir_sequent rebuilt_code = check(&r, rebuilt, 1);
	assert(ir_alpha_equal(normal(&r, rebuilt_code.subject), normal(&r, formed.subject)) == 1);
	const struct ir_term *forged = ir_inferred_term(&r.inferred, empty, &admitted);
	const struct ir_term *false_environment = ir_elaboration_binding(&e.core, e.core.empty, admitted.subject, forged);
	request = ir_elaboration_request(&e.core, target, false_environment, formed.subject);
	ir_compute_init(&reconstruction, r.graph, r.verifier.computations, r.verifier.computation_count, request, IR_WEAK_HEAD);
	enum ir_compute_status reconstruction_status = ir_compute_advance(&reconstruction, 3000000);
	if (reconstruction_status == IR_COMPUTE_DONE)
		check(&r, ir_inferred_claim(&r.inferred, reconstruction.term), 0);
	else assert(reconstruction_status == IR_COMPUTE_ERROR);
	const struct ir_term *descriptor = ir_inferred_term(&r.inferred, relation_code, &formed);
	environment = ir_elaboration_binding(&e.core, environment, formed.subject, descriptor);
	const struct ir_term *relation;
	assert(ir_datatype_family_view(data, expanded, NULL, NULL, &signature, NULL));
	relation = ir_datatype_family(data, seal, u0, signature, admitted.subject);
	infer(&r, &e, target, &environment, ir_datatype_constructor(data, relation, label));
	const struct ir_term *specialized = ir_substitute(r.graph, admitted.subject, 2,
		(const struct ir_binding []){{b->as.reference, a}, {p->as.reference, ir_hott_act(&r.hott, a)}});
	const struct ir_term *endpoint = ir_substitute(r.graph, original, 1, &(struct ir_binding){x->as.reference, a});
	assert(ir_alpha_equal(normal(&r, specialized), ir_datatype_relation_schemas(data, endpoint)) == 1);
	const struct ir_term *reflexive = p2(&r, r.hott_rules.reflexivity, universe(&r, ga), var(&r, ga, a));
	map = p1(&r, r.maps.proof_empty, ga);
	map = p3(&r, r.maps.proof_extend, map, ga, var(&r, ga, a));
	map = p3(&r, r.maps.proof_extend, map, gab, var(&r, ga, a));
	map = p3(&r, r.maps.proof_extend, map, gp, reflexive);
	map = p3(&r, r.maps.proof_extend, map, target, reflexive);
	check(&r, map, 1);
	const struct ir_term *canonical = p2(&r, r.maps.proof_substitute, relation_code, map);
	canonical = p1(&r, r.conversion.proof_reduce, canonical);
	struct ir_sequent canonical_code = check(&r, canonical, 1);
	const struct ir_term *fixed = ir_datatype_relation(&r.data_compute, endpoint);
	const struct ir_term *expected = fixed ? normal(&r, ir_datatype_code(data, fixed, data->indices_empty)) : NULL;
	if (!expected || ir_alpha_equal(canonical_code.subject, expected) != 1) {
		fprintf(stderr, "scoped canonical mismatch indexed=%d\n", indexed);
		struct ir_module diagnostic; ir_module_init(&diagnostic, &r.pi); diagnostic.artifact = 1;
		struct ir_diagnostic error;
		assert(ir_module_emit(&diagnostic, NULL, IR_DEFINITION, "Actual", canonical_code.subject, NULL));
		assert(ir_module_emit(&diagnostic, NULL, IR_DEFINITION, "Expected", expected, NULL));
		assert(ir_module_save("/tmp/a-program-scoped-recipe-unit.a", &diagnostic, &error));
		ir_module_destroy(&diagnostic);
	}
	assert(expected && ir_alpha_equal(canonical_code.subject, expected) == 1);
	if (output || text) {
		struct ir_module artifact; ir_module_init(&artifact, &r.pi); artifact.artifact = 1;
		assert(ir_module_emit(&artifact, NULL, IR_DEFINITION, "Recipe", proof, NULL));
		assert(ir_module_emit(&artifact, NULL, IR_DEFINITION, "Relation", relation_code, NULL));
		assert(ir_module_emit(&artifact, NULL, IR_DEFINITION, "Canonical", canonical, NULL));
		assert(ir_module_emit(&artifact, NULL, IR_DEFINITION, "Extended", extended_proof, NULL));
		struct ir_diagnostic diagnostic;
		if (output) assert(ir_module_save(output, &artifact, &diagnostic));
		if (text) {
			FILE *stream = tmpfile(); assert(stream && ir_module_write(stream, &artifact, &diagnostic));
			long size = ftell(stream); assert(size > 0); *length = (size_t)size;
			*text = malloc(*length); assert(*text);
			assert(!fseek(stream, 0, SEEK_SET) && fread(*text, 1, *length, stream) == *length);
			assert(!fclose(stream));
		}
		ir_module_destroy(&artifact);
	}
	ir_elaborator_destroy(&e); assert(ir_runtime_destroy(&r));
}

static size_t native_allocations(const char *text, size_t length, size_t after)
{
	struct ir_runtime r; assert(ir_runtime_init(&r));
	struct ir_module artifact; ir_module_init(&artifact, &r.pi);
	struct ir_diagnostic diagnostic;
	assert(ir_module_read(&artifact, text, length, 0, NULL, &diagnostic));
	const struct ir_term *proof = ir_module_export(&artifact, "Extended", 8); assert(proof);
	struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	struct ir_verification *work = ir_verification_start(&r.verifier, proof);
	enum ir_compute_status status = work ? ir_verification_advance(work, 3000000) : IR_COMPUTE_FAULT;
	int failed = ir_memory_end(&memory);
	if (after == SIZE_MAX) assert(!failed && status == IR_COMPUTE_DONE && ir_verification_result(work, NULL));
	else assert(failed && status == IR_COMPUTE_FAULT && (!work || !ir_verification_result(work, NULL)));
	if (work) ir_verification_destroy(work);
	size_t attempts = memory.attempts;
	ir_module_destroy(&artifact); assert(ir_runtime_destroy(&r)); return attempts;
}

int main(int argc, char **argv)
{
	assert(argc <= 2);
	if (argc == 2) { trial(1, argv[1], NULL, NULL); return 0; }
	size_t counts[3];
	for (int indexed = 0; indexed < 3; ++indexed) {
		char *text; size_t length;
		trial(indexed, NULL, &text, &length);
		counts[indexed] = native_allocations(text, length, SIZE_MAX);
		for (size_t i = 0; i < counts[indexed]; ++i) native_allocations(text, length, i);
		free(text);
	}
	printf("scoped-recipe: checked source/boundary/rows, selected/nominal/phantom guards, schema/code producer reuse, rejected missing/forged evidence, canonical specialization and %zu/%zu/%zu native allocation faults passed\n", counts[0], counts[1], counts[2]);
	return 0;
}
