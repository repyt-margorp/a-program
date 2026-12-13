#include "cbpv.h"
#include "module.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

static const struct ir_term *unary(struct ir_cbpv *cbpv, enum ir_cbpv_form form,
	const struct ir_term *argument)
{
	return ir_cbpv_apply(cbpv, form, 1, &argument);
}

static const struct ir_term *bind(struct ir_cbpv *cbpv, const struct ir_term *m,
	const struct ir_term *k)
{
	return ir_cbpv_apply(cbpv, IR_CBPV_BIND, 2, (const struct ir_term *[]){m, k});
}

static char *write_module(struct ir_module *module, size_t *length)
{
	struct ir_diagnostic diagnostic;
	FILE *file = tmpfile();
	assert(file && ir_module_write(file, module, &diagnostic));
	long size = ftell(file);
	assert(size > 0 && !fseek(file, 0, SEEK_SET));
	char *text = malloc((size_t)size + 1);
	assert(text && fread(text, 1, (size_t)size, file) == (size_t)size);
	text[size] = 0; *length = (size_t)size;
	assert(!fclose(file));
	return text;
}

int main(void)
{
	struct ir_graph *graph = ir_graph_create();
	struct ir_language language;
	ir_language_init(&language, graph);
	struct ir_pi pi;
	struct ir_cbpv cbpv;
	assert(graph && ir_pi_init(&pi, &language) && ir_cbpv_init(&cbpv, &language));
	struct ir_rule rules[] = {ir_pi_rule(&pi), ir_cbpv_rule(&cbpv)};
	const struct ir_term *u0 = ir_universe(&pi, "0"), *u1 = ir_universe(&pi, "1");
	const struct ir_object *x = ir_object_create(graph, IR_BINDER, NULL, NULL);
	const struct ir_object *y = ir_object_create(graph, IR_BINDER, NULL, NULL);
	const struct ir_term *vx = ir_reference(graph, x), *vy = ir_reference(graph, y);
	const struct ir_term *returned = unary(&cbpv, IR_CBPV_RETURN, u0);
	const struct ir_term *continuation = ir_typed_lambda(&pi, u1, x, unary(&cbpv, IR_CBPV_RETURN, vx));
	const struct ir_term *request = unary(&cbpv, IR_CBPV_EXTRACT,
		bind(&cbpv, unary(&cbpv, IR_CBPV_FORCE, unary(&cbpv, IR_CBPV_THUNK, returned)), continuation));
	struct ir_compute work;
	ir_compute_init(&work, graph, rules, 2, request, IR_WEAK_HEAD);
	assert(ir_compute_advance(&work, 0) == IR_COMPUTE_PENDING && work.term == request && !work.steps);
	assert(ir_compute_advance(&work, 2) == IR_COMPUTE_PENDING && work.steps == 2);
	const struct ir_term *residual = work.term;
	assert(ir_compute_advance(&work, 20) == IR_COMPUTE_DONE && work.term == u0 && work.steps == 6);
	struct ir_compute whole;
	ir_compute_init(&whole, graph, rules, 2, request, IR_WEAK_HEAD);
	assert(ir_compute_advance(&whole, 20) == IR_COMPUTE_DONE && whole.term == work.term && whole.steps == work.steps);

	/* No hidden second computation graph: annotations/effect operands substitute
	 * through exactly the same ordinary Core edges as executable values. */
	const struct ir_term *f = ir_cbpv_apply(&cbpv, IR_CBPV_F, 3,
		(const struct ir_term *[]){cbpv.total, cbpv.empty_effects, vx});
	const struct ir_term *replacement = ir_substitute(graph, f, 1, &(struct ir_binding){x, u0});
	const struct ir_term *parts[3];
	assert(ir_cbpv_view(&cbpv, IR_CBPV_F, replacement, parts));
	assert(parts[0] == cbpv.total && parts[1] == cbpv.empty_effects && parts[2] == u0);
	const struct ir_term *unknown_totality = ir_cbpv_apply(&cbpv, IR_CBPV_F, 3,
		(const struct ir_term *[]){cbpv.unspecified, cbpv.empty_effects, u0});
	assert(replacement != unknown_totality && ir_alpha_equal(replacement, unknown_totality) == 0);
	assert(ir_cbpv_view(&cbpv, IR_CBPV_U, unary(&cbpv, IR_CBPV_U, replacement), parts) && parts[0] == replacement);
	assert(!ir_cbpv_apply(&cbpv, IR_CBPV_F, 1, &u0));
	assert(!ir_cbpv_apply(&cbpv, (enum ir_cbpv_form)-1, 1, &u0));
	assert(!ir_cbpv_view(&cbpv, IR_CBPV_RETURN, unary(&cbpv, IR_CBPV_THUNK, u0), NULL));

	const struct ir_term *self = ir_lambda(graph, x, ir_application(graph, vx, vx));
	const struct ir_term *omega = ir_application(graph, self, self);
	const struct ir_term *thunk = unary(&cbpv, IR_CBPV_THUNK, omega);
	ir_compute_init(&work, graph, rules, 2, thunk, IR_WEAK_HEAD);
	assert(ir_compute_advance(&work, 5) == IR_COMPUTE_DONE && !work.steps && work.term == thunk);
	ir_compute_init(&work, graph, rules, 2, thunk, IR_NORMAL_FORM);
	assert(ir_compute_advance(&work, 5) == IR_COMPUTE_PENDING && work.steps == 5 && work.term == thunk);
	ir_compute_init(&work, graph, rules, 2, unary(&cbpv, IR_CBPV_FORCE, thunk), IR_WEAK_HEAD);
	assert(ir_compute_advance(&work, 5) == IR_COMPUTE_PENDING && work.steps == 5 && work.term == omega);
	const struct ir_term *blocked = bind(&cbpv, vy, omega);
	ir_compute_init(&work, graph, rules, 2, blocked, IR_WEAK_HEAD);
	assert(ir_compute_advance(&work, 5) == IR_COMPUTE_BLOCKED && !work.steps && work.term == blocked);
	/* EXTRACT does not make an unknown or empty-effect computation return. */
	const struct ir_term *neutral = unary(&cbpv, IR_CBPV_EXTRACT, vy);
	ir_compute_init(&work, graph, rules, 2, neutral, IR_WEAK_HEAD);
	assert(ir_compute_advance(&work, 5) == IR_COMPUTE_BLOCKED && !work.steps && work.term == neutral);

	/* Application beyond a saturated owner operation still exposes its head
	 * contraction through the common traversal, then uses Core beta. */
	const struct ir_term *id = ir_lambda(graph, x, vx);
	const struct ir_term *over = ir_application(graph,
		unary(&cbpv, IR_CBPV_FORCE, unary(&cbpv, IR_CBPV_THUNK, id)), u0);
	ir_compute_init(&work, graph, rules, 2, over, IR_WEAK_HEAD);
	assert(ir_compute_advance(&work, 10) == IR_COMPUTE_DONE && work.term == u0 && work.steps == 2);

	/* Capture avoidance across an owner's explicit continuation reaches the
	 * same Core substitution, with no owner-local binder algorithm. */
	const struct ir_term *capture = bind(&cbpv, unary(&cbpv, IR_CBPV_RETURN, vy),
		ir_typed_lambda(&pi, u0, x, ir_typed_lambda(&pi, u0, y, unary(&cbpv, IR_CBPV_RETURN, vx))));
	ir_compute_init(&work, graph, rules, 2, capture, IR_WEAK_HEAD);
	assert(ir_compute_advance(&work, 10) == IR_COMPUTE_DONE && work.steps == 3);
	const struct ir_term *domain, *body;
	const struct ir_object *fresh;
	assert(ir_typed_lambda_view(&pi, work.term, &domain, &fresh, &body));
	assert(fresh != y && domain == u0 && ir_free_occurs(body, y) == 1);
	assert(ir_cbpv_view(&cbpv, IR_CBPV_RETURN, body, parts) && parts[0] == vy);

	struct ir_module saved;
	ir_module_init(&saved, &pi);
	saved.statements = malloc(sizeof(*saved.statements));
	assert(saved.statements);
	saved.count = saved.capacity = 1;
	saved.statements[0] = (struct ir_statement){IR_DEFINITION, "main", residual, NULL};
	size_t length;
	char *text = write_module(&saved, &length);
	ir_module_destroy(&saved); ir_language_destroy(&language); ir_graph_destroy(graph);

	/* Reconstruct in a genuinely new graph/language: no callback address,
	 * private stack, old term pointer or hidden binder state survives. */
	graph = ir_graph_create(); ir_language_init(&language, graph);
	assert(graph && ir_pi_init(&pi, &language));
	struct ir_module loaded;
	ir_module_init(&loaded, &pi);
	struct ir_diagnostic diagnostic;
	assert(!ir_module_read(&loaded, text, length, 0, NULL, &diagnostic));
	assert(strstr(diagnostic.message, "intrinsic"));
	assert(ir_cbpv_init(&cbpv, &language));
	assert(ir_module_read(&loaded, text, length, 0, NULL, &diagnostic));
	size_t resaved_length;
	char *resaved = write_module(&loaded, &resaved_length);
	assert(length == resaved_length && !memcmp(text, resaved, length));
	rules[0] = ir_pi_rule(&pi); rules[1] = ir_cbpv_rule(&cbpv);
	ir_compute_init(&work, graph, rules, 2, ir_module_export(&loaded, "main", 4), IR_WEAK_HEAD);
	assert(ir_compute_advance(&work, 20) == IR_COMPUTE_DONE && work.steps == 4);
	const struct ir_natural *level;
	assert(ir_universe_level(work.term, &level) && level->length == 1 && level->digits[0] == '0');
	free(text); free(resaved);
	ir_module_destroy(&loaded); ir_language_destroy(&language); ir_graph_destroy(graph);
	puts("cbpv: local forms, explicit dependencies, demanded computation, shared beta, capture and fresh-graph residuals passed");
	return 0;
}
