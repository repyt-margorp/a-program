#include "pi_verify.h"
#include "cbpv_verify.h"
#include "module.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

static const char blocked_owner, host_owner;

static int blocked(void *state, struct ir_graph *graph, const struct ir_term *term, struct ir_reduction *out)
{
	(void)state; (void)graph; (void)term; (void)out; return 3;
}

static int host(void *state, struct ir_graph *graph, const struct ir_term *term, struct ir_reduction *out)
{
	(void)graph; (void)term; ++*(int *)state; out->term = NULL; return -1;
}

struct fixture {
	struct ir_graph *graph;
	struct ir_language language;
	struct ir_pi pi;
	struct ir_cbpv cbpv;
	struct ir_verifier verifier;
	struct ir_conversion conversion;
	struct ir_pi_verifier pi_rules;
	struct ir_cbpv_verifier cbpv_rules;
};

static void init(struct fixture *f)
{
	*f = (struct fixture){.graph = ir_graph_create()}; assert(f->graph);
	ir_language_init(&f->language, f->graph);
	assert(ir_pi_init(&f->pi, &f->language) && ir_cbpv_init(&f->cbpv, &f->language));
	assert(ir_verifier_init(&f->verifier, &f->language));
	assert(ir_conversion_init(&f->conversion, &f->verifier, 3,
		(const struct ir_rule []){ir_pi_rule(&f->pi), ir_cbpv_rule(&f->cbpv), {&blocked_owner, NULL, blocked}}));
	assert(ir_pi_verifier_init(&f->pi_rules, &f->verifier, &f->pi, &f->conversion));
	assert(ir_cbpv_verifier_init(&f->cbpv_rules, &f->verifier, &f->cbpv, &f->pi, &f->conversion));
}

static void destroy(struct fixture *f)
{
	assert(ir_conversion_destroy(&f->conversion) && ir_verifier_destroy(&f->verifier));
	ir_language_destroy(&f->language); ir_graph_destroy(f->graph);
}

static const struct ir_term *p1(struct fixture *f, const struct ir_term *operation, const struct ir_term *a)
{
	return ir_proof(&f->verifier, operation, 1, &a);
}

static const struct ir_term *p2(struct fixture *f, const struct ir_term *operation, const struct ir_term *a, const struct ir_term *b)
{
	return ir_proof(&f->verifier, operation, 2, (const struct ir_term *[]){a, b});
}

static const struct ir_term *p3(struct fixture *f, const struct ir_term *operation, const struct ir_term *a,
	const struct ir_term *b, const struct ir_term *c)
{
	return ir_proof(&f->verifier, operation, 3, (const struct ir_term *[]){a, b, c});
}

static const struct ir_term *universe(struct fixture *f, const struct ir_term *context, const char *level)
{
	return p2(f, f->pi_rules.universe, context, ir_universe(&f->pi, level));
}

static struct ir_sequent check(struct fixture *f, const struct ir_term *certificate, int valid)
{
	struct ir_verification *verification = ir_verification_start(&f->verifier, certificate); assert(verification);
	struct ir_sequent result = {0};
	assert(ir_verification_advance(verification, 10000) == (valid ? IR_COMPUTE_DONE : IR_COMPUTE_ERROR));
	assert(ir_verification_result(verification, &result) == valid);
	ir_verification_destroy(verification); return result;
}

static char *save(struct fixture *f, const struct ir_term *term)
{
	struct ir_module module; ir_module_init(&module, &f->pi); module.artifact = 1;
	module.statements = malloc(sizeof(*module.statements)); assert(module.statements);
	module.count = module.capacity = 1; module.statements[0] = (struct ir_statement){IR_DEFINITION, "main", term, NULL};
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
	const struct ir_object *a = ir_object_create(f.graph, IR_BINDER, NULL, NULL);
	const struct ir_term *ar = ir_reference(f.graph, a);
	const struct ir_term *ga = p3(&f, f.verifier.proof_context_extend, e, u1, ar);
	const struct ir_term *va = p2(&f, f.verifier.proof_variable, ga, ar);
	const struct ir_term *id = p3(&f, f.pi_rules.lambda, u1, p1(&f, f.cbpv_rules.return_, va), ar);
	const struct ir_term *applied = p2(&f, f.pi_rules.application, id, u0);
	const struct ir_term *type = p1(&f, f.pi_rules.value_type, p1(&f, f.cbpv_rules.extract, applied));
	struct ir_sequent formed = check(&f, type, 1);
	assert(formed.kind == IR_VALUE_TYPE && ir_alpha_equal(formed.subject, ir_universe(&f.pi, "0")) == 0);
	assert(check(&f, p1(&f, f.conversion.proof_normalize, type), 1).subject == ir_universe(&f.pi, "0"));
	const struct ir_object *x = ir_object_create(f.graph, IR_BINDER, NULL, NULL);
	const struct ir_term *xr = ir_reference(f.graph, x);
	const struct ir_term *gx = p3(&f, f.verifier.proof_context_extend, e, u0, xr);
	const struct ir_term *vx = p2(&f, f.verifier.proof_variable, gx, xr);
	const struct ir_term *target = p2(&f, f.verifier.proof_weaken, type, gx);
	const struct ir_term *converted = p2(&f, f.conversion.proof_convert, vx, target);
	struct ir_sequent value = check(&f, converted, 1);
	assert(value.kind == IR_VALUE && value.subject == xr && value.classifier == formed.subject);
	assert(check(&f, p1(&f, f.conversion.proof_normalize, converted), 1).classifier == ir_universe(&f.pi, "0"));
	check(&f, p2(&f, f.conversion.proof_convert, vx, type), 0);
	check(&f, p2(&f, f.conversion.proof_convert, vx, universe(&f, gx, "1")), 0);
	check(&f, p2(&f, f.conversion.proof_convert, vx, p1(&f, f.cbpv_rules.return_, vx)), 0);
	check(&f, p2(&f, f.conversion.proof_convert, vx, ir_sequent_term(&f.verifier, &formed)), 0);
	const struct ir_term *partial = p3(&f, f.cbpv_rules.f, u1, f.cbpv.unspecified, f.cbpv.empty_effects);
	check(&f, p2(&f, f.conversion.proof_convert, p1(&f, f.cbpv_rules.return_, u0), partial), 0);

	/* Application and BIND compare independently derived domains by the same
	 * fixed conversion, without normalizing runtime program subjects. */
	const struct ir_object *y = ir_object_create(f.graph, IR_BINDER, NULL, NULL);
	const struct ir_term *yr = ir_reference(f.graph, y);
	const struct ir_term *gy = p3(&f, f.verifier.proof_context_extend, e, type, yr);
	const struct ir_term *vy = p2(&f, f.verifier.proof_variable, gy, yr);
	const struct ir_term *function = p3(&f, f.pi_rules.lambda, type, p1(&f, f.cbpv_rules.return_, vy), yr);
	function = p2(&f, f.verifier.proof_weaken, function, gx);
	check(&f, p2(&f, f.pi_rules.application, function, vx), 1);
	check(&f, p2(&f, f.cbpv_rules.bind, p1(&f, f.cbpv_rules.return_, vx), function), 1);

	/* Pending work is explicit, registry changes are forbidden, and a fresh
	 * handle never accepts a saved normal-form flag or commit continuation. */
	struct ir_verification *verification = ir_verification_start(&f.verifier, converted); assert(verification);
	assert(!ir_verifier_compute(&f.verifier, (struct ir_rule){&host_owner, NULL, host}));
	assert(!ir_conversion_destroy(&f.conversion));
	assert(!ir_conversion_init(&f.conversion, &f.verifier, 0, NULL));
	const struct ir_term *start = ir_verification_residual(verification);
	assert(ir_verification_advance(verification, 0) == IR_COMPUTE_PENDING && ir_verification_residual(verification) == start);
	const struct ir_term *pending = NULL;
	while (ir_verification_advance(verification, 1) == IR_COMPUTE_PENDING) {
		const struct ir_term *head;
		if (ir_spine(ir_verification_residual(verification), 5, &head, NULL) && head == f.verifier.commit) {
			pending = ir_verification_residual(verification); break;
		}
	}
	assert(pending && !ir_verification_result(verification, NULL));
	check(&f, pending, 0);
	assert(ir_verification_advance(verification, 10000) == IR_COMPUTE_DONE);
	assert(ir_verification_result(verification, &value) && value.subject == xr);
	ir_verification_destroy(verification);

	struct ir_rule rule = ir_conversion_rule(&f.conversion);
	struct ir_compute whole, split;
	const struct ir_term *request = ir_conversion_request(&f.conversion, formed.subject);
	ir_compute_init(&whole, f.graph, &rule, 1, request, IR_WEAK_HEAD);
	assert(ir_compute_advance(&whole, 100) == IR_COMPUTE_DONE);
	const struct ir_term *normal;
	assert(ir_conversion_normal(&f.conversion, whole.term, &normal) && normal == ir_universe(&f.pi, "0"));
	check(&f, whole.term, 0);
	ir_compute_init(&split, f.graph, &rule, 1, request, IR_WEAK_HEAD);
	assert(ir_compute_advance(&split, 0) == IR_COMPUTE_PENDING && split.term == request);
	assert(ir_compute_advance(&split, 2) == IR_COMPUTE_PENDING);
	char *residual = save(&f, split.term), *certificate = save(&f, converted);
	uint64_t remaining = whole.steps - split.steps;
	assert(ir_compute_advance(&split, 100) == IR_COMPUTE_DONE && split.term == whole.term && split.steps == whole.steps);

	const struct ir_term *self = ir_lambda(f.graph, x, ir_application(f.graph, xr, xr));
	const struct ir_term *omega = ir_application(f.graph, self, self);
	ir_compute_init(&split, f.graph, &rule, 1, ir_conversion_request(&f.conversion, omega), IR_WEAK_HEAD);
	assert(ir_compute_advance(&split, 9) == IR_COMPUTE_PENDING && split.steps == 9);
	const struct ir_object *blocked_object = ir_object_create(f.graph, IR_SEMANTIC, &blocked_owner, NULL);
	ir_compute_init(&split, f.graph, &rule, 1, ir_conversion_request(&f.conversion, ir_reference(f.graph, blocked_object)), IR_WEAK_HEAD);
	assert(ir_compute_advance(&split, 9) == IR_COMPUTE_BLOCKED && split.steps == 0);

	const struct ir_object *first = ir_object_create(f.graph, IR_SEMANTIC, &host_owner, NULL);
	const struct ir_object *second = ir_object_create(f.graph, IR_SEMANTIC, &host_owner, NULL);
	int host_calls = 0; struct ir_rule host_rule = {&host_owner, &host_calls, host};
	const struct ir_term *host_term = ir_reference(f.graph, first);
	ir_compute_init(&split, f.graph, &rule, 1, ir_conversion_request(&f.conversion, host_term), IR_WEAK_HEAD);
	assert(ir_compute_advance(&split, 9) == IR_COMPUTE_DONE && host_calls == 0);
	assert(ir_conversion_normal(&f.conversion, split.term, &normal) && normal == host_term);
	const struct ir_term *different = ir_conversion_equal(&f.conversion, &formed, host_term, ir_reference(f.graph, second));
	ir_compute_init(&split, f.graph, &rule, 1, different, IR_WEAK_HEAD);
	assert(ir_compute_advance(&split, 9) == IR_COMPUTE_ERROR && host_calls == 0);
	ir_compute_init(&split, f.graph, &host_rule, 1, host_term, IR_WEAK_HEAD);
	assert(ir_compute_advance(&split, 1) == IR_COMPUTE_ERROR && host_calls == 1);
	destroy(&f); init(&f); rule = ir_conversion_rule(&f.conversion);
	struct ir_module loaded; ir_module_init(&loaded, &f.pi); struct ir_diagnostic diagnostic;
	assert(ir_module_read(&loaded, residual, strlen(residual), 0, NULL, &diagnostic));
	ir_compute_init(&split, f.graph, &rule, 1, ir_module_export(&loaded, "main", 4), IR_WEAK_HEAD);
	assert(ir_compute_advance(&split, 100) == IR_COMPUTE_DONE && split.steps == remaining);
	assert(ir_conversion_normal(&f.conversion, split.term, &normal) && normal == ir_universe(&f.pi, "0"));
	assert(ir_module_read(&loaded, certificate, strlen(certificate), 0, NULL, &diagnostic));
	assert(check(&f, ir_module_export(&loaded, "main", 4), 1).kind == IR_VALUE);
	free(residual); free(certificate); ir_module_destroy(&loaded); destroy(&f);
	puts("conversion: typed conversion, application/BIND domains, pending certificates, zero/split/fresh-graph work, divergence, blocked work and nominal/host separation passed");
	return 0;
}
