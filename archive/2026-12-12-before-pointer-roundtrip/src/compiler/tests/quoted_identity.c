#include "pi_verify.h"
#include "cbpv_verify.h"
#include "hott_verify.h"
#include "memory.h"
#include "module.h"

#include <assert.h>
#include <stdio.h>

static const char residual_owner, proof_owner;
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
	const struct ir_term *residual[3], *constant;
	size_t observations;
};

static int residual(void *state, struct ir_graph *graph, const struct ir_term *term, struct ir_reduction *out)
{
	(void)graph;
	struct fixture *f = state;
	for (size_t i = 0; i < 3; ++i) if (term == f->residual[i]) {
		++f->observations;
		if (i == 2) return 3;
		out->term = term; return 1;
	}
	return 0;
}
static int constant(void *state, struct ir_verifier *v, const struct ir_term *const *args,
	const struct ir_sequent *premises, struct ir_conclusion *out)
{
	(void)v;
	struct fixture *f = state; const struct ir_term *parts[3];
	if (premises[0].kind != IR_COMPUTATION_TYPE ||
		!ir_cbpv_view(&f->cbpv, IR_CBPV_F, premises[0].subject, parts) || parts[0] != f->cbpv.unspecified) return 0;
	for (size_t i = 0; i < 3; ++i) if (args[1] == f->residual[i]) {
		out->sequent = (struct ir_sequent){IR_COMPUTATION, premises[0].context, args[1], premises[0].subject}; return 1;
	}
	return 0;
}
static void init(struct fixture *f)
{
	*f = (struct fixture){.graph = ir_graph_create()}; assert(f->graph);
	ir_language_init(&f->language, f->graph);
	assert(ir_pi_init(&f->pi, &f->language) && ir_cbpv_init(&f->cbpv, &f->language) && ir_hott_init(&f->hott, &f->language));
	assert(ir_pi_actions(&f->pi, &f->hott) && ir_cbpv_actions(&f->cbpv, &f->hott));
	assert(ir_verifier_init(&f->verifier, &f->language));
	assert(ir_conversion_init(&f->conversion, &f->verifier, 4, (const struct ir_rule []){
		ir_pi_rule(&f->pi), ir_cbpv_rule(&f->cbpv), ir_hott_conversion_rule(&f->hott), {&residual_owner, f, residual}}));
	assert(ir_pi_verifier_init(&f->pi_rules, &f->verifier, &f->pi, &f->conversion));
	assert(ir_cbpv_verifier_init(&f->cbpv_rules, &f->verifier, &f->cbpv, &f->pi, &f->conversion));
	assert(ir_hott_verifier_init(&f->hott_rules, &f->verifier, &f->hott, &f->pi, &f->cbpv_rules, &f->conversion));
	for (size_t i = 0; i < 3; ++i) f->residual[i] = ir_reference(f->graph, ir_object_create(f->graph, IR_SEMANTIC, &residual_owner, NULL));
	f->constant = ir_verifier_register(&f->verifier, "proof_test_residual_v1", &proof_owner, 2, 1, f, constant); assert(f->constant);
}
static void destroy(struct fixture *f)
{
	assert(ir_conversion_destroy(&f->conversion) && ir_verifier_destroy(&f->verifier));
	ir_hott_destroy(&f->hott); ir_language_destroy(&f->language); ir_graph_destroy(f->graph);
}
static const struct ir_term *p(struct fixture *f, const struct ir_term *op, size_t n, const struct ir_term *const *args)
{ return ir_proof(&f->verifier, op, n, args); }
static const struct ir_term *p1(struct fixture *f, const struct ir_term *op, const struct ir_term *a)
{ return p(f, op, 1, &a); }
static const struct ir_term *p2(struct fixture *f, const struct ir_term *op, const struct ir_term *a, const struct ir_term *b)
{ return p(f, op, 2, (const struct ir_term *[]){a, b}); }
static const struct ir_term *p3(struct fixture *f, const struct ir_term *op, const struct ir_term *a, const struct ir_term *b, const struct ir_term *c)
{ return p(f, op, 3, (const struct ir_term *[]){a, b, c}); }
static const struct ir_term *key(struct fixture *f)
{ return ir_reference(f->graph, ir_object_create(f->graph, IR_BINDER, NULL, NULL)); }
static struct ir_sequent check(struct fixture *f, const struct ir_term *proof, enum ir_compute_status expected)
{
	assert(proof); struct ir_verification *v = ir_verification_start(&f->verifier, proof); assert(v);
	enum ir_compute_status status = ir_verification_advance(v, 10000);
	if (status != expected) fprintf(stderr, "quoted identity expected status %d, got %d\n", expected, status);
	assert(status == expected); struct ir_sequent result = {0};
	assert(ir_verification_result(v, &result) == (expected == IR_COMPUTE_DONE));
	ir_verification_destroy(v); return result;
}

static size_t comparison_faults(size_t after, int lambda)
{
	struct fixture f; init(&f);
	const struct ir_term *c = f.residual[0], *thunk = ir_cbpv_apply(&f.cbpv, IR_CBPV_THUNK, 1, &c);
	const struct ir_term *redex = ir_cbpv_apply(&f.cbpv, IR_CBPV_FORCE, 1, &thunk);
	const struct ir_term *left, *right;
	if (lambda) {
		left = ir_lambda(f.graph, key(&f)->as.reference, redex);
		right = ir_lambda(f.graph, key(&f)->as.reference, c);
	} else {
		const struct ir_term *type = ir_cbpv_apply(&f.cbpv, IR_CBPV_F, 3,
			(const struct ir_term *[]){f.cbpv.unspecified, f.cbpv.empty_effects, ir_universe(&f.pi, "0")});
		left = ir_hott_instance(&f.hott, ir_hott_act(&f.hott, type), redex, redex);
		right = ir_hott_instance(&f.hott, ir_hott_act(&f.hott, type), c, c);
		left = ir_cbpv_apply(&f.cbpv, IR_CBPV_U, 1, &left);
		right = ir_cbpv_apply(&f.cbpv, IR_CBPV_U, 1, &right);
	}
	const struct ir_term *marker = f.verifier.empty_context;
	struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	const struct ir_term *request = ir_conversion_guard(&f.conversion, marker, left, right);
	struct ir_compute work; enum ir_compute_status status = IR_COMPUTE_FAULT;
	if (request) {
		struct ir_rule rule = ir_conversion_rule(&f.conversion);
		ir_compute_init(&work, f.graph, &rule, 1, request, IR_WEAK_HEAD); status = ir_compute_advance(&work, 1000);
	}
	int failed = ir_memory_end(&memory);
	if (after == SIZE_MAX) assert(!failed && status == IR_COMPUTE_DONE && work.term == marker);
	else assert(failed && status == IR_COMPUTE_FAULT);
	assert(f.observations == 0); size_t count = memory.attempts; destroy(&f); return count;
}

int main(int argc, char **argv)
{
	struct fixture f; init(&f); struct ir_module module; ir_module_init(&module, &f.pi); module.artifact = 1;
	const struct ir_term *g = f.verifier.proof_empty_context, *u0 = p2(&f, f.pi_rules.universe, g, ir_universe(&f.pi, "0"));
	const struct ir_term *u1 = p2(&f, f.pi_rules.universe, g, ir_universe(&f.pi, "1"));
	const struct ir_term *a = key(&f), *ga = p3(&f, f.verifier.proof_context_extend, g, u1, a);
	const struct ir_term *at = p1(&f, f.pi_rules.value_type, p2(&f, f.verifier.proof_variable, ga, a));
	const struct ir_term *types[] = {
		p3(&f, f.pi_rules.pi_type, u1, p3(&f, f.cbpv_rules.f, at, f.cbpv.total, f.cbpv.empty_effects), a),
		p3(&f, f.cbpv_rules.f, u0, f.cbpv.unspecified, f.cbpv.empty_effects)
	};
	for (size_t i = 0; i < 2; ++i) {
		const struct ir_term *ut = p1(&f, f.cbpv_rules.u, types[i]), *q = key(&f), *r = key(&f);
		const struct ir_term *gq = p3(&f, f.verifier.proof_context_extend, g, ut, q);
		const struct ir_term *gr = p3(&f, f.verifier.proof_context_extend, gq, p2(&f, f.verifier.proof_weaken, ut, gq), r);
		const struct ir_term *qt = p2(&f, f.verifier.proof_weaken, ut, gr), *ct = p2(&f, f.verifier.proof_weaken, types[i], gr);
		const struct ir_term *qv = p2(&f, f.verifier.proof_variable, gr, q), *rv = p2(&f, f.verifier.proof_variable, gr, r);
		const struct ir_term *qc = p1(&f, f.cbpv_rules.force, qv), *rc = p1(&f, f.cbpv_rules.force, rv);
		const struct ir_term *ci = p3(&f, f.hott_rules.instance, p1(&f, f.hott_rules.diagonal, ct), qc, rc);
		const struct ir_term *ui = p1(&f, f.cbpv_rules.u, ci);
		const struct ir_term *qi = p3(&f, f.hott_rules.instance, p1(&f, f.hott_rules.diagonal, qt), qv, rv);
		struct ir_sequent cformed = check(&f, ci, IR_COMPUTE_DONE), uformed = check(&f, ui, IR_COMPUTE_DONE);
		assert(cformed.kind == IR_COMPUTATION_TYPE && uformed.kind == IR_VALUE_TYPE && cformed.classifier == uformed.classifier);
		check(&f, p1(&f, f.pi_rules.type_value, ci), IR_COMPUTE_ERROR);
		const struct ir_term *w = key(&f), *gw = p3(&f, f.verifier.proof_context_extend, gr, qi, w);
		const struct ir_term *wv = p2(&f, f.verifier.proof_variable, gw, w);
		const struct ir_term *observed = p1(&f, f.cbpv_rules.force, p2(&f, f.conversion.proof_convert, wv,
			p2(&f, f.verifier.proof_weaken, ui, gw)));
		assert(check(&f, observed, IR_COMPUTE_DONE).kind == IR_COMPUTATION);
		check(&f, p1(&f, f.cbpv_rules.extract, observed), IR_COMPUTE_ERROR);
		const struct ir_term *refl = p2(&f, f.hott_rules.reflexivity, ct, qc);
		struct ir_sequent proof = check(&f, refl, IR_COMPUTE_DONE);
		assert(proof.kind == IR_COMPUTATION && ir_alpha_equal(proof.subject, ir_hott_act(&f.hott, check(&f, qc, IR_COMPUTE_DONE).subject)) == 1);
		check(&f, p1(&f, f.cbpv_rules.extract, refl), IR_COMPUTE_ERROR);
		check(&f, p3(&f, f.hott_rules.confirmation, ct, qc, rc), IR_COMPUTE_ERROR);
		check(&f, p3(&f, f.hott_rules.confirmation, qt, qv, p1(&f, f.cbpv_rules.thunk, qc)), IR_COMPUTE_ERROR);
		assert(ir_module_emit(&module, NULL, IR_DEFINITION, i ? "partial_observed" : "main", observed, NULL));
		assert(ir_module_emit(&module, NULL, IR_DEFINITION, i ? "partial_reflexivity" : "pi_reflexivity", refl, NULL));
		const struct ir_term *value_refl = p2(&f, f.hott_rules.reflexivity, qt, qv);
		const struct ir_term *step = p1(&f, f.conversion.proof_step,
			p1(&f, f.cbpv_rules.force, p1(&f, f.conversion.proof_normalize, value_refl)));
		assert(check(&f, step, IR_COMPUTE_DONE).kind == IR_COMPUTATION);
		assert(ir_module_emit(&module, NULL, IR_DEFINITION, i ? "partial_step" : "pi_step", step, NULL));
	}
	const struct ir_term *value_step = p1(&f, f.conversion.proof_step, p1(&f, f.cbpv_rules.extract,
		p1(&f, f.cbpv_rules.return_, p1(&f, f.pi_rules.type_value, u0))));
	struct ir_sequent stepped = check(&f, value_step, IR_COMPUTE_DONE);
	assert(stepped.kind == IR_VALUE && stepped.subject == ir_universe(&f.pi, "0"));
	assert(ir_module_emit(&module, NULL, IR_DEFINITION, "value_step", value_step, NULL));
	const struct ir_term *c = p2(&f, f.constant, types[1], f.residual[0]);
	check(&f, p2(&f, f.hott_rules.reflexivity, types[1], c), IR_COMPUTE_DONE);
	check(&f, p3(&f, f.hott_rules.confirmation, types[1], c, c), IR_COMPUTE_DONE); assert(f.observations == 0);
	check(&f, p1(&f, f.conversion.proof_step, c), IR_COMPUTE_DONE); assert(f.observations == 1);
	const struct ir_term *stopped = p2(&f, f.constant, types[1], f.residual[2]);
	check(&f, p1(&f, f.conversion.proof_step, stopped), IR_COMPUTE_BLOCKED);
	check(&f, p1(&f, f.conversion.proof_step, u0), IR_COMPUTE_ERROR);
	check(&f, p1(&f, f.conversion.proof_step, p1(&f, f.cbpv_rules.return_, p1(&f, f.pi_rules.type_value, u0))), IR_COMPUTE_ERROR);
	if (argc == 2) assert(ir_module_save(argv[1], &module, NULL)); else assert(argc == 1);
	ir_module_destroy(&module); destroy(&f);
	size_t application = comparison_faults(SIZE_MAX, 0), lambda = comparison_faults(SIZE_MAX, 1);
	for (size_t i = 0; i < application; ++i) comparison_faults(i, 0);
	for (size_t i = 0; i < lambda; ++i) comparison_faults(i, 1);
	printf("quoted-identity: Pi/partial computation observations, phase/bound/eta guards, derived CF reflexivity without residual evaluation, strict typed steps/blocking and %zu application/%zu Lambda conversion faults passed\n", application, lambda);
	return 0;
}
