#include "context_map.h"
#include "hott_verify.h"
#include "pi_verify.h"
#include "cbpv_verify.h"
#include "module.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

static const char nominal_owner;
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
	const struct ir_term *nominals[2], *proof_nominal;
};

static int nominal(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)verifier; struct fixture *f = state;
	if (premises[0].kind != IR_CONTEXT || (arguments[1] != f->nominals[0] && arguments[1] != f->nominals[1])) return 0;
	conclusion->sequent = (struct ir_sequent){IR_VALUE_TYPE, premises[0].subject, arguments[1], ir_universe(&f->pi, "0")}; return 1;
}

static void init(struct fixture *f)
{
	*f = (struct fixture){.graph = ir_graph_create()}; assert(f->graph);
	ir_language_init(&f->language, f->graph);
	assert(ir_pi_init(&f->pi, &f->language) && ir_cbpv_init(&f->cbpv, &f->language) && ir_hott_init(&f->hott, &f->language));
	assert(ir_verifier_init(&f->verifier, &f->language));
	assert(ir_conversion_init(&f->conversion, &f->verifier, 3,
		(const struct ir_rule []){ir_pi_rule(&f->pi), ir_cbpv_rule(&f->cbpv), ir_hott_conversion_rule(&f->hott)}));
	assert(ir_context_maps_init(&f->maps, &f->verifier, &f->conversion));
	assert(ir_pi_verifier_init(&f->pi_rules, &f->verifier, &f->pi, &f->conversion));
	assert(ir_cbpv_verifier_init(&f->cbpv_rules, &f->verifier, &f->cbpv, &f->pi, &f->conversion));
	assert(ir_hott_verifier_init(&f->hott_rules, &f->verifier, &f->hott, &f->pi, &f->cbpv_rules, &f->conversion));
	for (size_t i = 0; i < 2; ++i) {
		f->nominals[i] = ir_reference(f->graph, ir_object_create(f->graph, IR_SEMANTIC, &nominal_owner, NULL));
		assert(f->nominals[i]);
	}
	f->proof_nominal = ir_verifier_register(&f->verifier, "proof_test_nominal_v1", &nominal_owner, 2, 1, f, nominal);
	assert(f->proof_nominal);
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
static const struct ir_term *binder(struct fixture *f)
{ return ir_reference(f->graph, ir_object_create(f->graph, IR_BINDER, NULL, NULL)); }
static const struct ir_term *variable(struct fixture *f, const struct ir_term *context, const struct ir_term *name)
{ return p2(f, f->verifier.proof_variable, context, name); }
static const struct ir_term *substitute(struct fixture *f, const struct ir_term *certificate, const struct ir_term *map)
{ return p2(f, f->maps.proof_substitute, certificate, map); }

static struct ir_sequent check(struct fixture *f, const struct ir_term *certificate, int valid)
{
	struct ir_verification *verification = ir_verification_start(&f->verifier, certificate); assert(verification);
	struct ir_sequent result = {0};
	assert(ir_verification_advance(verification, 20000) == (valid ? IR_COMPUTE_DONE : IR_COMPUTE_ERROR));
	assert(ir_verification_result(verification, &result) == valid);
	ir_verification_destroy(verification); return result;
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
	const struct ir_term *a = binder(&f), *x = binder(&f), *b = binder(&f), *y = binder(&f);
	const struct ir_term *ga = p3(&f, f.verifier.proof_context_extend, e, universe(&f, e, "2"), a);
	const struct ir_term *atype = p1(&f, f.pi_rules.value_type, variable(&f, ga, a));
	const struct ir_term *gax = p3(&f, f.verifier.proof_context_extend, ga, atype, x);
	const struct ir_term *vx = variable(&f, gax, x);
	const struct ir_term *gb = p3(&f, f.verifier.proof_context_extend, e, universe(&f, e, "2"), b);
	const struct ir_term *btype = p1(&f, f.pi_rules.value_type, variable(&f, gb, b));
	const struct ir_term *gby = p3(&f, f.verifier.proof_context_extend, gb, btype, y);
	const struct ir_term *empty = p1(&f, f.maps.proof_empty, e);
	const struct ir_term *first = p3(&f, f.maps.proof_extend, empty, ga, universe(&f, e, "1"));
	const struct ir_term *sigma = p3(&f, f.maps.proof_extend, first, gax, universe(&f, e, "0"));
	struct ir_sequent result = check(&f, substitute(&f, vx, sigma), 1);
	assert(result.kind == IR_VALUE && result.context == f.verifier.empty_context && result.subject == ir_universe(&f.pi, "0") && result.classifier == ir_universe(&f.pi, "1"));
	const struct ir_term *identity = p1(&f, f.maps.proof_identity, gax);
	assert(check(&f, substitute(&f, vx, identity), 1).subject == x);
	/* An explicitly chosen formal renaming aligns telescope positions while
	 * leaving free semantic declarations untouched. Composition is reindexing. */
	const struct ir_term *renaming = p1(&f, f.maps.proof_identity, gby);
	assert(check(&f, substitute(&f, vx, renaming), 1).subject == y);
	const struct ir_term *second_first = p3(&f, f.maps.proof_extend, empty, gb, universe(&f, e, "1"));
	const struct ir_term *tau = p3(&f, f.maps.proof_extend, second_first, gby, universe(&f, e, "0"));
	const struct ir_term *composition = substitute(&f, renaming, tau);
	assert(check(&f, substitute(&f, vx, composition), 1).subject == ir_universe(&f.pi, "0"));
	assert(check(&f, substitute(&f, substitute(&f, vx, renaming), tau), 1).subject == result.subject);
	const struct ir_term *family = p1(&f, f.hott_rules.diagonal, p1(&f, f.pi_rules.value_type, variable(&f, gax, a)));
	const struct ir_term *partial = p2(&f, f.hott_rules.apply_left, family, vx);
	assert(check(&f, substitute(&f, partial, sigma), 1).kind == IR_LOCAL);
	check(&f, p2(&f, f.hott_rules.apply_right, substitute(&f, partial, sigma), universe(&f, e, "0")), 1);
	const struct ir_term *refl = p2(&f, f.hott_rules.reflexivity, p1(&f, f.pi_rules.value_type, variable(&f, gax, a)), vx);
	assert(check(&f, substitute(&f, refl, sigma), 1).subject == ir_hott_act(&f.hott, ir_universe(&f.pi, "0")));
	const struct ir_term *return_value = p1(&f, f.cbpv_rules.return_, vx);
	assert(check(&f, substitute(&f, return_value, sigma), 1).kind == IR_COMPUTATION);
	check(&f, p3(&f, f.maps.proof_extend, first, gax, p1(&f, f.cbpv_rules.return_, universe(&f, e, "0"))), 0);
	check(&f, p3(&f, f.maps.proof_extend, first, gax, universe(&f, e, "1")), 0);
	check(&f, substitute(&f, vx, first), 0);
	check(&f, substitute(&f, e, empty), 0);
	struct ir_sequent displayed_map = check(&f, sigma, 1);
	check(&f, substitute(&f, vx, ir_sequent_term(&f.verifier, &displayed_map)), 0);

	/* Capture avoidance remains Core substitution, including Pi annotations. */
	const struct ir_term *w = binder(&f);
	const struct ir_term *gw = p3(&f, f.verifier.proof_context_extend, gax, p1(&f, f.pi_rules.value_type, variable(&f, gax, a)), w);
	const struct ir_term *lambda = p3(&f, f.pi_rules.lambda, p1(&f, f.pi_rules.value_type, variable(&f, gax, a)),
		p1(&f, f.cbpv_rules.return_, variable(&f, gw, x)), w);
	const struct ir_term *gaw = p3(&f, f.verifier.proof_context_extend, ga, atype, w);
	const struct ir_term *map0 = p1(&f, f.maps.proof_empty, gaw);
	const struct ir_term *map_a = p3(&f, f.maps.proof_extend, map0, ga, variable(&f, gaw, a));
	const struct ir_term *capture = p3(&f, f.maps.proof_extend, map_a, gax, variable(&f, gaw, w));
	result = check(&f, substitute(&f, lambda, capture), 1);
	const struct ir_object *fresh; const struct ir_term *domain, *body;
	assert(ir_typed_lambda_view(&f.pi, result.subject, &domain, &fresh, &body));
	assert(fresh != w->as.reference && domain == a && ir_free_occurs(body, w->as.reference) == 1);

	/* Same-shaped nominal type constants never become a context renaming. */
	const struct ir_term *n0 = p2(&f, f.proof_nominal, e, f.nominals[0]), *n1 = p2(&f, f.proof_nominal, e, f.nominals[1]);
	const struct ir_term *nctx0 = p3(&f, f.verifier.proof_context_extend, e, n0, x), *nctx1 = p3(&f, f.verifier.proof_context_extend, e, n1, y);
	check(&f, substitute(&f, variable(&f, nctx0, x), p1(&f, f.maps.proof_identity, nctx1)), 0);
	check(&f, p3(&f, f.maps.proof_extend, p1(&f, f.maps.proof_empty, nctx1), nctx0, variable(&f, nctx1, y)), 0);
	const struct ir_term *closed = substitute(&f, refl, sigma);
	char *saved = save(&f, closed), *map_saved = save(&f, composition);
	destroy(&f); init(&f);
	struct ir_module loaded; ir_module_init(&loaded, &f.pi); struct ir_diagnostic diagnostic;
	assert(ir_module_read(&loaded, saved, strlen(saved), 0, NULL, &diagnostic));
	assert(check(&f, ir_module_export(&loaded, "main", 4), 1).context == f.verifier.empty_context);
	assert(ir_module_read(&loaded, map_saved, strlen(map_saved), 0, NULL, &diagnostic));
	result = check(&f, ir_module_export(&loaded, "main", 4), 1);
	assert(ir_context_map_view(&f.maps, &result, NULL));
	free(saved); free(map_saved); ir_module_destroy(&loaded); destroy(&f);
	puts("context-map: dependent values, formal renaming/composition, HOTT/local reindexing, capture avoidance, nominal/phase rejection and fresh-graph certificates passed");
	return 0;
}
