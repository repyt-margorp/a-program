#include "verify.h"
#include "pi_verify.h"
#include "cbpv_verify.h"
#include "hott_verify.h"
#include "context_map.h"
#include "module.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

struct fixture {
	struct ir_graph *graph;
	struct ir_language language;
	struct ir_pi pi;
	struct ir_cbpv cbpv;
	struct ir_verifier verifier;
	struct ir_conversion conversion;
	struct ir_pi_verifier pi_rules;
	struct ir_cbpv_verifier cbpv_rules;
	struct ir_hott hott;
	struct ir_hott_verifier hott_rules;
	struct ir_context_maps maps;
};

static const char program_owner, other_owner;
struct program_state {
	enum ir_judgement kind;
	int pending;
	const struct ir_term *context, *classifier;
};
static int program(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)arguments;
	const struct program_state *program = state;
	struct ir_sequent result = premises[0];
	result.kind = program->kind;
	if (program->context) result.context = program->context;
	if (program->classifier) result.classifier = program->classifier;
	if (program->pending) {
		conclusion->computation = ir_sequent_term(verifier, &result);
		return conclusion->computation ? 2 : -1;
	}
	conclusion->sequent = result; return 1;
}

static void init(struct fixture *f)
{
	*f = (struct fixture){.graph = ir_graph_create()}; assert(f->graph);
	ir_language_init(&f->language, f->graph);
	assert(ir_pi_init(&f->pi, &f->language) && ir_cbpv_init(&f->cbpv, &f->language));
	assert(ir_verifier_init(&f->verifier, &f->language));
	assert(ir_conversion_init(&f->conversion, &f->verifier, 2,
		(const struct ir_rule []){ir_pi_rule(&f->pi), ir_cbpv_rule(&f->cbpv)}));
	assert(ir_pi_verifier_init(&f->pi_rules, &f->verifier, &f->pi, &f->conversion));
	assert(ir_cbpv_verifier_init(&f->cbpv_rules, &f->verifier, &f->cbpv, &f->pi, &f->conversion));
	assert(ir_hott_init(&f->hott, &f->language));
	assert(ir_hott_verifier_init(&f->hott_rules, &f->verifier, &f->hott, &f->pi, &f->cbpv_rules, &f->conversion));
	assert(ir_context_maps_init(&f->maps, &f->verifier, &f->conversion));
}

static void destroy(struct fixture *f)
{
	assert(ir_conversion_destroy(&f->conversion)); assert(ir_verifier_destroy(&f->verifier));
	ir_hott_destroy(&f->hott); ir_language_destroy(&f->language); ir_graph_destroy(f->graph);
}

static const struct ir_term *p1(struct fixture *f, const struct ir_term *op, const struct ir_term *a)
{
	return ir_proof(&f->verifier, op, 1, &a);
}

static const struct ir_term *p2(struct fixture *f, const struct ir_term *op, const struct ir_term *a, const struct ir_term *b)
{
	return ir_proof(&f->verifier, op, 2, (const struct ir_term *[]){a, b});
}

static const struct ir_term *p3(struct fixture *f, const struct ir_term *op, const struct ir_term *a,
	const struct ir_term *b, const struct ir_term *c)
{
	return ir_proof(&f->verifier, op, 3, (const struct ir_term *[]){a, b, c});
}

static struct ir_sequent check(struct fixture *f, const struct ir_term *certificate, int valid)
{
	assert(certificate);
	struct ir_verification *verification = ir_verification_start(&f->verifier, certificate); assert(verification);
	struct ir_sequent result = {0};
	assert(!ir_verification_result(verification, &result));
	const struct ir_term *start = ir_verification_residual(verification);
	assert(ir_verification_advance(verification, 0) == IR_COMPUTE_PENDING && ir_verification_residual(verification) == start);
	assert(!ir_verifier_destroy(&f->verifier));
	struct ir_pi_verifier trial;
	assert(!ir_pi_verifier_init(&trial, &f->verifier, &f->pi, &f->conversion));
	enum ir_compute_status status = ir_verification_advance(verification, 10000);
	assert(status == (valid ? IR_COMPUTE_DONE : IR_COMPUTE_ERROR));
	assert(ir_verification_result(verification, &result) == valid);
	ir_verification_destroy(verification);
	return result;
}

static const struct ir_term *universe(struct fixture *f, const struct ir_term *context, const char *level)
{
	return p2(f, f->pi_rules.universe, context, ir_universe(&f->pi, level));
}

static const struct ir_term *f_type(struct fixture *f, const struct ir_term *value_type, const struct ir_term *grade)
{
	return p3(f, f->cbpv_rules.f, value_type, grade, f->cbpv.empty_effects);
}

static const struct ir_term *claim(struct fixture *f, const struct ir_term *certificate, const struct ir_sequent *sequent)
{
	return ir_proof(&f->verifier, f->verifier.proof_claim, 5,
		(const struct ir_term *[]){certificate, f->verifier.sorts[sequent->kind], sequent->context, sequent->subject, sequent->classifier});
}

static char *save(struct fixture *f, const struct ir_term *certificate)
{
	struct ir_module module; ir_module_init(&module, &f->pi);
	module.statements = malloc(sizeof(*module.statements)); assert(module.statements);
	module.count = module.capacity = 1;
	module.statements[0] = (struct ir_statement){IR_DEFINITION, "main", certificate, NULL};
	FILE *file = tmpfile(); struct ir_diagnostic diagnostic;
	assert(file && ir_module_write(file, &module, &diagnostic));
	long size = ftell(file); assert(size > 0 && !fseek(file, 0, SEEK_SET));
	char *text = malloc((size_t)size + 1); assert(text && fread(text, 1, (size_t)size, file) == (size_t)size);
	text[size] = 0; assert(!fclose(file)); ir_module_destroy(&module); return text;
}

int main(void)
{
	struct fixture f; init(&f);
	const struct ir_term *empty = f.verifier.proof_empty_context;
	const struct ir_term *u0 = ir_universe(&f.pi, "0"), *u1 = ir_universe(&f.pi, "1");
	const struct ir_term *proof_u0 = universe(&f, empty, "0"), *proof_u1 = universe(&f, empty, "1");
	struct ir_sequent result = check(&f, proof_u0, 1);
	assert(result.kind == IR_VALUE_TYPE && result.subject == u0 && result.classifier == u1);
	struct ir_sequent false_claim = result; false_claim.classifier = u0;
	check(&f, claim(&f, proof_u0, &false_claim), 0);
	check(&f, claim(&f, proof_u0, &result), 1);
	check(&f, universe(&f, empty, "18446744073709551615"), 1);
	/* A displayed conclusion or private progress node is never a certificate. */
	const struct ir_term *displayed = ir_sequent_term(&f.verifier, &false_claim);
	check(&f, displayed, 0);
	check(&f, p1(&f, f.cbpv_rules.return_, displayed), 0);
	const struct ir_term *fake_progress = ir_application(f.graph, f.verifier.rule, displayed);
	check(&f, fake_progress, 0);
	const struct ir_term *fake_memo = ir_application(f.graph,
		ir_application(f.graph, ir_application(f.graph, f.verifier.premise, f.verifier.empty_results), proof_u0), displayed);
	fake_progress = ir_application(f.graph, ir_application(f.graph,
		ir_application(f.graph, f.verifier.rule, f.verifier.empty_work), fake_memo), proof_u0);
	struct ir_rule raw_rule = ir_verifier_rule(&f.verifier);
	struct ir_compute raw;
	ir_compute_init(&raw, f.graph, &raw_rule, 1, fake_progress, IR_WEAK_HEAD);
	assert(ir_compute_advance(&raw, 5) == IR_COMPUTE_DONE && raw.term == displayed);
	check(&f, fake_progress, 0);
	check(&f, raw.term, 0);
	check(&f, p2(&f, f.verifier.proof_require, claim(&f, proof_u0, &false_claim), proof_u0), 0);

	const struct ir_object *x = ir_object_create(f.graph, IR_BINDER, NULL, NULL);
	const struct ir_object *foreign = ir_object_create(f.graph, IR_BINDER, NULL, NULL);
	const struct ir_term *vx = ir_reference(f.graph, x), *vf = ir_reference(f.graph, foreign);
	const struct ir_term *context_x = p3(&f, f.verifier.proof_context_extend, empty, proof_u1, vx);
	const struct ir_term *variable_x = p2(&f, f.verifier.proof_variable, context_x, vx);
	check(&f, p2(&f, f.verifier.proof_variable, context_x, vf), 0);
	check(&f, p3(&f, f.verifier.proof_context_extend, context_x, universe(&f, context_x, "0"), vx), 0);
	const struct ir_term *returned_x = p1(&f, f.cbpv_rules.return_, variable_x);
	const struct ir_term *identity = p3(&f, f.pi_rules.lambda, proof_u1, returned_x, vx);
	result = check(&f, identity, 1);
	assert(result.kind == IR_COMPUTATION);
	const struct ir_term *domain, *body; const struct ir_object *binder;
	assert(ir_pi_view(&f.pi, result.classifier, &domain, &binder, &body) && domain == u1 && binder == x);
	const struct ir_term *parts[3]; assert(ir_cbpv_view(&f.cbpv, IR_CBPV_F, body, parts) && parts[2] == u1);
	check(&f, p3(&f, f.pi_rules.lambda, proof_u1, variable_x, vx), 0);
	check(&f, p3(&f, f.pi_rules.pi_type, proof_u1, universe(&f, context_x, "0"), vx), 0);
	check(&f, p3(&f, f.pi_rules.pi_type, proof_u1, f_type(&f, universe(&f, context_x, "0"), f.cbpv.total), vx), 1);
	check(&f, p2(&f, f.pi_rules.application, identity, proof_u1), 0);
	check(&f, p2(&f, f.pi_rules.application, identity, variable_x), 0);
	const struct ir_term *application = p2(&f, f.pi_rules.application, identity, proof_u0);
	const struct ir_term *extracted = p1(&f, f.cbpv_rules.extract, application);
	result = check(&f, extracted, 1);
	assert(result.kind == IR_VALUE && result.classifier == u1);
	struct ir_rule compute_rules[] = {ir_pi_rule(&f.pi), ir_cbpv_rule(&f.cbpv)};
	struct ir_compute computation;
	ir_compute_init(&computation, f.graph, compute_rules, 2, result.subject, IR_NORMAL_FORM);
	assert(ir_compute_advance(&computation, 20) == IR_COMPUTE_DONE && computation.term == u0);
	const struct ir_term *quoted = p1(&f, f.cbpv_rules.thunk, application);
	check(&f, p1(&f, f.cbpv_rules.force, quoted), 1);
	check(&f, p1(&f, f.cbpv_rules.force, proof_u0), 0);
	const struct ir_term *bind = p2(&f, f.cbpv_rules.bind, p1(&f, f.cbpv_rules.return_, proof_u0), identity);
	check(&f, bind, 1);

	/* Empty effects alone do not authorize value extraction from a neutral. */
	const struct ir_object *t = ir_object_create(f.graph, IR_BINDER, NULL, NULL);
	const struct ir_term *vt = ir_reference(f.graph, t);
	for (size_t total = 0; total < 2; ++total) {
		const struct ir_term *ft = f_type(&f, proof_u1, total ? f.cbpv.total : f.cbpv.unspecified);
		const struct ir_term *ut = p1(&f, f.cbpv_rules.u, ft);
		const struct ir_term *context = p3(&f, f.verifier.proof_context_extend, empty, ut, vt);
		const struct ir_term *value = p2(&f, f.verifier.proof_variable, context, vt);
		const struct ir_term *forced = p1(&f, f.cbpv_rules.force, value);
		check(&f, p1(&f, f.cbpv_rules.extract, forced), (int)total);
		const struct ir_term *continued = p2(&f, f.cbpv_rules.bind, forced,
			p2(&f, f.verifier.proof_weaken, identity, context));
		const struct ir_term *observed = p1(&f, f.cbpv_rules.extract, continued);
		check(&f, observed, (int)total);
		if (total) {
			struct ir_sequent reduced = check(&f, p1(&f, f.conversion.proof_reduce, observed), 1);
			struct ir_sequent original = check(&f, p1(&f, f.cbpv_rules.extract, forced), 1);
			assert(reduced.subject == original.subject && reduced.classifier == original.classifier &&
				ir_same_context(&reduced, &original));
		}
	}

	/* The existing dependent identity uses computational Pi at both binders. */
	const struct ir_object *a = ir_object_create(f.graph, IR_BINDER, NULL, NULL);
	const struct ir_term *va = ir_reference(f.graph, a);
	const struct ir_term *context_a = p3(&f, f.verifier.proof_context_extend, empty, proof_u0, va);
	const struct ir_term *type_a = p1(&f, f.pi_rules.value_type, p2(&f, f.verifier.proof_variable, context_a, va));
	const struct ir_term *context_ax = p3(&f, f.verifier.proof_context_extend, context_a, type_a, vx);
	const struct ir_term *body_ax = p1(&f, f.cbpv_rules.return_, p2(&f, f.verifier.proof_variable, context_ax, vx));
	const struct ir_term *inner = p3(&f, f.pi_rules.lambda, type_a, body_ax, vx);
	const struct ir_term *dependent = p3(&f, f.pi_rules.lambda, proof_u0, inner, va);
	result = check(&f, dependent, 1);
	assert(ir_pi_view(&f.pi, result.classifier, NULL, NULL, &body) && ir_pi_view(&f.pi, body, &domain, NULL, NULL) && domain == va);
	const struct ir_term *context_a1 = p3(&f, f.verifier.proof_context_extend, empty, proof_u1, va);
	const struct ir_term *type_a1 = p1(&f, f.pi_rules.value_type, p2(&f, f.verifier.proof_variable, context_a1, va));
	const struct ir_term *context_a1x = p3(&f, f.verifier.proof_context_extend, context_a1, type_a1, vx);
	const struct ir_term *returned_a1x = p1(&f, f.cbpv_rules.return_, p2(&f, f.verifier.proof_variable, context_a1x, vx));
	const struct ir_term *family = p3(&f, f.pi_rules.lambda, proof_u1,
		p3(&f, f.pi_rules.lambda, type_a1, returned_a1x, vx), va);
	const struct ir_term *dependent_bind = p2(&f, f.cbpv_rules.bind,
		p1(&f, f.cbpv_rules.return_, proof_u0), family);
	result = check(&f, p1(&f, f.conversion.proof_normalize, dependent_bind), 1);
	assert(ir_pi_view(&f.pi, result.classifier, &domain, NULL, NULL) && domain == u0 &&
		ir_free_occurs(result.classifier, a) == 0);
	check(&f, p2(&f, f.cbpv_rules.bind, p1(&f, f.cbpv_rules.return_, proof_u1), family), 0);
	check(&f, p1(&f, f.cbpv_rules.extract, dependent_bind), 0);
	/* Observing a neutral bind retains its dependent quoted-function type. */
	const struct ir_term *quoted_family = p3(&f, f.pi_rules.lambda, proof_u1,
		p1(&f, f.cbpv_rules.return_, p1(&f, f.cbpv_rules.thunk,
			p3(&f, f.pi_rules.lambda, type_a1, returned_a1x, vx))), va);
	const struct ir_term *total_type = f_type(&f, proof_u1, f.cbpv.total);
	const struct ir_term *neutral_context = p3(&f, f.verifier.proof_context_extend, empty,
		p1(&f, f.cbpv_rules.u, total_type), vt);
	const struct ir_term *neutral_force = p1(&f, f.cbpv_rules.force,
		p2(&f, f.verifier.proof_variable, neutral_context, vt));
	const struct ir_term *continuation = p2(&f, f.verifier.proof_weaken, quoted_family, neutral_context);
	const struct ir_term *bound_result = p1(&f, f.conversion.proof_reduce, p1(&f, f.cbpv_rules.extract,
		p2(&f, f.cbpv_rules.bind, neutral_force, continuation)));
	const struct ir_term *direct_result = p1(&f, f.conversion.proof_reduce, p1(&f, f.cbpv_rules.extract,
		p2(&f, f.pi_rules.application, continuation, p1(&f, f.cbpv_rules.extract, neutral_force))));
	struct ir_sequent bound_observation = check(&f, bound_result, 1), direct_observation = check(&f, direct_result, 1);
	assert(ir_alpha_equal(bound_observation.subject, direct_observation.subject) == 1 &&
		ir_alpha_equal(bound_observation.classifier, direct_observation.classifier) == 1 &&
		ir_same_context(&bound_observation, &direct_observation));
	result = check(&f, p2(&f, f.pi_rules.application, family, proof_u0), 1);
	assert(ir_pi_view(&f.pi, result.classifier, &domain, NULL, NULL) && domain == u0);
	assert(ir_free_occurs(result.classifier, a) == 0);

	/* Shared context premises must remain a DAG, not exponential unfolding. */
	const struct ir_term *deep_context = empty;
	const struct ir_object *first = NULL;
	for (size_t i = 0; i < 64; ++i) {
		const struct ir_object *next = ir_object_create(f.graph, IR_BINDER, NULL, NULL);
		if (!first) first = next;
		deep_context = p3(&f, f.verifier.proof_context_extend, deep_context,
			universe(&f, deep_context, "0"), ir_reference(f.graph, next));
	}
	const struct ir_term *deep = p2(&f, f.verifier.proof_variable, deep_context, ir_reference(f.graph, first));
	struct ir_verification *verification = ir_verification_start(&f.verifier, deep); assert(verification);
	assert(ir_verification_advance(verification, 300) == IR_COMPUTE_DONE && ir_verification_steps(verification) < 200);
	assert(ir_verification_result(verification, &result) && result.subject == ir_reference(f.graph, first));
	ir_verification_destroy(verification);
	struct ir_term cycle = {.kind = IR_APPLICATION};
	cycle.as.application.function = f.cbpv_rules.return_; cycle.as.application.argument = &cycle;
	check(&f, &cycle, 0);

	/* Certificate-producing programs commit DATA only. Even an unused
	 * program premise makes a native derivation dependent on that program. */
	const char *program_names[] = {"program_data_test_v1", "program_data_pending_v1", "program_bad_immediate_v1",
		"program_bad_pending_v1", "program_bad_local_v1", "program_bad_local_pending_v1", "program_bad_context_v1"};
	const struct ir_term *family_type = ir_application(f.graph, ir_application(f.graph,
		ir_application(f.graph, f.hott_rules.value_family, u0), u0), u1);
	struct program_state modes[] = {{IR_DATA, 0, NULL, family_type}, {IR_DATA, 1, NULL, family_type},
		{IR_VALUE_TYPE, 0, NULL, NULL}, {IR_VALUE_TYPE, 1, NULL, NULL}, {IR_LOCAL, 0, NULL, family_type},
		{IR_LOCAL, 1, NULL, family_type}, {IR_DATA, 0, check(&f, context_x, 1).subject, family_type}};
	for (size_t i = 0; i < sizeof(modes)/sizeof(*modes); ++i) {
		const struct ir_term *op = ir_language_intrinsic(&f.language, program_names[i], &program_owner);
		assert(op == ir_language_intrinsic(&f.language, program_names[i], &program_owner));
		assert(!ir_language_intrinsic(&f.language, program_names[i], &other_owner));
		assert(op && ir_verifier_program(&f.verifier, op, 1, 1, &modes[i], program));
		assert(!ir_verifier_program(&f.verifier, op, 1, 1, &modes[i], program));
		const struct ir_term *request = p1(&f, op, proof_u0);
		assert(ir_verifier_exportable(&f.verifier, proof_u0) == 1 && !ir_verifier_exportable(&f.verifier, request));
		struct ir_sequent data = check(&f, request, i < 2);
		if (i < 2) {
			assert(data.kind == IR_DATA && !ir_hott_family_view(&f.hott_rules, &data, NULL, NULL, NULL, NULL));
			check(&f, p1(&f, f.hott_rules.family_value, request), 0);
			check(&f, p1(&f, f.verifier.proof_context_of, request), 0);
			check(&f, p2(&f, f.verifier.proof_weaken, request, context_x), 0);
			check(&f, p2(&f, f.maps.proof_substitute, request, p1(&f, f.maps.proof_identity, empty)), 0);
			check(&f, p1(&f, f.conversion.proof_reduce, request), 0);
			assert(check(&f, p1(&f, f.conversion.proof_normalize, request), 1).kind == IR_DATA);
			check(&f, claim(&f, request, &data), 1);
			struct ir_sequent logical = data; logical.kind = IR_LOCAL;
			check(&f, claim(&f, request, &logical), 0);
			const struct ir_term *guarded = p2(&f, f.verifier.proof_require, request, proof_u0);
			assert(check(&f, guarded, 1).kind == IR_VALUE_TYPE && !ir_verifier_exportable(&f.verifier, guarded));
		}
	}
	char *text = save(&f, dependent);
	destroy(&f); init(&f);
	struct ir_module loaded; ir_module_init(&loaded, &f.pi); struct ir_diagnostic diagnostic;
	assert(ir_module_read(&loaded, text, strlen(text), 0, NULL, &diagnostic));
	check(&f, ir_module_export(&loaded, "main", 4), 1);
	free(text); ir_module_destroy(&loaded); destroy(&f);
	puts("verify: shared-IR certificate DAG, local Pi/CBPV rules, dependent identity, false/forged claims, grades and fresh-graph revalidation passed");
	return 0;
}
