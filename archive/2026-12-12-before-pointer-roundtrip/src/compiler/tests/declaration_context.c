#include "elaborator.h"
#include "declaration.h"

#include <assert.h>
#include <stdio.h>

static struct ir_sequent checked(struct ir_runtime *r, const struct ir_term *certificate)
{
	assert(certificate);
	assert(ir_verifier_exportable(&r->verifier, certificate) == 1);
	struct ir_verification *verification = ir_verification_start(&r->verifier, certificate); assert(verification);
	struct ir_sequent result;
	assert(ir_verification_advance(verification, 1000000) == IR_COMPUTE_DONE && ir_verification_result(verification, &result));
	ir_verification_destroy(verification); return result;
}

static void rejected(struct ir_runtime *r, const struct ir_term *certificate)
{
	struct ir_verification *verification = ir_verification_start(&r->verifier, certificate); assert(verification);
	assert(ir_verification_advance(verification, 1000000) == IR_COMPUTE_ERROR);
	assert(!ir_verification_result(verification, NULL)); ir_verification_destroy(verification);
}

static struct ir_sequent infer(struct ir_runtime *r, struct ir_elaborator *e,
	const struct ir_term *input)
{
	const struct ir_term *request = ir_elaboration_request(&e->core, r->verifier.proof_empty_context, e->core.empty, input);
	assert(request);
	struct ir_compute work;
	ir_compute_init(&work, r->graph, r->verifier.computations, r->verifier.computation_count, request, IR_WEAK_HEAD);
	assert(ir_compute_advance(&work, 1000000) == IR_COMPUTE_DONE);
	return checked(r, ir_inferred_claim(&r->inferred, work.term));
}

static const struct ir_term *literal(struct ir_runtime *r, const struct ir_term *rows)
{
	const struct ir_term *seal = ir_declaration(&r->language);
	const struct ir_term *term = seal ? ir_application(r->graph, r->datatypes.declaration, seal) : NULL;
	term = term ? ir_application(r->graph, term, r->datatypes.captures_empty) : NULL;
	term = term ? ir_application(r->graph, term, r->datatypes.indices_empty) : NULL;
	return term ? ir_application(r->graph, term, rows) : NULL;
}

int main(void)
{
	struct ir_runtime r; struct ir_elaborator e;
	assert(ir_runtime_init(&r) && ir_elaborator_init(&e, &r));
	struct ir_graph *borrowed = ir_graph_create(); assert(borrowed);
	const struct ir_object *self = ir_object_create(borrowed, IR_BINDER, NULL, NULL);
	const struct ir_object *n = ir_object_create(borrowed, IR_BINDER, NULL, NULL);
	const struct ir_object *a = ir_object_create(borrowed, IR_BINDER, NULL, NULL);
	const struct ir_object *x = ir_object_create(borrowed, IR_BINDER, NULL, NULL);
	const struct ir_term *ref = ir_reference(borrowed, self), *local = ir_reference(r.graph, self);
	assert(self && n && a && x && ref != local && ir_alpha_equal(ref, local) == 1);
	const struct ir_term *zero = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "zero", 4);
	const struct ir_term *succ = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "succ", 4);
	const struct ir_term *rz = ir_datatype_schema(&r.datatypes, zero, self, ref);
	const struct ir_term *rs = ir_datatype_schema(&r.datatypes, succ, self, ir_pi_type(&r.pi, ref, n, ref));
	const struct ir_term *rows = ir_datatype_schemas_push(&r.datatypes, rz,
		ir_datatype_schemas_push(&r.datatypes, rs, r.datatypes.schemas_empty));
	const struct ir_term *input = literal(&r, rows); assert(input);
	struct ir_sequent first = infer(&r, &e, input), alias = infer(&r, &e, input), other = infer(&r, &e, literal(&r, rows));
	assert(first.kind == IR_VALUE_TYPE && first.classifier == ir_universe(&r.pi, "0"));
	assert(ir_alpha_equal(first.subject, alias.subject) == 1 && ir_alpha_equal(first.subject, other.subject) == 0);
	const struct ir_term *pack = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "pack", 4);
	const struct ir_term *body = ir_pi_type(&r.pi, ir_universe(&r.pi, "0"), a,
		ir_pi_type(&r.pi, ir_reference(borrowed, a), x, ref));
	rows = ir_datatype_schemas_push(&r.datatypes, ir_datatype_schema(&r.datatypes, pack, self, body), r.datatypes.schemas_empty);
	struct ir_sequent dependent = infer(&r, &e, literal(&r, rows));
	assert(dependent.kind == IR_VALUE_TYPE && dependent.classifier == ir_universe(&r.pi, "1"));
	/* Native guards use the same binder identity even when their parameter
	 * and a checked premise use reference cells in different graphs. */
	const struct ir_term *u = ir_proof(&r.verifier, r.pi_rules.universe, 2,
		(const struct ir_term *[]){r.verifier.proof_empty_context, ir_universe(&r.pi, "0")});
	const struct ir_term *sig = ir_proof(&r.verifier, r.data_rules.signature, 1, &u);
	const struct ir_term *g = ir_proof(&r.verifier, r.verifier.proof_context_extend, 3,
		(const struct ir_term *[]){r.verifier.proof_empty_context, u, local});
	const struct ir_term *v = ir_proof(&r.verifier, r.verifier.proof_variable, 2, (const struct ir_term *[]){g, ref});
	const struct ir_term *s = ir_proof(&r.verifier, r.pi_rules.value_type, 1, &v);
	const struct ir_term *cf = ir_proof(&r.verifier, r.cbpv_rules.f, 3,
		(const struct ir_term *[]){s, r.cbpv.total, r.cbpv.empty_effects});
	const struct ir_term *proof = ir_proof(&r.verifier, r.data_rules.schema, 4,
		(const struct ir_term *[]){sig, cf, zero, local});
	assert(checked(&r, proof).kind == IR_LOCAL);
	const struct ir_term *return_self = ir_cbpv_apply(&r.cbpv, IR_CBPV_F, 3,
		(const struct ir_term *[]){r.cbpv.total, r.cbpv.empty_effects, ref});
	rz = ir_datatype_schema(&r.datatypes, zero, self, return_self);
	rs = ir_datatype_schema(&r.datatypes, succ, self, ir_pi_type(&r.pi, ref, n, return_self));
	rows = ir_datatype_schemas_push(&r.datatypes, rz, ir_datatype_schemas_push(&r.datatypes, rs, r.datatypes.schemas_empty));
	const struct ir_term *family = ir_datatype_family(&r.datatypes, ir_declaration(&r.language),
		ir_universe(&r.pi, "0"), r.datatypes.indices_empty, rows);
	const struct ir_term *type = ir_datatype_type(&r.datatypes, family, r.datatypes.indices_empty);
	const struct ir_object *z = ir_object_create(r.graph, IR_BINDER, NULL, NULL);
	const struct ir_term *motive = ir_lambda(r.graph, z, ir_cbpv_apply(&r.cbpv, IR_CBPV_F, 3,
		(const struct ir_term *[]){r.cbpv.total, r.cbpv.empty_effects, type}));
	const struct ir_term *branch = ir_datatype_branch_type(&r.data_compute, family, zero, motive); assert(branch);
	assert(infer(&r, &e, branch).kind == IR_COMPUTATION_TYPE);
	branch = ir_datatype_branch_type(&r.data_compute, family, succ, motive); assert(branch);
	assert(infer(&r, &e, branch).kind == IR_COMPUTATION_TYPE);
	/* Captures are checked values in one exact context, including phantom
	 * arguments. Data lists and displayed universe bounds grant no evidence. */
	const struct ir_term *empty_capture = ir_proof(&r.verifier, r.data_rules.captures_empty, 1, &r.verifier.proof_empty_context);
	const struct ir_term *value0 = ir_proof(&r.verifier, r.pi_rules.type_value, 1, &u);
	const struct ir_term *u1 = ir_proof(&r.verifier, r.pi_rules.universe, 2,
		(const struct ir_term *[]){r.verifier.proof_empty_context, ir_universe(&r.pi, "1")});
	const struct ir_term *value1 = ir_proof(&r.verifier, r.pi_rules.type_value, 1, &u1);
	const struct ir_term *capture0 = ir_proof(&r.verifier, r.data_rules.captures_push, 2, (const struct ir_term *[]){value0, empty_capture});
	const struct ir_term *capture1 = ir_proof(&r.verifier, r.data_rules.captures_push, 2, (const struct ir_term *[]){value1, empty_capture});
	const struct ir_term *plain_rows = ir_proof(&r.verifier, r.data_rules.schemas_empty, 1, &sig);
	const struct ir_term *wrapped0 = ir_proof(&r.verifier, r.data_rules.capture, 2, (const struct ir_term *[]){plain_rows, capture0});
	const struct ir_term *wrapped1 = ir_proof(&r.verifier, r.data_rules.capture, 2, (const struct ir_term *[]){plain_rows, capture1});
	const struct ir_term *seal = ir_declaration(&r.language);
	struct ir_sequent d0 = checked(&r, ir_proof(&r.verifier, r.data_rules.type, 2, (const struct ir_term *[]){wrapped0, seal}));
	struct ir_sequent d1 = checked(&r, ir_proof(&r.verifier, r.data_rules.type, 2, (const struct ir_term *[]){wrapped1, seal}));
	assert(d0.classifier == ir_universe(&r.pi, "0") && d1.classifier == d0.classifier && ir_alpha_equal(d0.subject, d1.subject) == 0);
	rejected(&r, ir_proof(&r.verifier, r.data_rules.captures_push, 2, (const struct ir_term *[]){u, empty_capture}));
	rejected(&r, ir_proof(&r.verifier, r.data_rules.captures_push, 2, (const struct ir_term *[]){v, empty_capture}));
	rejected(&r, ir_proof(&r.verifier, r.data_rules.capture, 2, (const struct ir_term *[]){plain_rows, r.verifier.proof_empty_context}));
	rejected(&r, ir_proof(&r.verifier, r.data_rules.capture, 2, (const struct ir_term *[]){wrapped0, capture1}));
	rejected(&r, ir_proof(&r.verifier, r.data_rules.schemas_push, 2, (const struct ir_term *[]){proof, wrapped0}));
	const struct ir_term *captured_empty = ir_proof(&r.verifier, r.data_rules.capture, 2, (const struct ir_term *[]){plain_rows, empty_capture});
	assert(ir_alpha_equal(checked(&r, captured_empty).subject, checked(&r, plain_rows).subject) == 1);
	/* A typed context map substitutes into the visible captures as well as
	 * the schema; no opaque nominal payload hides the parameter image. */
	const struct ir_term *ka = ir_reference(r.graph, a);
	const struct ir_term *ga = ir_proof(&r.verifier, r.verifier.proof_context_extend, 3,
		(const struct ir_term *[]){r.verifier.proof_empty_context, u1, ka});
	const struct ir_term *va = ir_proof(&r.verifier, r.verifier.proof_variable, 2, (const struct ir_term *[]){ga, ka});
	const struct ir_term *ca_empty = ir_proof(&r.verifier, r.data_rules.captures_empty, 1, &ga);
	const struct ir_term *ca = ir_proof(&r.verifier, r.data_rules.captures_push, 2, (const struct ir_term *[]){va, ca_empty});
	const struct ir_term *ua = ir_proof(&r.verifier, r.pi_rules.universe, 2, (const struct ir_term *[]){ga, ir_universe(&r.pi, "0")});
	const struct ir_term *sa = ir_proof(&r.verifier, r.data_rules.signature, 1, &ua);
	const struct ir_term *ra = ir_proof(&r.verifier, r.data_rules.schemas_empty, 1, &sa);
	const struct ir_term *wa = ir_proof(&r.verifier, r.data_rules.capture, 2, (const struct ir_term *[]){ra, ca});
	const struct ir_term *ta = ir_proof(&r.verifier, r.data_rules.type, 2, (const struct ir_term *[]){wa, seal});
	const struct ir_term *map0 = ir_proof(&r.verifier, r.maps.proof_empty, 1, &r.verifier.proof_empty_context);
	const struct ir_term *map = ir_proof(&r.verifier, r.maps.proof_extend, 3, (const struct ir_term *[]){map0, ga, value0});
	struct ir_sequent image = checked(&r, ir_proof(&r.verifier, r.maps.proof_substitute, 2, (const struct ir_term *[]){ta, map}));
	assert(ir_alpha_equal(image.subject, d0.subject) == 1);
	ir_elaborator_destroy(&e); assert(ir_runtime_destroy(&r)); ir_graph_destroy(borrowed);
	puts("declaration-context: shared borrowed identity, native checked captures, scope/phase rejection, parameter substitution, branch types and nominal separation passed");
	return 0;
}
