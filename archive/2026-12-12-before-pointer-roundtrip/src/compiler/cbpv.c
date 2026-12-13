#include "cbpv.h"
#include "hott.h"

#include <stdint.h>

_Static_assert(IR_HOTT_FIELD_COUNT == 4, "CBPV returning fields follow the four HOTT field contracts");

static const char syntax_owner, operation_owner, constant_owner;
static const struct {
	const char *name;
	size_t arity;
} forms[IR_CBPV_FORM_COUNT] = {
	[IR_CBPV_F] = {"F", 3},
	[IR_CBPV_U] = {"U", 1},
	[IR_CBPV_RETURN] = {"RETURN", 1},
	[IR_CBPV_THUNK] = {"THUNK", 1},
	[IR_CBPV_FORCE] = {"FORCE", 1},
	[IR_CBPV_EXTRACT] = {"EXTRACT", 1},
	[IR_CBPV_BIND] = {"BIND", 2}
};

static const struct ir_term *intrinsic(struct ir_language *language,
	const char *name, const void *owner)
{
	const struct ir_object *object = ir_object_create(language->graph, IR_SEMANTIC, owner, NULL);
	const struct ir_term *term = object ? ir_reference(language->graph, object) : NULL;
	return term && ir_language_register(language, name, term) ? term : NULL;
}

int ir_cbpv_init(struct ir_cbpv *cbpv, struct ir_language *language)
{
	*cbpv = (struct ir_cbpv){.language = language};
	for (size_t i = 0; i < IR_CBPV_FORM_COUNT; ++i) {
		const void *owner = i >= IR_CBPV_FORCE ? &operation_owner : &syntax_owner;
		cbpv->forms[i] = intrinsic(language, forms[i].name, owner);
		if (!cbpv->forms[i]) return 0;
	}
	cbpv->total = intrinsic(language, "TOTAL", &constant_owner);
	cbpv->unspecified = intrinsic(language, "UNSPECIFIED", &constant_owner);
	cbpv->empty_effects = intrinsic(language, "empty_effects", &constant_owner);
	cbpv->returning_family = intrinsic(language, "returning_family_v1", &operation_owner);
	cbpv->quoted_family = intrinsic(language, "quoted_family_v1", &operation_owner);
	const char *fields[] = {"returning_trr_v1", "returning_trl_v1", "returning_liftr_v1", "returning_liftl_v1"};
	for (size_t i = 0; i < 4; ++i) {
		cbpv->returning_fields[i] = intrinsic(language, fields[i], &operation_owner);
		if (!cbpv->returning_fields[i]) return 0;
	}
	return cbpv->total && cbpv->unspecified && cbpv->empty_effects && cbpv->returning_family && cbpv->quoted_family;
}

size_t ir_cbpv_arity(enum ir_cbpv_form form)
{
	return (unsigned)form < IR_CBPV_FORM_COUNT ? forms[form].arity : SIZE_MAX;
}

const struct ir_term *ir_cbpv_apply(struct ir_cbpv *cbpv, enum ir_cbpv_form form,
	size_t count, const struct ir_term *const *arguments)
{
	if ((unsigned)form >= IR_CBPV_FORM_COUNT || count != forms[form].arity || !arguments) return NULL;
	const struct ir_term *term = cbpv->forms[form];
	for (size_t i = 0; term && i < count; ++i)
		term = ir_application(cbpv->language->graph, term, arguments[i]);
	return term;
}

int ir_cbpv_view(const struct ir_cbpv *cbpv, enum ir_cbpv_form form,
	const struct ir_term *term, const struct ir_term **arguments)
{
	if ((unsigned)form >= IR_CBPV_FORM_COUNT) return 0;
	const struct ir_term *head;
	return ir_spine(term, forms[form].arity, &head, arguments) && head == cbpv->forms[form];
}

static const struct ir_term *apply(struct ir_cbpv *cbpv, const struct ir_term *operation,
	size_t count, const struct ir_term *const *arguments)
{
	for (size_t i = 0; operation && i < count; ++i)
		operation = ir_application(cbpv->language->graph, operation, arguments[i]);
	return operation;
}

static int returning_field(const struct ir_cbpv *cbpv, const struct ir_term *term,
	size_t *field, const struct ir_term **arguments)
{
	const struct ir_term *head;
	if (!ir_spine(term, 2, &head, arguments)) return 0;
	for (size_t i = 0; i < 4; ++i)
		if (head == cbpv->returning_fields[i]) { *field = i; return 1; }
	return 0;
}

static int canonical_returning(const struct ir_cbpv *cbpv, const struct ir_term *family)
{
	const struct ir_term *head, *type;
	return cbpv->hott && ir_spine(family, 1, &head, &type) && head == cbpv->hott->act && ir_cbpv_total_f(cbpv, type, NULL);
}

static int reduce(void *owner, struct ir_graph *graph, const struct ir_term *term,
	struct ir_reduction *out)
{
	struct ir_cbpv *cbpv = owner;
	const struct ir_term *arguments[2], *contents[1];
	const struct ir_term *head, *parts[3];
	size_t field;
	if (cbpv->hott && returning_field(cbpv, term, &field, arguments)) {
		if (canonical_returning(cbpv, arguments[0])) {
			out->term = field < 2 ? arguments[1] : ir_hott_act(cbpv->hott, arguments[1]);
			return out->term ? 1 : -1;
		}
		if (!ir_spine(arguments[0], 1, &head, contents) || head != cbpv->returning_family) { out->argument = 0; return 2; }
		if (ir_cbpv_view(cbpv, IR_CBPV_RETURN, arguments[1], parts)) {
			const struct ir_term *value = ir_hott_field(cbpv->hott, (enum ir_hott_field)field, contents[0], parts[0]);
			out->term = ir_cbpv_apply(cbpv, IR_CBPV_RETURN, 1, &value);
			return out->term ? 1 : -1;
		}
		out->argument = 1; return 2;
	}
	if (cbpv->hott && ir_spine(term, 1, &head, contents)) {
		if (head == cbpv->returning_family) {
			const struct ir_term *reflexive, *type;
			if (!ir_spine(contents[0], 1, &reflexive, &type) || reflexive != cbpv->hott->act) return 0;
			type = ir_cbpv_apply(cbpv, IR_CBPV_F, 3, (const struct ir_term *[]){cbpv->total, cbpv->empty_effects, type});
			out->term = type ? ir_hott_act(cbpv->hott, type) : NULL;
			return out->term ? 1 : -1;
		}
		if (head == cbpv->quoted_family) {
			const struct ir_term *reflexive, *type;
			if (!canonical_returning(cbpv, contents[0])) return 0;
			if (!ir_spine(contents[0], 1, &reflexive, &type)) return -1;
			type = ir_cbpv_apply(cbpv, IR_CBPV_U, 1, &type);
			out->term = type ? ir_hott_act(cbpv->hott, type) : NULL;
			return out->term ? 1 : -1;
		}
	}
	if (cbpv->hott && ir_spine(term, 3, &head, parts)) {
		if (head == cbpv->returning_family) {
			const struct ir_term *left = ir_cbpv_apply(cbpv, IR_CBPV_EXTRACT, 1, &parts[1]);
			const struct ir_term *right = ir_cbpv_apply(cbpv, IR_CBPV_EXTRACT, 1, &parts[2]);
			const struct ir_term *inner = ir_hott_instance(cbpv->hott, parts[0], left, right);
			out->term = ir_cbpv_apply(cbpv, IR_CBPV_F, 3, (const struct ir_term *[]){cbpv->total, cbpv->empty_effects, inner});
			return out->term ? 1 : -1;
		}
		if (head == cbpv->quoted_family) {
			const struct ir_term *left = ir_cbpv_apply(cbpv, IR_CBPV_FORCE, 1, &parts[1]);
			const struct ir_term *right = ir_cbpv_apply(cbpv, IR_CBPV_FORCE, 1, &parts[2]);
			const struct ir_term *inner = ir_hott_instance(cbpv->hott, parts[0], left, right);
			out->term = ir_cbpv_apply(cbpv, IR_CBPV_U, 1, &inner);
			return out->term ? 1 : -1;
		}
	}
	if (ir_cbpv_view(cbpv, IR_CBPV_FORCE, term, arguments)) {
		if (ir_cbpv_view(cbpv, IR_CBPV_THUNK, arguments[0], contents)) {
			out->term = contents[0]; return 1;
		}
		if (cbpv->hott) {
			int observed = ir_hott_observe(cbpv->hott, cbpv->forms[IR_CBPV_FORCE], arguments[0], &out->term);
			if (observed) return observed;
			enum ir_hott_field selected; const struct ir_term *family, *value;
			if (ir_hott_field_view(cbpv->hott, arguments[0], &selected, &family, &value) &&
				ir_spine(family, 1, &head, contents) && head == cbpv->quoted_family) {
				value = ir_cbpv_apply(cbpv, IR_CBPV_FORCE, 1, &value);
				out->term = apply(cbpv, cbpv->returning_fields[selected], 2, (const struct ir_term *[]){contents[0], value});
				return out->term ? 1 : -1;
			}
		}
		if (cbpv->hott && ir_spine(arguments[0], 1, &head, contents) && head == cbpv->hott->act) {
			const struct ir_term *forced = ir_cbpv_apply(cbpv, IR_CBPV_FORCE, 1, contents);
			out->term = ir_hott_act(cbpv->hott, forced);
			return out->term ? 1 : -1;
		}
	} else if (ir_cbpv_view(cbpv, IR_CBPV_EXTRACT, term, arguments)) {
		if (ir_cbpv_view(cbpv, IR_CBPV_RETURN, arguments[0], contents)) {
			out->term = contents[0]; return 1;
		}
		/* Native BIND requires a total/pure left computation; observing its
		 * result additionally requires a total/pure result. Use the same
		 * value observation in the continuation and its dependent classifier. */
		if (ir_cbpv_view(cbpv, IR_CBPV_BIND, arguments[0], parts)) {
			const struct ir_term *value = ir_cbpv_apply(cbpv, IR_CBPV_EXTRACT, 1, &parts[0]);
			const struct ir_term *call = value ? ir_application(graph, parts[1], value) : NULL;
			out->term = call ? ir_cbpv_apply(cbpv, IR_CBPV_EXTRACT, 1, &call) : NULL;
			return out->term ? 1 : -1;
		}
		if (cbpv->hott && ir_spine(arguments[0], 1, &head, contents) && head == cbpv->hott->act) {
			const struct ir_term *observed = ir_cbpv_apply(cbpv, IR_CBPV_EXTRACT, 1, contents);
			out->term = observed ? ir_hott_act(cbpv->hott, observed) : NULL;
			return out->term ? 1 : -1;
		}
		if (cbpv->hott && returning_field(cbpv, arguments[0], &field, parts) &&
			ir_spine(parts[0], 1, &head, contents) && head == cbpv->returning_family) {
			const struct ir_term *observed = ir_cbpv_apply(cbpv, IR_CBPV_EXTRACT, 1, &parts[1]);
			out->term = ir_hott_field(cbpv->hott, (enum ir_hott_field)field, contents[0], observed);
			return out->term ? 1 : -1;
		}
		if (cbpv->observe) {
			int observed = cbpv->observe(cbpv->observe_state, graph, arguments[0], &out->term);
			if (observed) return observed;
		}
	} else if (ir_cbpv_view(cbpv, IR_CBPV_BIND, term, arguments)) {
		if (ir_cbpv_view(cbpv, IR_CBPV_RETURN, arguments[0], contents)) {
			out->term = ir_application(graph, arguments[1], contents[0]);
			return out->term ? 1 : -1;
		}
	} else return 0;
	out->argument = 0;
	return 2;
}

int ir_cbpv_total_f(const struct ir_cbpv *cbpv, const struct ir_term *term, const struct ir_term **arguments)
{
	const struct ir_term *local[3]; if (!arguments) arguments = local;
	return ir_cbpv_view(cbpv, IR_CBPV_F, term, arguments) && arguments[0] == cbpv->total && arguments[1] == cbpv->empty_effects;
}

struct ir_rule ir_cbpv_rule(struct ir_cbpv *cbpv)
{
	return (struct ir_rule){&operation_owner, cbpv, reduce};
}

static int formed_application(struct ir_cbpv *cbpv, const struct ir_term *term)
{
	while (term->kind == IR_APPLICATION) {
		term = term->as.application.function;
		if (ir_cbpv_view(cbpv, IR_CBPV_FORCE, term, NULL) || ir_cbpv_view(cbpv, IR_CBPV_BIND, term, NULL)) return 1;
	}
	return 0;
}

static int action(void *owner, const struct ir_action_scope *scope, const struct ir_term **result)
{
	struct ir_cbpv *cbpv = owner;
	struct ir_hott *hott = scope->hott;
	const struct ir_term *arguments[3];
	/* Unary VALUE reflexivity retains its constructor until observation. */
	if (!scope->count && !scope->left && ir_cbpv_view(cbpv, IR_CBPV_EXTRACT, scope->body, NULL)) return 0;
	if (ir_cbpv_view(cbpv, IR_CBPV_FORCE, scope->body, arguments) && !scope->count && !scope->left)
		return 5;
	const enum ir_cbpv_form unary[] = {IR_CBPV_RETURN, IR_CBPV_THUNK, IR_CBPV_FORCE, IR_CBPV_EXTRACT};
	for (size_t i = 0; i < sizeof(unary)/sizeof(*unary); ++i) {
		if (!ir_cbpv_view(cbpv, unary[i], scope->body, arguments)) continue;
		if (scope->left) return 0;
		const struct ir_term *child = ir_hott_child(scope, arguments[0]);
		*result = ir_cbpv_apply(cbpv, unary[i], 1, &child);
		return *result ? 1 : -1;
	}
	if (ir_cbpv_view(cbpv, IR_CBPV_U, scope->body, arguments)) {
		if (!scope->left) {
			if (!scope->count || !ir_cbpv_total_f(cbpv, arguments[0], NULL)) return 0;
			*result = ir_application(cbpv->language->graph, cbpv->quoted_family, ir_hott_child(scope, arguments[0]));
			return *result ? 1 : -1;
		}
		const struct ir_term *left = ir_cbpv_apply(cbpv, IR_CBPV_FORCE, 1, &scope->left);
		const struct ir_term *right = ir_cbpv_apply(cbpv, IR_CBPV_FORCE, 1, &scope->right);
		const struct ir_term *inner = ir_hott_instance(hott, ir_hott_child(scope, arguments[0]), left, right);
		*result = ir_cbpv_apply(cbpv, IR_CBPV_U, 1, &inner);
		return *result ? 1 : -1;
	}
	if (ir_cbpv_view(cbpv, IR_CBPV_F, scope->body, arguments)) {
		if (!ir_cbpv_total_f(cbpv, scope->body, arguments)) return 0;
		if (!scope->left) {
			if (!scope->count) return 0;
			*result = ir_application(cbpv->language->graph, cbpv->returning_family, ir_hott_child(scope, arguments[2]));
			return *result ? 1 : -1;
		}
		const struct ir_term *left = ir_cbpv_apply(cbpv, IR_CBPV_EXTRACT, 1, &scope->left);
		const struct ir_term *right = ir_cbpv_apply(cbpv, IR_CBPV_EXTRACT, 1, &scope->right);
		const struct ir_term *inner = ir_hott_instance(hott, ir_hott_child(scope, arguments[2]), left, right);
		*result = ir_cbpv_apply(cbpv, IR_CBPV_F, 3,
			(const struct ir_term *[]){cbpv->total, cbpv->empty_effects, inner});
		return *result ? 1 : -1;
	}
	/* FORCE and BIND can return a computation function. Their formed prefixes
	 * permit its ordinary application law, subject to future typing premises. */
	return formed_application(cbpv, scope->body) ? 2 : 0;
}

static int pure_action(void *owner, const struct ir_action_scope *scope)
{
	struct ir_cbpv *cbpv = owner;
	const struct ir_term *arguments[3];
	if (!scope->left && ir_cbpv_view(cbpv, IR_CBPV_RETURN, scope->body, arguments)) return 1;
	if (scope->count && !scope->left && ir_cbpv_view(cbpv, IR_CBPV_EXTRACT, scope->body, arguments)) return 1;
	if (!scope->left && ir_cbpv_view(cbpv, IR_CBPV_FORCE, scope->body, arguments)) return 1;
	if ((scope->left || scope->count) && ir_cbpv_total_f(cbpv, scope->body, arguments)) return 1;
	if (!ir_cbpv_view(cbpv, IR_CBPV_U, scope->body, arguments)) return formed_application(cbpv, scope->body);
	/* An instantiated quoted identity is U of the checked computation
	 * identity. This grants no total-F quality to that computation type. */
	return scope->left || (scope->count && ir_cbpv_total_f(cbpv, arguments[0], NULL));
}

static int observe(void *owner, const struct ir_action_scope *scope, const struct ir_term *operation, const struct ir_term **result)
{
	struct ir_cbpv *cbpv = owner; const struct ir_term *computation;
	if (operation != cbpv->forms[IR_CBPV_FORCE] || !ir_cbpv_view(cbpv, IR_CBPV_THUNK, scope->body, &computation)) return 0;
	*result = ir_hott_child(scope, computation); return *result ? 1 : -1;
}

int ir_cbpv_actions(struct ir_cbpv *cbpv, struct ir_hott *hott)
{
	if (hott->sealed || cbpv->language != hott->language || (cbpv->hott && cbpv->hott != hott)) return 0;
	cbpv->hott = hott;
	return ir_hott_owner(hott, (struct ir_action_owner){.owner = &syntax_owner, .state = cbpv, .act = action, .pure = pure_action, .observe = observe}) &&
		ir_hott_owner(hott, (struct ir_action_owner){.owner = &operation_owner, .state = cbpv, .act = action, .pure = pure_action});
}
