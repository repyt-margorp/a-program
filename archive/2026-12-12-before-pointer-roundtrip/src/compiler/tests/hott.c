#include "hott.h"
#include "cbpv.h"
#include "module.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

static const char opaque_owner, extension_owner;
struct fixture {
	struct ir_graph *graph;
	struct ir_language language;
	struct ir_pi pi;
	struct ir_cbpv cbpv;
	struct ir_hott hott;
	struct ir_rule rules[3];
	const struct ir_term *v0, *v1, *p, *q;
};

static const struct ir_term *opaque(struct fixture *f, const char *name)
{
	const struct ir_object *object = ir_object_create(f->graph, IR_SEMANTIC, &opaque_owner, NULL);
	const struct ir_term *term = object ? ir_reference(f->graph, object) : NULL;
	assert(term && ir_language_register(&f->language, name, term));
	return term;
}

static void init(struct fixture *f)
{
	*f = (struct fixture){.graph = ir_graph_create()};
	assert(f->graph);
	ir_language_init(&f->language, f->graph);
	assert(ir_pi_init(&f->pi, &f->language) && ir_cbpv_init(&f->cbpv, &f->language));
	assert(ir_hott_init(&f->hott, &f->language) && ir_pi_actions(&f->pi, &f->hott) && ir_cbpv_actions(&f->cbpv, &f->hott));
	f->rules[0] = ir_hott_rule(&f->hott); f->rules[1] = ir_pi_rule(&f->pi); f->rules[2] = ir_cbpv_rule(&f->cbpv);
	f->v0 = opaque(f, "v0"); f->v1 = opaque(f, "v1"); f->p = opaque(f, "p"); f->q = opaque(f, "q");
}

static void destroy(struct fixture *f)
{
	ir_hott_destroy(&f->hott); ir_language_destroy(&f->language); ir_graph_destroy(f->graph);
}

static struct ir_compute run(struct fixture *f, const struct ir_term *term, enum ir_compute_mode mode, uint64_t budget)
{
	struct ir_compute work;
	ir_compute_init(&work, f->graph, f->rules, 3, term, mode);
	ir_compute_advance(&work, budget);
	return work;
}

static const struct ir_term *triple(struct fixture *f, const struct ir_term *function,
	const struct ir_term *left, const struct ir_term *right, const struct ir_term *witness)
{
	return ir_application(f->graph, ir_hott_instance(&f->hott, function, left, right), witness);
}

static const struct ir_term *unary(struct fixture *f, enum ir_cbpv_form form, const struct ir_term *term)
{
	return ir_cbpv_apply(&f->cbpv, form, 1, &term);
}

static int extension(void *state, const struct ir_action_scope *scope, const struct ir_term **result)
{
	const struct ir_term *operation = state, *head, *argument;
	if (scope->left || !ir_spine(scope->body, 1, &head, &argument) || head != operation) return 0;
	*result = ir_application(scope->hott->language->graph, operation, ir_hott_child(scope, argument));
	return *result ? 1 : -1;
}

static int observe_fault(void *state, const struct ir_action_scope *scope, const struct ir_term *operation, const struct ir_term **result)
{
	(void)state; (void)scope; (void)operation; (void)result; return -2;
}

static char *save(struct fixture *f, const struct ir_term *term)
{
	struct ir_module module;
	ir_module_init(&module, &f->pi);
	module.statements = malloc(sizeof(*module.statements)); assert(module.statements);
	module.count = module.capacity = 1;
	module.statements[0] = (struct ir_statement){IR_DEFINITION, "main", term, NULL};
	FILE *file = tmpfile(); struct ir_diagnostic diagnostic;
	assert(file && ir_module_write(file, &module, &diagnostic));
	long length = ftell(file); assert(length > 0 && !fseek(file, 0, SEEK_SET));
	char *text = malloc((size_t)length + 1); assert(text);
	assert(fread(text, 1, (size_t)length, file) == (size_t)length);
	text[length] = 0; assert(!fclose(file)); ir_module_destroy(&module);
	return text;
}

int main(void)
{
	struct fixture f; init(&f);
	assert(!ir_pi_actions(&f.pi, &f.hott));
	const struct ir_term *u0 = ir_universe(&f.pi, "0"), *u1 = ir_universe(&f.pi, "1");
	const struct ir_object *x = ir_object_create(f.graph, IR_BINDER, NULL, NULL);
	const struct ir_term *vx = ir_reference(f.graph, x), *id = ir_lambda(f.graph, x, vx);
	const struct ir_term *request = triple(&f, ir_hott_act(&f.hott, id), f.v0, f.v1, f.p);
	struct ir_compute work = run(&f, request, IR_WEAK_HEAD, 100);
	assert(work.status == IR_COMPUTE_DONE && work.term == f.p && work.steps == 5);
	work = run(&f, request, IR_WEAK_HEAD, 2);
	assert(work.status == IR_COMPUTE_PENDING && work.steps == 2);
	const struct ir_term *residual = work.term;
	ir_compute_advance(&work, 100); assert(work.status == IR_COMPUTE_DONE && work.steps == 5 && work.term == f.p);
	const struct ir_object *a = ir_object_create(f.graph, IR_BINDER, NULL, NULL);
	const struct ir_term *application = ir_lambda(f.graph, x, ir_lambda(f.graph, a,
		ir_application(f.graph, vx, ir_reference(f.graph, a))));
	const struct ir_term *two_env = ir_hott_boundary(&f.hott,
		ir_hott_boundary(&f.hott, f.hott.empty, f.v0, f.v1, f.p), f.v0, f.v1, f.q);
	work = run(&f, ir_hott_scoped(&f.hott, two_env, application), IR_NORMAL_FORM, 100);
	assert(work.status == IR_COMPUTE_DONE && work.term == triple(&f, f.p, f.v0, f.v1, f.q));
	const struct ir_term *single_env = ir_hott_boundary(&f.hott, f.hott.empty, f.v0, f.v1, f.p);
	const struct ir_term *inner_id = ir_lambda(f.graph, a, ir_reference(f.graph, a));
	work = run(&f, ir_hott_scoped(&f.hott, single_env,
		ir_lambda(f.graph, x, ir_application(f.graph, inner_id, vx))), IR_NORMAL_FORM, 100);
	assert(work.status == IR_COMPUTE_DONE && work.term == f.p);
	const struct ir_term *self = ir_lambda(f.graph, x, ir_application(f.graph, vx, vx));
	const struct ir_term *omega = ir_application(f.graph, self, self);
	work = run(&f, triple(&f, ir_hott_act(&f.hott, ir_lambda(f.graph, x, u0)), omega, omega, omega), IR_NORMAL_FORM, 20);
	assert(work.status == IR_COMPUTE_DONE && work.steps == 5 && work.term == ir_hott_act(&f.hott, u0));

	/* A domain can add its action law without a branch in Core or HOTT. */
	const struct ir_term *operation = ir_reference(f.graph, ir_object_create(f.graph, IR_SEMANTIC, &extension_owner, NULL));
	assert(ir_language_register(&f.language, "extension", operation));
	const struct ir_term *extension_source = ir_hott_scoped(&f.hott, single_env,
		ir_lambda(f.graph, x, ir_application(f.graph, operation, vx)));
	work = run(&f, extension_source, IR_NORMAL_FORM, 20);
	assert(work.status == IR_COMPUTE_DONE && !work.steps && work.term == extension_source);
	assert(ir_hott_owner(&f.hott, (struct ir_action_owner){.owner = &extension_owner, .state = (void *)operation, .act = extension, .observe = observe_fault}));
	work = run(&f, extension_source, IR_NORMAL_FORM, 20);
	assert(work.status == IR_COMPUTE_DONE && work.term == ir_application(f.graph, operation, f.p));
	const struct ir_term *faulting = unary(&f, IR_CBPV_FORCE, ir_hott_act(&f.hott, ir_application(f.graph, operation, vx)));
	work = run(&f, faulting, IR_WEAK_HEAD, 1);
	assert(work.status == IR_COMPUTE_FAULT && !work.steps && work.term == faulting);

	/* Seven scope entries test ordering independently of source reference use. */
	const struct ir_object *binders[7]; const struct ir_term *witnesses[7];
	const struct ir_term *environment = f.hott.empty;
	for (size_t i = 0; i < 7; ++i) {
		binders[i] = ir_object_create(f.graph, IR_BINDER, NULL, NULL);
		char name[16]; snprintf(name, sizeof(name), "w%zu", i); witnesses[i] = opaque(&f, name);
		environment = ir_hott_boundary(&f.hott, environment, f.v0, f.v1, witnesses[i]);
	}
	for (size_t i = 0; i < 7; ++i) {
		const struct ir_term *source = ir_reference(f.graph, binders[i]);
		for (size_t j = 7; j; --j) source = ir_lambda(f.graph, binders[j - 1], source);
		work = run(&f, ir_hott_scoped(&f.hott, environment, source), IR_WEAK_HEAD, 5);
		assert(work.status == IR_COMPUTE_DONE && work.term == witnesses[i]);
	}
	const struct ir_term *same_ends = ir_hott_boundary(&f.hott, f.hott.empty, f.v0, f.v0, f.q);
	work = run(&f, ir_hott_scoped(&f.hott, same_ends, id), IR_WEAK_HEAD, 5);
	assert(work.status == IR_COMPUTE_DONE && work.term == f.q);
	work = run(&f, ir_hott_field(&f.hott, IR_TRR, work.term, f.v0), IR_WEAK_HEAD, 5);
	assert(work.status == IR_COMPUTE_BLOCKED && !work.steps);
	const struct ir_term *unknown = ir_hott_act(&f.hott, ir_application(f.graph, f.p, f.v0));
	work = run(&f, unknown, IR_WEAK_HEAD, 5);
	assert(work.status == IR_COMPUTE_DONE && !work.steps && work.term == unknown);
	for (size_t i = 0; i < IR_HOTT_FIELD_COUNT; ++i) {
		work = run(&f, ir_hott_field(&f.hott, (enum ir_hott_field)i, ir_hott_act(&f.hott, u0), f.v0), IR_WEAK_HEAD, 5);
		assert(work.status == IR_COMPUTE_DONE && work.steps == 1);
		assert(work.term == (i < IR_LIFTR ? f.v0 : ir_hott_act(&f.hott, f.v0)));
	}

	/* Bare type actions retain the family; only explicit endpoints observe it. */
	const struct ir_term *ftype = ir_cbpv_apply(&f.cbpv, IR_CBPV_F, 3,
		(const struct ir_term *[]){f.cbpv.total, f.cbpv.empty_effects, u1});
	const struct ir_term *family = ir_hott_act(&f.hott, ftype);
	work = run(&f, family, IR_WEAK_HEAD, 5); assert(work.status == IR_COMPUTE_DONE && !work.steps && work.term == family);
	const struct ir_term *returned = unary(&f, IR_CBPV_RETURN, u0);
	const struct ir_term *delayed = ir_application(f.graph, id, returned);
	work = run(&f, ir_hott_instance(&f.hott, family, delayed, returned), IR_WEAK_HEAD, 10);
	assert(work.status == IR_COMPUTE_DONE && work.steps == 1);
	const struct ir_term *parts[3]; assert(ir_cbpv_view(&f.cbpv, IR_CBPV_F, work.term, parts));
	assert(parts[2] == ir_hott_instance(&f.hott, ir_hott_act(&f.hott, u1), unary(&f, IR_CBPV_EXTRACT, delayed), unary(&f, IR_CBPV_EXTRACT, returned)));
	work = run(&f, work.term, IR_NORMAL_FORM, 30);
	assert(ir_cbpv_view(&f.cbpv, IR_CBPV_F, work.term, parts));
	assert(parts[2] == ir_hott_instance(&f.hott, ir_hott_act(&f.hott, u1), u0, u0));
	work = run(&f, ir_hott_instance(&f.hott, family, f.p, returned), IR_WEAK_HEAD, 10);
	assert(work.status == IR_COMPUTE_DONE && work.steps == 1 && ir_cbpv_view(&f.cbpv, IR_CBPV_F, work.term, parts));
	assert(parts[2] == ir_hott_instance(&f.hott, ir_hott_act(&f.hott, u1), unary(&f, IR_CBPV_EXTRACT, f.p), unary(&f, IR_CBPV_EXTRACT, returned)));
	const struct ir_term *unspecified = ir_cbpv_apply(&f.cbpv, IR_CBPV_F, 3,
		(const struct ir_term *[]){f.cbpv.unspecified, f.cbpv.empty_effects, u1});
	unknown = ir_hott_instance(&f.hott, ir_hott_act(&f.hott, unspecified), returned, returned);
	work = run(&f, unknown, IR_WEAK_HEAD, 10); assert(work.status == IR_COMPUTE_DONE && !work.steps && work.term == unknown);
	const struct ir_term *utype = unary(&f, IR_CBPV_U, ftype), *thunk = unary(&f, IR_CBPV_THUNK, returned);
	/* Observing evidence moves inward; Act(FORCE ...) never commutes back. */
	work = run(&f, unary(&f, IR_CBPV_FORCE, ir_hott_act(&f.hott, thunk)), IR_NORMAL_FORM, 30);
	assert(work.status == IR_COMPUTE_DONE && work.term == unary(&f, IR_CBPV_RETURN, ir_hott_act(&f.hott, u0)));
	work = run(&f, unary(&f, IR_CBPV_FORCE, ir_hott_act(&f.hott, ir_hott_act(&f.hott, thunk))), IR_NORMAL_FORM, 50);
	assert(work.status == IR_COMPUTE_DONE && work.term == unary(&f, IR_CBPV_RETURN, ir_hott_act(&f.hott, ir_hott_act(&f.hott, u0))));
	const struct ir_term *neutral_force = ir_hott_act(&f.hott, unary(&f, IR_CBPV_FORCE, f.v0));
	work = run(&f, neutral_force, IR_NORMAL_FORM, 10);
	assert(work.status == IR_COMPUTE_DONE && !work.steps && work.term == neutral_force);
	work = run(&f, ir_hott_instance(&f.hott, ir_hott_act(&f.hott, utype), thunk, thunk), IR_WEAK_HEAD, 1);
	assert(work.status == IR_COMPUTE_PENDING && work.steps == 1 && ir_cbpv_view(&f.cbpv, IR_CBPV_U, work.term, parts));
	assert(parts[0]->as.application.argument == unary(&f, IR_CBPV_FORCE, thunk));
	ir_compute_advance(&work, 30); assert(work.status == IR_COMPUTE_DONE);

	/* An annotated computational lambda keeps all three boundary domains. */
	const struct ir_term *typed = ir_typed_lambda(&f.pi, u0, x, unary(&f, IR_CBPV_RETURN, vx));
	work = run(&f, triple(&f, ir_hott_act(&f.hott, typed), f.v0, f.v1, f.p), IR_NORMAL_FORM, 100);
	assert(work.status == IR_COMPUTE_DONE && ir_cbpv_view(&f.cbpv, IR_CBPV_RETURN, work.term, parts) && parts[0] == f.p);
	const struct ir_term *pi_type = ir_pi_type(&f.pi, u0, x, ftype);
	family = ir_hott_act(&f.hott, pi_type);
	work = run(&f, family, IR_WEAK_HEAD, 5); assert(work.status == IR_COMPUTE_DONE && !work.steps && work.term == family);
	const struct ir_term *function = ir_typed_lambda(&f.pi, u0, x, returned);
	work = run(&f, ir_hott_instance(&f.hott, family, function, function), IR_NORMAL_FORM, 100);
	assert(work.status == IR_COMPUTE_DONE);
	const struct ir_term *domain, *body = work.term; const struct ir_object *bound[3];
	for (size_t i = 0; i < 3; ++i) {
		assert(ir_pi_view(&f.pi, body, &domain, &bound[i], &body));
		if (i < 2) assert(domain == u0);
		else assert(domain == ir_hott_instance(&f.hott, ir_hott_act(&f.hott, u0),
			ir_reference(f.graph, bound[0]), ir_reference(f.graph, bound[1])));
	}
	assert(ir_cbpv_view(&f.cbpv, IR_CBPV_F, body, parts));
	const struct ir_object *type_variable = ir_object_create(f.graph, IR_BINDER, NULL, NULL);
	const struct ir_term *type_reference = ir_reference(f.graph, type_variable);
	const struct ir_term *dependent_return = ir_cbpv_apply(&f.cbpv, IR_CBPV_F, 3,
		(const struct ir_term *[]){f.cbpv.total, f.cbpv.empty_effects, type_reference});
	const struct ir_term *dependent_pi = ir_lambda(f.graph, type_variable, ir_pi_type(&f.pi, type_reference, x, dependent_return));
	family = ir_hott_scoped(&f.hott, single_env, dependent_pi);
	work = run(&f, ir_hott_instance(&f.hott, family, f.v0, f.v1), IR_WEAK_HEAD, 10);
	assert(work.status == IR_COMPUTE_DONE);
	body = work.term;
	for (size_t i = 0; i < 3; ++i) {
		assert(ir_pi_view(&f.pi, body, &domain, &bound[i], &body));
		if (i < 2) assert(domain == (i ? f.v1 : f.v0));
	}
	work = run(&f, domain, IR_NORMAL_FORM, 20);
	assert(work.status == IR_COMPUTE_DONE && work.term == ir_hott_instance(&f.hott, f.p,
		ir_reference(f.graph, bound[0]), ir_reference(f.graph, bound[1])));

	/* Free substitution reaches boundary operands; source binders stay scoped. */
	const struct ir_object *z = ir_object_create(f.graph, IR_BINDER, NULL, NULL);
	const struct ir_term *open_env = ir_hott_boundary(&f.hott, f.hott.empty, vx, u0, f.p);
	const struct ir_term *source = ir_lambda(f.graph, x, ir_typed_lambda(&f.pi, vx, z, ir_reference(f.graph, z)));
	const struct ir_term *scoped = ir_hott_scoped(&f.hott, open_env, source);
	scoped = ir_substitute(f.graph, scoped, 1, &(struct ir_binding){x, u1});
	work = run(&f, scoped, IR_WEAK_HEAD, 1);
	assert(work.status == IR_COMPUTE_PENDING && ir_typed_lambda_view(&f.pi, work.term, &domain, NULL, NULL) && domain == u1);

	const struct ir_term *bad = ir_hott_scoped(&f.hott, same_ends, u0);
	work = run(&f, bad, IR_WEAK_HEAD, 5); assert(work.status == IR_COMPUTE_ERROR && !work.steps);
	/* Unknown higher coherence is retained, not replaced by reflexivity. */
	unknown = ir_hott_act(&f.hott, ir_hott_act(&f.hott, u0));
	work = run(&f, unknown, IR_WEAK_HEAD, 5); assert(work.status == IR_COMPUTE_BLOCKED && !work.steps && work.term == unknown);

	/* Qualified Pi/lambda equations use this same driver at bounded stops. */
	struct ir_rule pure[] = {ir_hott_conversion_rule(&f.hott), ir_pi_rule(&f.pi), ir_cbpv_rule(&f.cbpv)};
	/* Chosen fields keep their relation until observation, including when a
	 * substitution makes that relation canonical after a contraction. */
	const struct ir_object *relation_key = ir_object_create(f.graph, IR_BINDER, NULL, NULL);
	const struct ir_term *relation = ir_reference(f.graph, relation_key);
	const struct ir_term *return_family = ir_application(f.graph, f.cbpv.returning_family, relation);
	const struct ir_term *quote_family = ir_application(f.graph, f.cbpv.quoted_family, return_family);
	for (size_t i = 0; i < 4; ++i) {
		const struct ir_term *field_value = ir_hott_field(&f.hott, (enum ir_hott_field)i, quote_family, thunk);
		const struct ir_term *request = unary(&f, IR_CBPV_EXTRACT, unary(&f, IR_CBPV_FORCE, field_value));
		struct ir_compute observation;
		ir_compute_init(&observation, f.graph, pure, 3, request, IR_NORMAL_FORM);
		assert(ir_compute_advance(&observation, 100) == IR_COMPUTE_DONE);
		assert(observation.term == ir_hott_field(&f.hott, (enum ir_hott_field)i, relation, u0));
		struct ir_binding mapping = {relation_key, ir_hott_act(&f.hott, u1)};
		const struct ir_term *paths[2] = {ir_substitute(f.graph, request, 1, &mapping), ir_substitute(f.graph, observation.term, 1, &mapping)};
		for (size_t j = 0; j < 2; ++j) {
			ir_compute_init(&observation, f.graph, pure, 3, paths[j], IR_NORMAL_FORM);
			assert(ir_compute_advance(&observation, 100) == IR_COMPUTE_DONE);
			assert(observation.term == (i < 2 ? u0 : ir_hott_act(&f.hott, u0)));
		}
	}
	for (size_t depth = 1; depth <= 3; ++depth) {
		const struct ir_term *value = thunk, *expected = u0;
		for (size_t j = 0; j < depth; ++j) {
			value = ir_hott_act(&f.hott, value);
			expected = ir_hott_act(&f.hott, expected);
		}
		struct ir_compute observed;
		ir_compute_init(&observed, f.graph, pure, 3, unary(&f, IR_CBPV_EXTRACT, unary(&f, IR_CBPV_FORCE, value)), IR_NORMAL_FORM);
		assert(ir_compute_advance(&observed, 100) == IR_COMPUTE_DONE && observed.term == expected);
	}
	const struct ir_term *pure_id = ir_typed_lambda(&f.pi, u1, x, unary(&f, IR_CBPV_RETURN, vx));
	const struct ir_term *pure_request = triple(&f, ir_hott_act(&f.hott, pure_id), u0, u0, ir_hott_act(&f.hott, u0));
	struct ir_compute whole, split;
	ir_compute_init(&whole, f.graph, pure, 3, pure_request, IR_NORMAL_FORM);
	assert(ir_compute_advance(&whole, 100) == IR_COMPUTE_DONE);
	const struct ir_term *pure_result = unary(&f, IR_CBPV_RETURN, ir_hott_act(&f.hott, u0));
	assert(whole.term == pure_result);
	ir_compute_init(&split, f.graph, pure, 3, pure_request, IR_NORMAL_FORM);
	assert(ir_compute_advance(&split, 0) == IR_COMPUTE_PENDING && split.term == pure_request);
	assert(ir_compute_advance(&split, 1) == IR_COMPUTE_PENDING);
	char *pi_saved = save(&f, split.term);
	uint64_t remaining_steps = whole.steps - split.steps;
	assert(ir_compute_advance(&split, 100) == IR_COMPUTE_DONE && split.term == whole.term && split.steps == whole.steps);
	pure_request = ir_hott_act(&f.hott, ir_application(f.graph, pure_id, u0));
	ir_compute_init(&whole, f.graph, pure, 3, pure_request, IR_NORMAL_FORM);
	assert(ir_compute_advance(&whole, 100) == IR_COMPUTE_DONE && whole.term == pure_result);

	size_t before = ir_graph_term_count(f.graph); char *text = save(&f, residual);
	assert(ir_graph_term_count(f.graph) == before && strstr(text, "#act_scope") && strstr(text, "#boundary"));
	destroy(&f); init(&f);
	struct ir_module loaded; ir_module_init(&loaded, &f.pi); struct ir_diagnostic diagnostic;
	assert(ir_module_read(&loaded, text, strlen(text), 0, NULL, &diagnostic));
	const struct ir_term *restored = ir_module_export(&loaded, "main", 4);
	char *again = save(&f, restored); assert(!strcmp(text, again)); free(again); free(text);
	work = run(&f, restored, IR_WEAK_HEAD, 100);
	assert(work.status == IR_COMPUTE_DONE && work.steps == 3 && work.term == f.p);
	assert(ir_module_read(&loaded, pi_saved, strlen(pi_saved), 0, NULL, &diagnostic)); free(pi_saved);
	struct ir_rule fresh_pure[] = {ir_hott_conversion_rule(&f.hott), ir_pi_rule(&f.pi), ir_cbpv_rule(&f.cbpv)};
	ir_compute_init(&work, f.graph, fresh_pure, 3, ir_module_export(&loaded, "main", 4), IR_NORMAL_FORM);
	assert(ir_compute_advance(&work, 100) == IR_COMPUTE_DONE && work.steps == remaining_steps);
	assert(work.term == unary(&f, IR_CBPV_RETURN, ir_hott_act(&f.hott, ir_universe(&f.pi, "0"))));
	ir_module_destroy(&loaded); destroy(&f);
	puts("hott: explicit scopes/witnesses, annotated Pi/CBPV action, retained families, field laws and fresh-graph residuals passed; typing/higher coherence unfinished");
	return 0;
}
