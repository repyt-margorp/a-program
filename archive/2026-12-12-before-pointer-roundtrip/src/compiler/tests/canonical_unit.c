#include "runtime.h"
#include "declaration.h"
#include "memory.h"

#include <assert.h>
#include <stdio.h>

static const struct ir_term *key(struct ir_runtime *r)
{
	return ir_reference(r->graph, ir_object_create(r->graph, IR_BINDER, NULL, NULL));
}

static const struct ir_term *unary(struct ir_runtime *r, enum ir_cbpv_form form, const struct ir_term *t)
{
	return ir_cbpv_apply(&r->cbpv, form, 1, &t);
}

static const struct ir_term *triple(struct ir_runtime *r, const struct ir_term *f,
	const struct ir_term *a, const struct ir_term *b, const struct ir_term *p)
{
	return ir_application(r->graph, ir_hott_instance(&r->hott, f, a, b), p);
}

static const struct ir_term *normal(struct ir_runtime *r, const struct ir_term *t)
{
	struct ir_compute w;
	ir_compute_init(&w, r->graph, r->conversion.rules, r->conversion.rule_count, t, IR_NORMAL_FORM);
	assert(ir_compute_advance(&w, 1000) == IR_COMPUTE_DONE); return w.term;
}

static void positions(struct ir_runtime *r)
{
	const struct ir_term *keys[7], *left[7], *right[7], *witnesses[7];
	for (size_t i = 0; i < 7; ++i) {
		keys[i] = key(r); left[i] = key(r); right[i] = key(r); witnesses[i] = key(r);
	}
	for (size_t unit = 0; unit < 7; ++unit) {
		const struct ir_term *env = r->hott.empty;
		const struct ir_term *a = keys[(unit + 1) % 7];
		for (size_t i = 0; i < 7; ++i)
			env = ir_hott_boundary(&r->hott, env, i == unit ? a : left[i],
				i == unit ? a : right[i], i == unit ? ir_hott_act(&r->hott, a) : witnesses[i]);
		const struct ir_term *body = unary(r, IR_CBPV_FORCE, keys[0]);
		const struct ir_term *expected = unary(r, IR_CBPV_FORCE,
			unit ? witnesses[0] : ir_hott_act(&r->hott, a));
		for (size_t i = 1; i < 7; ++i) {
			body = ir_application(r->graph, body, keys[i]);
			expected = triple(r, expected, i == unit ? a : left[i],
				i == unit ? a : right[i], i == unit ? ir_hott_act(&r->hott, a) : witnesses[i]);
		}
		for (size_t i = 7; i; --i) body = ir_lambda(r->graph, keys[i - 1]->as.reference, body);
		assert(ir_alpha_equal(normal(r, ir_hott_scoped(&r->hott, env, body)), normal(r, expected)) == 1);
	}
}

/* A destination endpoint deliberately shares the later source binder key.
 * Only capture-free beta may remove the first canonical source boundary. */
static size_t trial(size_t after, int mode)
{
	struct ir_runtime r; assert(ir_runtime_init(&r));
	const struct ir_term *x = key(&r), *y = key(&r), *a = key(&r), *b = key(&r), *p = key(&r);
	const struct ir_term *term, *expected;
	if (mode == 0 || mode == 3) {
		const struct ir_term *env, *body;
		if (!mode) {
			env = ir_hott_boundary(&r.hott, r.hott.empty, y, y, ir_hott_act(&r.hott, y));
			env = ir_hott_boundary(&r.hott, env, a, b, p);
			body = ir_application(r.graph, unary(&r, IR_CBPV_FORCE, x), y);
			expected = triple(&r, ir_hott_act(&r.hott, unary(&r, IR_CBPV_FORCE, y)), a, b, p);
		} else {
			env = ir_hott_boundary(&r.hott, r.hott.empty, a, b, p);
			env = ir_hott_boundary(&r.hott, env, x, x, ir_hott_act(&r.hott, x));
			body = ir_application(r.graph, unary(&r, IR_CBPV_FORCE, y), x);
			expected = triple(&r, ir_hott_act(&r.hott, unary(&r, IR_CBPV_FORCE, x)), a, b, p);
		}
		body = ir_lambda(r.graph, x->as.reference, ir_lambda(r.graph, y->as.reference, body));
		term = ir_hott_scoped(&r.hott, env, body);
	} else if (mode == 1) {
		term = triple(&r, ir_hott_act(&r.hott, x), a, a, ir_hott_act(&r.hott, a));
		expected = ir_hott_act(&r.hott, ir_application(r.graph, x, a));
	} else {
		const struct ir_term *label = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "box", 3);
		const struct ir_term *family = ir_datatype_family(&r.datatypes, ir_declaration(&r.language),
			ir_universe(&r.pi, "0"), r.datatypes.indices_empty, r.datatypes.schemas_empty);
		const struct ir_term *args = ir_datatype_arguments_push(&r.datatypes, a, r.datatypes.arguments_empty);
		expected = ir_hott_act(&r.hott, ir_datatype_value(&r.datatypes, family, label, args));
		args = ir_datatype_arguments_push(&r.datatypes, ir_hott_act(&r.hott, a), r.datatypes.arguments_empty);
		args = ir_datatype_arguments_push(&r.datatypes, a, args);
		args = ir_datatype_arguments_push(&r.datatypes, a, args);
		term = ir_application(r.graph, ir_hott_instance(&r.hott, r.datatypes.constructor_path, family, label), args);
	}
	assert(term && expected);
	struct ir_compute w;
	ir_compute_init(&w, r.graph, r.conversion.rules, r.conversion.rule_count, term, IR_NORMAL_FORM);
	struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	enum ir_compute_status status = ir_compute_advance(&w, 1000);
	int failed = ir_memory_end(&memory); size_t count = memory.attempts;
	if (after == SIZE_MAX) assert(!failed && status == IR_COMPUTE_DONE && ir_alpha_equal(w.term, expected) == 1);
	else assert(failed && status == IR_COMPUTE_FAULT);
	assert(ir_runtime_destroy(&r)); return count;
}

int main(void)
{
	struct ir_runtime r; assert(ir_runtime_init(&r));
	positions(&r);
	const struct ir_term *x = key(&r), *a = key(&r), *b = key(&r), *p = key(&r), *q = key(&r);
	const struct ir_term *aa = ir_hott_act(&r.hott, a);
	assert(ir_hott_canonical(&r.hott, a, a, aa) == 1);
	assert(!ir_hott_canonical(&r.hott, a, b, aa));
	assert(!ir_hott_canonical(&r.hott, a, a, p));
	const struct ir_term *env = ir_hott_boundary(&r.hott, r.hott.empty, a, a, p);
	const struct ir_term *abstract = ir_lambda(r.graph, x->as.reference, x);
	assert(normal(&r, ir_hott_scoped(&r.hott, env, abstract)) == p);
	env = ir_hott_boundary(&r.hott, r.hott.empty, a, a, q);
	assert(normal(&r, ir_hott_scoped(&r.hott, env, abstract)) == q);
	/* Opaque application witnesses with equal endpoints are not canonical. */
	const struct ir_term *chosen = triple(&r, ir_hott_act(&r.hott, x), a, a, p);
	assert(ir_alpha_equal(normal(&r, chosen), chosen) == 1);
	const struct ir_term *wrong = triple(&r, ir_hott_act(&r.hott, x), a, b, aa);
	assert(ir_alpha_equal(normal(&r, wrong), wrong) == 1);
	/* Expose the lambda action before supplying its canonical triple. The
	 * result must join the direct application-unit contraction. */
	const struct ir_term *lambda = ir_typed_lambda(&r.pi, ir_universe(&r.pi, "0"), x->as.reference, unary(&r, IR_CBPV_RETURN, x));
	const struct ir_term *action = ir_hott_act(&r.hott, lambda), *expanded = NULL;
	assert(ir_compute_step(r.graph, r.conversion.rules, r.conversion.rule_count, action, IR_WEAK_HEAD, &expanded) == 1);
	const struct ir_term *direct = triple(&r, action, a, a, aa);
	assert(ir_alpha_equal(normal(&r, direct), normal(&r, triple(&r, expanded, a, a, aa))) == 1);
	assert(normal(&r, unary(&r, IR_CBPV_EXTRACT, direct)) == aa);
	/* Neutral EXTRACT values retain canonical reflexivity. Its computation
	 * observation is oriented to the same form, including RETURN overlap. */
	const struct ir_term *observed = unary(&r, IR_CBPV_EXTRACT, a);
	const struct ir_term *canonical = ir_hott_act(&r.hott, observed);
	assert(ir_alpha_equal(normal(&r, canonical), canonical) == 1);
	assert(ir_alpha_equal(normal(&r, unary(&r, IR_CBPV_EXTRACT, aa)), canonical) == 1);
	const struct ir_term *returned = unary(&r, IR_CBPV_RETURN, a);
	assert(normal(&r, unary(&r, IR_CBPV_EXTRACT, ir_hott_act(&r.hott, returned))) == aa);
	env = ir_hott_boundary(&r.hott, r.hott.empty, a, a, aa);
	const struct ir_term *source = ir_lambda(r.graph, x->as.reference, unary(&r, IR_CBPV_EXTRACT, unary(&r, IR_CBPV_RETURN, x)));
	const struct ir_term *inside = ir_hott_scoped(&r.hott, env, ir_lambda(r.graph, x->as.reference, unary(&r, IR_CBPV_RETURN, x)));
	assert(normal(&r, ir_hott_scoped(&r.hott, env, source)) == aa);
	assert(normal(&r, unary(&r, IR_CBPV_EXTRACT, inside)) == aa);
	assert(ir_runtime_destroy(&r));
	size_t counts[4];
	for (int mode = 0; mode < 4; ++mode) {
		counts[mode] = trial(SIZE_MAX, mode); assert(counts[mode]);
		for (size_t i = 0; i < counts[mode]; ++i) trial(i, mode);
	}
	printf("canonical-unit: capture-safe first/interior boundary substitution, retained p/q, lambda/EXTRACT overlaps, canonical stored paths and %zu first/%zu application/%zu path/%zu interior allocation faults passed\n", counts[0], counts[1], counts[2], counts[3]);
	return 0;
}
