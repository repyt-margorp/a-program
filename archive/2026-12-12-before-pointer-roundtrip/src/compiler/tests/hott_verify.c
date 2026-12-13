#include "hott_verify.h"
#include "pi_verify.h"
#include "cbpv_verify.h"
#include "module.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

struct fixture {
	struct ir_graph *graph;
	struct ir_language language;
	struct ir_pi pi;
	struct ir_cbpv cbpv;
	struct ir_hott hott;
	struct ir_verifier verifier;
	struct ir_conversion conversion;
	struct ir_pi_verifier pi_rules;
	struct ir_cbpv_verifier cbpv_rules;
	struct ir_hott_verifier hott_rules;
};

static void init(struct fixture *f)
{
	*f = (struct fixture){.graph = ir_graph_create()}; assert(f->graph);
	ir_language_init(&f->language, f->graph);
	assert(ir_pi_init(&f->pi, &f->language) && ir_cbpv_init(&f->cbpv, &f->language) && ir_hott_init(&f->hott, &f->language));
	assert(ir_cbpv_actions(&f->cbpv, &f->hott));
	assert(ir_verifier_init(&f->verifier, &f->language));
	assert(ir_conversion_init(&f->conversion, &f->verifier, 3,
		(const struct ir_rule []){ir_pi_rule(&f->pi), ir_cbpv_rule(&f->cbpv), ir_hott_conversion_rule(&f->hott)}));
	assert(ir_pi_verifier_init(&f->pi_rules, &f->verifier, &f->pi, &f->conversion));
	assert(ir_cbpv_verifier_init(&f->cbpv_rules, &f->verifier, &f->cbpv, &f->pi, &f->conversion));
	assert(ir_hott_verifier_init(&f->hott_rules, &f->verifier, &f->hott, &f->pi, &f->cbpv_rules, &f->conversion));
}

static void destroy(struct fixture *f)
{
	assert(ir_conversion_destroy(&f->conversion) && ir_verifier_destroy(&f->verifier));
	ir_hott_destroy(&f->hott); ir_language_destroy(&f->language); ir_graph_destroy(f->graph);
}

static const struct ir_term *p1(struct fixture *f, const struct ir_term *operation, const struct ir_term *a)
{ return ir_proof(&f->verifier, operation, 1, &a); }
static const struct ir_term *p2(struct fixture *f, const struct ir_term *operation, const struct ir_term *a, const struct ir_term *b)
{ return ir_proof(&f->verifier, operation, 2, (const struct ir_term *[]){a, b}); }
static const struct ir_term *p3(struct fixture *f, const struct ir_term *operation, const struct ir_term *a, const struct ir_term *b, const struct ir_term *c)
{ return ir_proof(&f->verifier, operation, 3, (const struct ir_term *[]){a, b, c}); }

static const struct ir_term *universe(struct fixture *f, const struct ir_term *context, const char *level)
{ return p2(f, f->pi_rules.universe, context, ir_universe(&f->pi, level)); }

static const struct ir_term *variable(struct fixture *f, const struct ir_term *context, const struct ir_term *binder)
{ return p2(f, f->verifier.proof_variable, context, binder); }

static const struct ir_term *weaken(struct fixture *f, const struct ir_term *certificate, const struct ir_term *context)
{ return p2(f, f->verifier.proof_weaken, certificate, context); }

static const struct ir_term *binder(struct fixture *f)
{ return ir_reference(f->graph, ir_object_create(f->graph, IR_BINDER, NULL, NULL)); }

static struct ir_sequent check(struct fixture *f, const struct ir_term *certificate, int valid)
{
	struct ir_verification *verification = ir_verification_start(&f->verifier, certificate); assert(verification);
	struct ir_sequent sequent = {0};
	enum ir_compute_status status = ir_verification_advance(verification, 10000);
	if (status != (valid ? IR_COMPUTE_DONE : IR_COMPUTE_ERROR)) fprintf(stderr, "hott verification expected %d, status %d\n", valid, status);
	assert(status == (valid ? IR_COMPUTE_DONE : IR_COMPUTE_ERROR));
	assert(ir_verification_result(verification, &sequent) == valid);
	ir_verification_destroy(verification); return sequent;
}

static const struct ir_term *normal(struct fixture *f, const struct ir_term *term)
{
	struct ir_rule rule = ir_conversion_rule(&f->conversion); struct ir_compute work;
	ir_compute_init(&work, f->graph, &rule, 1, ir_conversion_request(&f->conversion, term), IR_WEAK_HEAD);
	assert(ir_compute_advance(&work, 100) == IR_COMPUTE_DONE);
	const struct ir_term *result; assert(ir_conversion_normal(&f->conversion, work.term, &result)); return result;
}

static char *save(struct fixture *f, const struct ir_term *certificate)
{
	struct ir_module module; ir_module_init(&module, &f->pi); module.artifact = 1;
	module.statements = malloc(sizeof(*module.statements)); assert(module.statements);
	module.count = module.capacity = 1; module.statements[0] = (struct ir_statement){IR_DEFINITION, "main", certificate, NULL};
	FILE *file = tmpfile(); struct ir_diagnostic diagnostic;
	assert(file && ir_module_write(file, &module, &diagnostic));
	long size = ftell(file); assert(size > 0 && !fseek(file, 0, SEEK_SET));
	char *text = malloc((size_t)size + 1); assert(text && fread(text, 1, (size_t)size, file) == (size_t)size);
	text[size] = 0; assert(!fclose(file)); ir_module_destroy(&module); return text;
}

int main(void)
{
	struct fixture f; init(&f);
	const struct ir_term *e = f.verifier.proof_empty_context;
	const struct ir_term *u0 = universe(&f, e, "0"), *u1 = universe(&f, e, "1");
	const struct ir_term *family = p1(&f, f.hott_rules.diagonal, u1);
	struct ir_sequent local = check(&f, family, 1); enum ir_judgement phase;
	const struct ir_term *left, *right, *bound;
	assert(ir_hott_family_view(&f.hott_rules, &local, &phase, &left, &right, &bound) && phase == IR_VALUE_TYPE);
	assert(left == ir_universe(&f.pi, "1") && right == left && bound == ir_universe(&f.pi, "2"));
	const struct ir_term *reflexivity = p2(&f, f.hott_rules.reflexivity, u1, u0);
	struct ir_sequent witness = check(&f, reflexivity, 1);
	assert(witness.kind == IR_VALUE && witness.subject == ir_hott_act(&f.hott, ir_universe(&f.pi, "0")));
	assert(witness.classifier == check(&f, p3(&f, f.hott_rules.instance, family, u0, u0), 1).subject);
	const struct ir_term *partial_family = p2(&f, f.hott_rules.apply_left, family, u0);
	struct ir_sequent partial_view = check(&f, partial_family, 1);
	assert(ir_hott_partial_view(&f.hott_rules, &partial_view, &phase, NULL, NULL, NULL, NULL) && phase == IR_VALUE_TYPE);
	assert(check(&f, p2(&f, f.hott_rules.apply_right, partial_family, u0), 1).subject == witness.classifier);
	check(&f, p2(&f, f.hott_rules.apply_left, family, u1), 0);
	check(&f, p2(&f, f.hott_rules.apply_right, partial_family, u1), 0);
	assert(check(&f, p1(&f, f.hott_rules.family_value, p1(&f, f.hott_rules.diagonal, u0)), 1).classifier == witness.classifier);
	check(&f, p1(&f, f.hott_rules.value_family_proof, reflexivity), 1);
	check(&f, p2(&f, f.hott_rules.reflexivity, u0, u0), 0);
	check(&f, p3(&f, f.hott_rules.instance, family, u0, u1), 0);
	check(&f, p1(&f, f.hott_rules.value_family_proof, p1(&f, f.pi_rules.type_value, u0)), 0);
	const struct ir_term *highest = p1(&f, f.hott_rules.diagonal, universe(&f, e, "18446744073709551614"));
	check(&f, highest, 1);
	check(&f, p1(&f, f.hott_rules.family_value, highest), 1);
	check(&f, ir_sequent_term(&f.verifier, &local), 0);
	for (size_t i = 0; i < IR_HOTT_FIELD_COUNT; ++i) {
		struct ir_sequent field = check(&f, p2(&f, f.hott_rules.fields[i], family, u0), 1);
		assert(normal(&f, field.subject) == (i < IR_LIFTR ? ir_universe(&f.pi, "0") : witness.subject));
		if (i >= IR_LIFTR) assert(normal(&f, field.classifier) == witness.classifier);
	}

	/* A chosen identification has a separately checked family contract. Its
	 * neutral transport/lift never collapses to the diagonal by endpoint shape. */
	const struct ir_term *a = binder(&f), *b = binder(&f), *r = binder(&f), *x = binder(&f), *r2 = binder(&f);
	const struct ir_term *ga = p3(&f, f.verifier.proof_context_extend, e, u1, a);
	assert(check(&f, p1(&f, f.conversion.proof_normalize, weaken(&f, family, ga)), 1).kind == IR_LOCAL);
	const struct ir_term *atype = p1(&f, f.pi_rules.value_type, variable(&f, ga, a));
	const struct ir_term *gb = p3(&f, f.verifier.proof_context_extend, ga, universe(&f, ga, "1"), b);
	const struct ir_term *av = variable(&f, gb, a), *bv = variable(&f, gb, b);
	const struct ir_term *rtype = p3(&f, f.hott_rules.instance, p1(&f, f.hott_rules.diagonal, universe(&f, gb, "1")), av, bv);
	const struct ir_term *gr = p3(&f, f.verifier.proof_context_extend, gb, rtype, r);
	const struct ir_term *gx = p3(&f, f.verifier.proof_context_extend, gr, weaken(&f, atype, gr), x);
	const struct ir_term *chosen = p1(&f, f.hott_rules.value_family_proof, variable(&f, gx, r));
	const struct ir_term *vx = variable(&f, gx, x);
	const struct ir_term *transport = p2(&f, f.hott_rules.fields[IR_TRR], chosen, vx);
	struct ir_sequent transported = check(&f, transport, 1);
	assert(transported.classifier == b && normal(&f, transported.subject) == transported.subject);
	check(&f, p2(&f, f.hott_rules.fields[IR_LIFTR], chosen, vx), 1);
	check(&f, p2(&f, f.hott_rules.fields[IR_TRL], chosen, transport), 1);
	check(&f, p2(&f, f.hott_rules.fields[IR_LIFTL], chosen, transport), 1);
	check(&f, p2(&f, f.hott_rules.fields[IR_TRL], chosen, vx), 0);
	check(&f, p2(&f, f.conversion.proof_convert, transport, weaken(&f, atype, gx)), 0);
	const struct ir_term *gr2 = p3(&f, f.verifier.proof_context_extend, gx, weaken(&f, rtype, gx), r2);
	const struct ir_term *chosen2 = p1(&f, f.hott_rules.value_family_proof, variable(&f, gr2, r2));
	const struct ir_term *transport2 = p2(&f, f.hott_rules.fields[IR_TRR], chosen2, variable(&f, gr2, x));
	const struct ir_term *btype = p1(&f, f.pi_rules.value_type, variable(&f, gr2, b));
	check(&f, p3(&f, f.hott_rules.confirmation, btype, weaken(&f, transport, gr2), transport2), 0);
	check(&f, p3(&f, f.hott_rules.instance, chosen, vx, transport), 1);
	check(&f, p3(&f, f.hott_rules.instance, chosen, vx, vx), 0);

	/* Fixed reduction confirms equal endpoints without reflecting arbitrary
	 * identity witnesses into conversion. Runtime terms remain explicit. */
	const struct ir_term *z = binder(&f);
	const struct ir_term *gz = p3(&f, f.verifier.proof_context_extend, e, u1, z);
	const struct ir_term *id = p3(&f, f.pi_rules.lambda, u1, p1(&f, f.cbpv_rules.return_, variable(&f, gz, z)), z);
	assert(normal(&f, ir_hott_act(&f.hott, check(&f, id, 1).subject)) == ir_hott_act(&f.hott, check(&f, id, 1).subject));
	const struct ir_term *z2 = binder(&f);
	const struct ir_term *gz2 = p3(&f, f.verifier.proof_context_extend, gz, universe(&f, gz, "1"), z2);
	const struct ir_term *inner = p3(&f, f.pi_rules.lambda, universe(&f, gz, "1"), p1(&f, f.cbpv_rules.return_, universe(&f, gz2, "0")), z2);
	const struct ir_term *binary = p3(&f, f.pi_rules.lambda, u1, inner, z);
	check(&f, p1(&f, f.hott_rules.value_family_proof, p1(&f, f.cbpv_rules.thunk, binary)), 0);
	const struct ir_term *reduced = p1(&f, f.cbpv_rules.extract, p2(&f, f.pi_rules.application, id, u0));
	const struct ir_term *confirmation = p3(&f, f.hott_rules.confirmation, u1, u0, reduced);
	witness = check(&f, confirmation, 1);
	assert(witness.subject == ir_hott_act(&f.hott, ir_universe(&f.pi, "0")));
	check(&f, p3(&f, f.hott_rules.confirmation, u1, u0, u1), 0);
	const struct ir_term *ftotal = p3(&f, f.cbpv_rules.f, u1, f.cbpv.total, f.cbpv.empty_effects);
	const struct ir_term *c_family = p1(&f, f.hott_rules.diagonal, ftotal);
	const struct ir_term *returned = p1(&f, f.cbpv_rules.return_, u0);
	local = check(&f, c_family, 1);
	assert(ir_hott_family_view(&f.hott_rules, &local, &phase, NULL, NULL, NULL) && phase == IR_COMPUTATION_TYPE);
	check(&f, p3(&f, f.hott_rules.instance, c_family, returned, returned), 1);
	const struct ir_term *c_partial = p2(&f, f.hott_rules.apply_left, c_family, returned);
	assert(check(&f, p2(&f, f.hott_rules.apply_right, c_partial, returned), 1).kind == IR_COMPUTATION_TYPE);
	assert(check(&f, p2(&f, f.hott_rules.reflexivity, ftotal, returned), 1).kind == IR_COMPUTATION);
	assert(check(&f, p3(&f, f.hott_rules.confirmation, ftotal, returned, returned), 1).kind == IR_COMPUTATION);
	check(&f, p1(&f, f.hott_rules.family_value, c_family), 0);
	check(&f, p2(&f, f.hott_rules.fields[IR_TRR], c_family, returned), 0);
	const struct ir_term *fpartial = p3(&f, f.cbpv_rules.f, u1, f.cbpv.unspecified, f.cbpv.empty_effects);
	check(&f, p1(&f, f.hott_rules.diagonal, fpartial), 1);
	const struct ir_term *uthunk = p1(&f, f.cbpv_rules.u, fpartial), *u = binder(&f);
	const struct ir_term *gu = p3(&f, f.verifier.proof_context_extend, e, uthunk, u);
	const struct ir_term *partial = p1(&f, f.cbpv_rules.force, variable(&f, gu, u));
	check(&f, p2(&f, f.hott_rules.reflexivity, weaken(&f, fpartial, gu), partial), 1);
	char *saved = save(&f, confirmation), *chosen_saved = save(&f, p2(&f, f.hott_rules.fields[IR_LIFTR], chosen, vx));
	destroy(&f); init(&f);
	struct ir_module loaded; ir_module_init(&loaded, &f.pi); struct ir_diagnostic diagnostic;
	assert(ir_module_read(&loaded, saved, strlen(saved), 0, NULL, &diagnostic));
	assert(check(&f, ir_module_export(&loaded, "main", 4), 1).context == f.verifier.empty_context);
	assert(ir_module_read(&loaded, chosen_saved, strlen(chosen_saved), 0, NULL, &diagnostic));
	assert(check(&f, ir_module_export(&loaded, "main", 4), 1).kind == IR_VALUE);
	free(saved); free(chosen_saved); ir_module_destroy(&loaded); destroy(&f);
	puts("hott-verify: chosen value/computation families, universe identifications, typed reflexivity/confirmations, diagonal/chosen transport/lift, grade rejection and fresh-graph certificates passed");
	return 0;
}
