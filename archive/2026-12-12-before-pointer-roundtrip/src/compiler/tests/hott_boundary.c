#include "hott_boundary.h"
#include "cbpv_hott.h"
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
	struct ir_context_maps maps;
	struct ir_pi_verifier pi_rules;
	struct ir_cbpv_verifier cbpv_rules;
	struct ir_hott_verifier hott_rules;
	struct ir_hott_boundaries boundaries;
	struct ir_cbpv_hott cbpv_hott;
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
	assert(ir_context_maps_init(&f->maps, &f->verifier, &f->conversion));
	assert(ir_pi_verifier_init(&f->pi_rules, &f->verifier, &f->pi, &f->conversion));
	assert(ir_cbpv_verifier_init(&f->cbpv_rules, &f->verifier, &f->cbpv, &f->pi, &f->conversion));
	assert(ir_hott_verifier_init(&f->hott_rules, &f->verifier, &f->hott, &f->pi, &f->cbpv_rules, &f->conversion));
	assert(ir_hott_boundaries_init(&f->boundaries, &f->hott_rules, &f->maps));
	assert(ir_cbpv_hott_init(&f->cbpv_hott, &f->cbpv_rules, &f->boundaries));
	assert(!ir_pi_actions(&f->pi, &f->hott));
}

static void destroy(struct fixture *f)
{
	assert(ir_conversion_destroy(&f->conversion) && ir_verifier_destroy(&f->verifier));
	ir_hott_destroy(&f->hott); ir_language_destroy(&f->language); ir_graph_destroy(f->graph);
}

static const struct ir_term *p1(struct fixture *f, const struct ir_term *op, const struct ir_term *a)
{ return ir_proof(&f->verifier, op, 1, &a); }
static const struct ir_term *p2(struct fixture *f, const struct ir_term *op, const struct ir_term *a, const struct ir_term *b)
{ return ir_proof(&f->verifier, op, 2, (const struct ir_term *[]){a, b}); }
static const struct ir_term *p3(struct fixture *f, const struct ir_term *op, const struct ir_term *a, const struct ir_term *b, const struct ir_term *c)
{ return ir_proof(&f->verifier, op, 3, (const struct ir_term *[]){a, b, c}); }
static const struct ir_term *binder(struct fixture *f)
{ return ir_reference(f->graph, ir_object_create(f->graph, IR_BINDER, NULL, NULL)); }
static const struct ir_term *universe(struct fixture *f, const struct ir_term *context, const char *level)
{ return p2(f, f->pi_rules.universe, context, ir_universe(&f->pi, level)); }
static const struct ir_term *var(struct fixture *f, const struct ir_term *context, const struct ir_term *name)
{ return p2(f, f->verifier.proof_variable, context, name); }
static const struct ir_term *type_var(struct fixture *f, const struct ir_term *context, const struct ir_term *name)
{ return p1(f, f->pi_rules.value_type, var(f, context, name)); }
static const struct ir_term *ctx(struct fixture *f, const struct ir_term *context, const struct ir_term *type, const struct ir_term *name)
{ return p3(f, f->verifier.proof_context_extend, context, type, name); }
static const struct ir_term *weaken(struct fixture *f, const struct ir_term *certificate, const struct ir_term *context)
{ return p2(f, f->verifier.proof_weaken, certificate, context); }
static const struct ir_term *family(struct fixture *f, const struct ir_term *context, const struct ir_term *name)
{ return p1(f, f->hott_rules.value_family_proof, var(f, context, name)); }
static const struct ir_term *extend(struct fixture *f, const struct ir_term *prefix, const struct ir_term *left,
	const struct ir_term *right, const struct ir_term *family, const struct ir_term *witness)
{ return ir_proof(&f->verifier, f->boundaries.proof_extend, 5, (const struct ir_term *[]){prefix, left, right, family, witness}); }

static struct ir_sequent check(struct fixture *f, const struct ir_term *certificate, int valid)
{
	struct ir_verification *verification = ir_verification_start(&f->verifier, certificate); assert(verification);
	struct ir_sequent result = {0}; enum ir_compute_status status = ir_verification_advance(verification, 30000);
	if (status != (valid ? IR_COMPUTE_DONE : IR_COMPUTE_ERROR)) fprintf(stderr, "boundary expected %d, status %d\n", valid, status);
	assert(status == (valid ? IR_COMPUTE_DONE : IR_COMPUTE_ERROR));
	assert(ir_verification_result(verification, &result) == valid);
	ir_verification_destroy(verification); return result;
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
	struct fixture f; init(&f); const struct ir_term *e = f.verifier.proof_empty_context;
	const struct ir_term *a_type = binder(&f), *b_type = binder(&f), *r = binder(&f), *s = binder(&f);
	const struct ir_term *a = binder(&f), *b = binder(&f), *p = binder(&f), *q = binder(&f), *p_other = binder(&f);
	const struct ir_term *ga = ctx(&f, e, universe(&f, e, "1"), a_type);
	const struct ir_term *gb = ctx(&f, ga, universe(&f, ga, "1"), b_type);
	const struct ir_term *universe_family = p1(&f, f.hott_rules.diagonal, universe(&f, gb, "1"));
	const struct ir_term *rtype = p3(&f, f.hott_rules.instance, universe_family, var(&f, gb, a_type), var(&f, gb, b_type));
	const struct ir_term *gr = ctx(&f, gb, rtype, r), *gs = ctx(&f, gr, weaken(&f, rtype, gr), s);
	const struct ir_term *gva = ctx(&f, gs, type_var(&f, gs, a_type), a);
	const struct ir_term *gvb = ctx(&f, gva, type_var(&f, gva, b_type), b);
	const struct ir_term *ptype = p3(&f, f.hott_rules.instance, family(&f, gvb, r), var(&f, gvb, a), var(&f, gvb, b));
	const struct ir_term *gp = ctx(&f, gvb, ptype, p);
	const struct ir_term *qtype = p3(&f, f.hott_rules.instance, family(&f, gp, s), var(&f, gp, a), var(&f, gp, b));
	const struct ir_term *gq = ctx(&f, gp, qtype, q);
	const struct ir_term *destination = ctx(&f, gq, weaken(&f, ptype, gq), p_other);
	const struct ir_term *t = binder(&f), *x = binder(&f);
	const struct ir_term *gt = ctx(&f, e, universe(&f, e, "1"), t);
	const struct ir_term *gx = ctx(&f, gt, type_var(&f, gt, t), x);
	const struct ir_term *m0 = p1(&f, f.maps.proof_empty, destination);
	const struct ir_term *mt_left = p3(&f, f.maps.proof_extend, m0, gt, var(&f, destination, a_type));
	const struct ir_term *mt_right = p3(&f, f.maps.proof_extend, m0, gt, var(&f, destination, b_type));
	const struct ir_term *empty = p1(&f, f.boundaries.proof_empty, destination);
	const struct ir_term *closed_universe = p1(&f, f.hott_rules.diagonal, universe(&f, destination, "1"));
	const struct ir_term *bt = extend(&f, empty, mt_left, mt_right, closed_universe, var(&f, destination, r));
	struct ir_hott_boundary_view view; struct ir_sequent boundary = check(&f, bt, 1);
	assert(ir_hott_boundary_view(&f.boundaries, &boundary, &view));
	const struct ir_term *t_action = p2(&f, f.boundaries.proof_scope, type_var(&f, gt, t), bt);
	struct ir_sequent acted_type = check(&f, t_action, 1);
	assert(acted_type.kind == IR_LOCAL && normal(&f, acted_type.subject) == r);
	const struct ir_term *mx_left = p3(&f, f.maps.proof_extend, p1(&f, f.boundaries.proof_left, bt), gx, var(&f, destination, a));
	const struct ir_term *mx_right = p3(&f, f.maps.proof_extend, p1(&f, f.boundaries.proof_right, bt), gx, var(&f, destination, b));
	const struct ir_term *bx = extend(&f, bt, mx_left, mx_right, t_action, var(&f, destination, p));
	const struct ir_term *x_action = p2(&f, f.boundaries.proof_scope, var(&f, gx, x), bx);
	struct ir_sequent acted = check(&f, x_action, 1);
	assert(acted.kind == IR_VALUE && normal(&f, acted.subject) == p);
	assert(normal(&f, acted.classifier) == check(&f, var(&f, destination, p), 1).classifier);
	assert(check(&f, p2(&f, f.maps.proof_substitute, var(&f, gx, x), p1(&f, f.boundaries.proof_left, bx)), 1).subject == a);
	assert(check(&f, p2(&f, f.maps.proof_substitute, var(&f, gx, x), p1(&f, f.boundaries.proof_right, bx)), 1).subject == b);
	const struct ir_term *source_f = p3(&f, f.cbpv_rules.f, type_var(&f, gx, t), f.cbpv.total, f.cbpv.empty_effects);
	const struct ir_term *f_action = p3(&f, f.cbpv_hott.f, source_f, bx, t_action);
	struct ir_sequent acted_f = check(&f, f_action, 1); enum ir_judgement f_phase;
	assert(ir_hott_family_view(&f.hott_rules, &acted_f, &f_phase, NULL, NULL, NULL) && f_phase == IR_COMPUTATION_TYPE);
	const struct ir_term *source_return = p1(&f, f.cbpv_rules.return_, var(&f, gx, x));
	const struct ir_term *return_action = ir_proof(&f.verifier, f.cbpv_hott.return_, 4,
		(const struct ir_term *[]){source_return, bx, f_action, x_action});
	struct ir_sequent acted_return = check(&f, return_action, 1);
	const struct ir_term *returned_p = ir_cbpv_apply(&f.cbpv, IR_CBPV_RETURN, 1, &p);
	const struct ir_term *expected_f = ir_cbpv_apply(&f.cbpv, IR_CBPV_F, 3,
		(const struct ir_term *[]){f.cbpv.total, f.cbpv.empty_effects, normal(&f, acted.classifier)});
	assert(acted_return.kind == IR_COMPUTATION && normal(&f, acted_return.subject) == returned_p);
	assert(normal(&f, acted_return.classifier) == expected_f);
	const struct ir_term *normalized_return = p1(&f, f.conversion.proof_normalize, return_action);
	const struct ir_term *extracted_action = p1(&f, f.cbpv_rules.extract, normalized_return);
	assert(normal(&f, check(&f, extracted_action, 1).subject) == p);
	const struct ir_term *source_u = p1(&f, f.cbpv_rules.u, source_f);
	const struct ir_term *u_action = ir_proof(&f.verifier, f.cbpv_hott.u, 4,
		(const struct ir_term *[]){source_u, bx, t_action, f_action});
	struct ir_sequent acted_u = check(&f, u_action, 1);
	assert(ir_hott_family_view(&f.hott_rules, &acted_u, &f_phase, NULL, NULL, NULL) && f_phase == IR_VALUE_TYPE);
	const struct ir_term *checked_source_thunk = p1(&f, f.cbpv_rules.thunk, source_return);
	const struct ir_term *checked_thunk_action = ir_proof(&f.verifier, f.cbpv_hott.thunk, 4,
		(const struct ir_term *[]){checked_source_thunk, bx, u_action, return_action});
	const struct ir_term *forced_action = p1(&f, f.cbpv_rules.force, p1(&f, f.conversion.proof_normalize, checked_thunk_action));
	assert(normal(&f, check(&f, forced_action, 1).subject) == returned_p);
	const struct ir_term *quote_left = p2(&f, f.maps.proof_substitute, checked_source_thunk, p1(&f, f.boundaries.proof_left, bx));
	const struct ir_term *quote_right = p2(&f, f.maps.proof_substitute, checked_source_thunk, p1(&f, f.boundaries.proof_right, bx));
	const struct ir_term *quote_identity = p3(&f, f.hott_rules.instance, u_action, quote_left, quote_right);
	const struct ir_term *quoted_computation = p2(&f, f.conversion.proof_convert,
		p1(&f, f.cbpv_rules.thunk, return_action), quote_identity);
	check(&f, quoted_computation, 1);
	check(&f, p3(&f, f.hott_rules.confirmation, quote_identity, checked_thunk_action, quoted_computation), 0);
	check(&f, p2(&f, f.maps.proof_substitute, checked_thunk_action, p1(&f, f.maps.proof_identity, destination)), 1);
	const struct ir_term *other_family = family(&f, destination, s);
	const struct ir_term *other_f = p1(&f, f.cbpv_hott.returning, other_family);
	const struct ir_term *other_u = p2(&f, f.cbpv_hott.quoted, other_f, other_family);
	check(&f, other_u, 1);
	check(&f, ir_proof(&f.verifier, f.cbpv_hott.u, 4,
		(const struct ir_term *[]){source_u, bt, t_action, f_action}), 0);
	check(&f, ir_proof(&f.verifier, f.cbpv_hott.u, 4,
		(const struct ir_term *[]){source_u, bx, other_family, other_f}), 0);
	check(&f, ir_proof(&f.verifier, f.cbpv_hott.thunk, 4,
		(const struct ir_term *[]){checked_source_thunk, bx, other_u, return_action}), 0);
	const struct ir_term *other_return = p1(&f, f.cbpv_rules.return_, var(&f, destination, p_other));
	check(&f, ir_proof(&f.verifier, f.cbpv_hott.thunk, 4,
		(const struct ir_term *[]){checked_source_thunk, bx, u_action, other_return}), 0);
	check(&f, p3(&f, f.cbpv_hott.f, source_f, bt, t_action), 0);
	check(&f, p3(&f, f.cbpv_hott.f, source_f, bx, family(&f, destination, s)), 0);
	const struct ir_term *partial_f = p3(&f, f.cbpv_rules.f, type_var(&f, gx, t), f.cbpv.unspecified, f.cbpv.empty_effects);
	check(&f, p3(&f, f.cbpv_hott.f, partial_f, bx, t_action), 0);
	check(&f, p3(&f, f.cbpv_hott.f, p1(&f, f.cbpv_rules.u, source_f), bx, t_action), 0);
	check(&f, ir_proof(&f.verifier, f.cbpv_hott.return_, 4,
		(const struct ir_term *[]){source_return, bx, t_action, x_action}), 0);
	check(&f, ir_proof(&f.verifier, f.cbpv_hott.return_, 4,
		(const struct ir_term *[]){source_return, bx, f_action, var(&f, destination, p_other)}), 0);
	check(&f, ir_proof(&f.verifier, f.cbpv_hott.return_, 4,
		(const struct ir_term *[]){source_return, bx, f_action, p1(&f, f.cbpv_rules.return_, x_action)}), 0);
	struct ir_hott_boundary_view bview; struct ir_sequent bseq = check(&f, bx, 1);
	assert(ir_hott_boundary_view(&f.boundaries, &bseq, &bview));
	const struct ir_term *partial_family = ir_hott_boundary_action(&f.boundaries, &bview, check(&f, partial_f, 1).context, check(&f, partial_f, 1).subject);
	const struct ir_term *return_a = ir_cbpv_apply(&f.cbpv, IR_CBPV_RETURN, 1, &a), *return_b = ir_cbpv_apply(&f.cbpv, IR_CBPV_RETURN, 1, &b);
	const struct ir_term *partial_instance = ir_hott_instance(&f.hott, partial_family, return_a, return_b);
	/* Weakening may remove the unused x boundary; partial F still does not
	 * acquire a returning instance or lose the selected t correspondence. */
	struct ir_hott_boundary_view prefix_view;
	struct ir_sequent prefix_seq = check(&f, bt, 1), prefix_context = check(&f, gt, 1);
	assert(ir_hott_boundary_view(&f.boundaries, &prefix_seq, &prefix_view));
	const struct ir_term *prefix_f = p3(&f, f.cbpv_rules.f, type_var(&f, gt, t), f.cbpv.unspecified, f.cbpv.empty_effects);
	const struct ir_term *prefix_family = ir_hott_boundary_action(&f.boundaries, &prefix_view,
		prefix_context.subject, check(&f, prefix_f, 1).subject);
	const struct ir_term *partial_normal = normal(&f, partial_instance);
	assert(ir_alpha_equal(partial_normal, ir_hott_instance(&f.hott, prefix_family, return_a, return_b)) == 1);
	assert(!ir_cbpv_view(&f.cbpv, IR_CBPV_F, partial_normal, NULL));
	const struct ir_term *source_thunk = p1(&f, f.cbpv_rules.thunk, source_return);
	struct ir_sequent thunk = check(&f, source_thunk, 1);
	const struct ir_term *thunk_action = ir_hott_boundary_action(&f.boundaries, &bview, thunk.context, thunk.subject);
	const struct ir_term *thunk_boundary = ir_hott_boundary(&f.hott, f.hott.empty, a, b, p);
	const struct ir_term *thunk_expected = ir_hott_scoped(&f.hott, thunk_boundary,
		ir_lambda(f.graph, x->as.reference, thunk.subject));
	/* Structural weakening removes unused t; the remaining THUNK action stays
	 * opaque and retains the selected x correspondence without a new U law. */
	assert(ir_alpha_equal(normal(&f, thunk_action), thunk_expected) == 1);
	check(&f, p2(&f, f.boundaries.proof_scope, var(&f, gt, t), bt), 1);
	check(&f, p2(&f, f.boundaries.proof_scope, universe(&f, gx, "0"), bx), 1);
	check(&f, p2(&f, f.boundaries.proof_scope, p1(&f, f.pi_rules.type_value, universe(&f, gx, "0")), bx), 1);
	const struct ir_term *closed_f = p3(&f, f.cbpv_rules.f, universe(&f, gx, "0"), f.cbpv.total, f.cbpv.empty_effects);
	const struct ir_term *closed_f_action = p2(&f, f.boundaries.proof_scope, closed_f, bx);
	struct ir_sequent closed_family = check(&f, closed_f_action, 1); enum ir_judgement phase;
	assert(ir_hott_family_view(&f.hott_rules, &closed_family, &phase, NULL, NULL, NULL) && phase == IR_COMPUTATION_TYPE);
	const struct ir_term *highest_action = p2(&f, f.boundaries.proof_scope, universe(&f, gx, "18446744073709551614"), bx);
	check(&f, highest_action, 1);
	check(&f, p1(&f, f.hott_rules.family_value, highest_action), 1);
	const struct ir_term *dependent_f = p3(&f, f.cbpv_rules.f, type_var(&f, gx, t), f.cbpv.total, f.cbpv.empty_effects);
	check(&f, p2(&f, f.boundaries.proof_scope, p1(&f, f.cbpv_rules.u, dependent_f), bx), 0);
	check(&f, p2(&f, f.boundaries.proof_scope, p1(&f, f.cbpv_rules.return_, var(&f, gx, x)), bx), 0);
	check(&f, extend(&f, bt, mx_left, mx_right, family(&f, destination, s), var(&f, destination, q)), 0);
	check(&f, extend(&f, bt, mx_left, mx_right, t_action, var(&f, destination, q)), 0);
	check(&f, extend(&f, empty, mt_right, mt_left, closed_universe, var(&f, destination, r)), 0);
	check(&f, extend(&f, bt, mt_left, mx_right, t_action, var(&f, destination, p)), 0);
	const struct ir_term *wrong_prefix = p3(&f, f.maps.proof_extend, mt_right, gx, var(&f, destination, b));
	check(&f, extend(&f, bt, wrong_prefix, mx_right, t_action, var(&f, destination, p)), 0);
	/* A source annotation can mention t before reducing to the constant U1.
	 * The prescribed family check must use conversion, not free-name tests. */
	const struct ir_term *z = binder(&f), *y = binder(&f);
	const struct ir_term *gtz = ctx(&f, gt, universe(&f, gt, "1"), z);
	const struct ir_term *constant_body = p1(&f, f.cbpv_rules.return_, p1(&f, f.pi_rules.type_value, universe(&f, gtz, "1")));
	const struct ir_term *constant_function = p3(&f, f.pi_rules.lambda, universe(&f, gt, "1"), constant_body, z);
	const struct ir_term *computed_type = p1(&f, f.pi_rules.value_type,
		p1(&f, f.cbpv_rules.extract, p2(&f, f.pi_rules.application, constant_function, var(&f, gt, t))));
	assert(ir_free_occurs(check(&f, computed_type, 1).subject, t->as.reference) == 1);
	const struct ir_term *gy = ctx(&f, gt, computed_type, y);
	const struct ir_term *my_left = p3(&f, f.maps.proof_extend, mt_left, gy, var(&f, destination, a_type));
	const struct ir_term *my_right = p3(&f, f.maps.proof_extend, mt_right, gy, var(&f, destination, b_type));
	const struct ir_term *by = extend(&f, bt, my_left, my_right, closed_universe, var(&f, destination, r));
	check(&f, by, 1);
	check(&f, extend(&f, bt, my_left, my_right, t_action, var(&f, destination, r)), 0);
	struct ir_sequent forged = check(&f, bx, 1);
	check(&f, ir_sequent_term(&f.verifier, &forged), 0);
	const struct ir_term *bx2 = extend(&f, bt, mx_left, mx_right, t_action, var(&f, destination, p_other));
	const struct ir_term *x_action2 = p2(&f, f.boundaries.proof_scope, var(&f, gx, x), bx2);
	assert(normal(&f, check(&f, x_action2, 1).subject) == p_other);
	check(&f, ir_proof(&f.verifier, f.cbpv_hott.return_, 4,
		(const struct ir_term *[]){source_return, bx, f_action, x_action2}), 0);
	const struct ir_term *f_action2 = p3(&f, f.cbpv_hott.f, source_f, bx2, t_action);
	const struct ir_term *return_action2 = ir_proof(&f.verifier, f.cbpv_hott.return_, 4,
		(const struct ir_term *[]){source_return, bx2, f_action2, x_action2});
	const struct ir_term *returned_other = ir_cbpv_apply(&f.cbpv, IR_CBPV_RETURN, 1, &p_other);
	assert(normal(&f, check(&f, return_action2, 1).subject) == returned_other);
	check(&f, p3(&f, f.hott_rules.confirmation, weaken(&f, ptype, destination), x_action, x_action2), 0);
	const struct ir_term *identity = p1(&f, f.maps.proof_identity, destination);
	struct ir_sequent reindexed = check(&f, p2(&f, f.maps.proof_substitute, bx, identity), 1);
	assert(ir_hott_boundary_view(&f.boundaries, &reindexed, NULL));
	assert(normal(&f, check(&f, p2(&f, f.maps.proof_substitute, return_action, identity), 1).subject) == returned_p);
	/* The same object can be a formal source key and a free destination value;
	 * the source Lambda telescope must not capture the selected ambient center. */
	const struct ir_term *diagonal_map = p3(&f, f.maps.proof_extend, p1(&f, f.maps.proof_empty, gt), gt, var(&f, gt, t));
	const struct ir_term *diagonal_center = p2(&f, f.hott_rules.reflexivity, universe(&f, gt, "1"), var(&f, gt, t));
	const struct ir_term *diagonal = extend(&f, p1(&f, f.boundaries.proof_empty, gt), diagonal_map, diagonal_map,
		p1(&f, f.hott_rules.diagonal, universe(&f, gt, "1")), diagonal_center);
	const struct ir_term *diagonal_action = p2(&f, f.boundaries.proof_scope, var(&f, gt, t), diagonal);
	assert(normal(&f, check(&f, diagonal_action, 1).subject) == ir_hott_act(&f.hott, t));
	const struct ir_term *diagonal_f = p3(&f, f.cbpv_rules.f, universe(&f, gt, "1"), f.cbpv.total, f.cbpv.empty_effects);
	const struct ir_term *diagonal_f_action = p3(&f, f.cbpv_hott.f, diagonal_f, diagonal,
		p1(&f, f.hott_rules.diagonal, universe(&f, gt, "1")));
	const struct ir_term *diagonal_return = ir_proof(&f.verifier, f.cbpv_hott.return_, 4,
		(const struct ir_term *[]){p1(&f, f.cbpv_rules.return_, var(&f, gt, t)), diagonal, diagonal_f_action, diagonal_action});
	const struct ir_term *diagonal_witness = ir_hott_act(&f.hott, t);
	assert(normal(&f, check(&f, diagonal_return, 1).subject) == ir_cbpv_apply(&f.cbpv, IR_CBPV_RETURN, 1, &diagonal_witness));
	struct ir_rule rule = ir_conversion_rule(&f.conversion); struct ir_compute whole, split;
	const struct ir_term *request = ir_conversion_request(&f.conversion, acted.subject);
	ir_compute_init(&whole, f.graph, &rule, 1, request, IR_WEAK_HEAD);
	assert(ir_compute_advance(&whole, 20) == IR_COMPUTE_DONE);
	ir_compute_init(&split, f.graph, &rule, 1, request, IR_WEAK_HEAD);
	assert(ir_compute_advance(&split, 0) == IR_COMPUTE_PENDING && split.term == request);
	assert(ir_compute_advance(&split, 1) == IR_COMPUTE_PENDING);
	assert(ir_compute_advance(&split, 20) == IR_COMPUTE_DONE && split.term == whole.term && split.steps == whole.steps);
	request = ir_conversion_request(&f.conversion, acted_return.subject);
	ir_compute_init(&whole, f.graph, &rule, 1, request, IR_WEAK_HEAD);
	assert(ir_compute_advance(&whole, 50) == IR_COMPUTE_DONE);
	ir_compute_init(&split, f.graph, &rule, 1, request, IR_WEAK_HEAD);
	assert(ir_compute_advance(&split, 0) == IR_COMPUTE_PENDING && split.term == request);
	assert(ir_compute_advance(&split, 1) == IR_COMPUTE_PENDING);
	assert(ir_compute_advance(&split, 50) == IR_COMPUTE_DONE && split.term == whole.term && split.steps == whole.steps);
	char *saved = save(&f, x_action), *boundary_saved = save(&f, bx), *diagonal_saved = save(&f, diagonal_action);
	char *computed_saved = save(&f, by);
	char *return_saved = save(&f, return_action), *f_saved = save(&f, f_action);
	char *diagonal_return_saved = save(&f, diagonal_return);
	destroy(&f); init(&f);
	struct ir_module loaded; ir_module_init(&loaded, &f.pi); struct ir_diagnostic diagnostic;
	assert(ir_module_read(&loaded, saved, strlen(saved), 0, NULL, &diagnostic));
	assert(check(&f, ir_module_export(&loaded, "main", 4), 1).kind == IR_VALUE);
	assert(ir_module_read(&loaded, boundary_saved, strlen(boundary_saved), 0, NULL, &diagnostic));
	boundary = check(&f, ir_module_export(&loaded, "main", 4), 1);
	assert(ir_hott_boundary_view(&f.boundaries, &boundary, NULL));
	assert(ir_module_read(&loaded, diagonal_saved, strlen(diagonal_saved), 0, NULL, &diagnostic));
	acted = check(&f, ir_module_export(&loaded, "main", 4), 1);
	const struct ir_object *ambient;
	assert(ir_context_view(&f.verifier, acted.context, NULL, NULL, &ambient));
	assert(normal(&f, acted.subject) == ir_hott_act(&f.hott, ir_reference(f.graph, ambient)));
	assert(ir_module_read(&loaded, computed_saved, strlen(computed_saved), 0, NULL, &diagnostic));
	boundary = check(&f, ir_module_export(&loaded, "main", 4), 1);
	assert(ir_hott_boundary_view(&f.boundaries, &boundary, NULL));
	assert(ir_module_read(&loaded, return_saved, strlen(return_saved), 0, NULL, &diagnostic));
	struct ir_sequent fresh_return = check(&f, ir_module_export(&loaded, "main", 4), 1);
	const struct ir_term *fresh_contents[3];
	assert(fresh_return.kind == IR_COMPUTATION && ir_cbpv_view(&f.cbpv, IR_CBPV_RETURN, normal(&f, fresh_return.subject), fresh_contents));
	assert(ir_cbpv_view(&f.cbpv, IR_CBPV_F, normal(&f, fresh_return.classifier), fresh_contents) && fresh_contents[0] == f.cbpv.total);
	assert(ir_module_read(&loaded, f_saved, strlen(f_saved), 0, NULL, &diagnostic));
	acted_f = check(&f, ir_module_export(&loaded, "main", 4), 1);
	assert(ir_hott_family_view(&f.hott_rules, &acted_f, &f_phase, NULL, NULL, NULL) && f_phase == IR_COMPUTATION_TYPE);
	assert(ir_module_read(&loaded, diagonal_return_saved, strlen(diagonal_return_saved), 0, NULL, &diagnostic));
	fresh_return = check(&f, ir_module_export(&loaded, "main", 4), 1);
	assert(ir_context_view(&f.verifier, fresh_return.context, NULL, NULL, &ambient));
	assert(ir_cbpv_view(&f.cbpv, IR_CBPV_RETURN, normal(&f, fresh_return.subject), fresh_contents));
	assert(fresh_contents[0] == ir_hott_act(&f.hott, ir_reference(f.graph, ambient)));
	free(saved); free(boundary_saved); free(diagonal_saved); free(computed_saved); free(return_saved); free(f_saved);
	free(diagonal_return_saved);
	ir_module_destroy(&loaded); destroy(&f);
	puts("hott-boundary: prescribed families, scoped variable/constant and CBPV F/RETURN action, distinct centers, rejected grades/maps and fresh-graph certificates passed");
	return 0;
}
