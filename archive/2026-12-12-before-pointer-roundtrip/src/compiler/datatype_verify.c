#include "datatype_verify.h"
#include "datatype_position.h"
#include "declaration.h"
#include "datatype_compute.h"
#include "datatype_signature.h"

static const char class_owner, proof_owner, control_owner;

static const struct ir_term *apply(struct ir_datatype_verifier *rules, const struct ir_term *operation,
	size_t count, const struct ir_term *const *arguments)
{
	for (size_t i = 0; operation && i < count; ++i)
		operation = ir_application(rules->data->language->graph, operation, arguments[i]);
	return operation;
}

static int universe(const struct ir_datatype_verifier *rules, const struct ir_term *term)
{
	const struct ir_natural *level;
	return ir_universe_level(term, &level) && term == ir_universe(rules->pi, level->digits);
}

int ir_datatype_signature_view(const struct ir_datatype_verifier *rules, const struct ir_sequent *sequent,
	const struct ir_term **bound)
{
	const struct ir_term *head, *argument;
	if (sequent->kind != IR_LOCAL ||
		(sequent->subject != rules->data->indices_empty && !ir_datatype_indices_view(rules->data, sequent->subject, NULL, NULL, NULL, NULL)) ||
		!ir_spine(sequent->classifier, 1, &head, &argument) || head != rules->signature_class ||
		!universe(rules, argument)) return 0;
	if (bound) *bound = argument;
	return 1;
}

static int schemas_class_view(const struct ir_datatype_verifier *rules, const struct ir_sequent *sequent,
	const struct ir_term *class, const struct ir_term **bound, const struct ir_term **signature)
{
	const struct ir_term *head, *arguments[2];
	if (sequent->kind != IR_LOCAL || !ir_spine(sequent->classifier, 2, &head, arguments) || head != class ||
		!universe(rules, arguments[0]) || (arguments[1] != rules->data->indices_empty &&
		!ir_datatype_indices_view(rules->data, arguments[1], NULL, NULL, NULL, NULL))) return 0;
	if (bound) *bound = arguments[0];
	if (signature) *signature = arguments[1];
	return 1;
}

int ir_datatype_schemas_type_view(const struct ir_datatype_verifier *rules, const struct ir_sequent *sequent,
	const struct ir_term **bound)
{
	return ir_datatype_schemas_judgement_view(rules, sequent, bound, NULL);
}

int ir_datatype_schemas_judgement_view(const struct ir_datatype_verifier *rules, const struct ir_sequent *sequent,
	const struct ir_term **bound, const struct ir_term **signature)
{
	return schemas_class_view(rules, sequent, rules->schemas_class, bound, signature);
}

static int signature(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)verifier; (void)arguments;
	struct ir_datatype_verifier *rules = state;
	if (premises[0].kind != IR_VALUE_TYPE || !universe(rules, premises[0].subject)) return 0;
	const struct ir_term *class = apply(rules, rules->signature_class, 1, &premises[0].subject);
	if (!class) return -1;
	conclusion->sequent = (struct ir_sequent){IR_LOCAL, premises[0].context, rules->data->indices_empty, class}; return 1;
}

static int signature_push(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	struct ir_datatype_verifier *rules = state;
	const struct ir_term *bound;
	if (premises[0].kind != IR_VALUE_TYPE || !universe(rules, premises[0].classifier) ||
		!ir_datatype_signature_view(rules, &premises[1], &bound) ||
		arguments[2]->kind != IR_REFERENCE || arguments[2]->as.reference->kind != IR_BINDER) return 0;
	const struct ir_object *binder = arguments[2]->as.reference;
	const struct ir_term *context = ir_context_extend(verifier, premises[0].context, premises[0].subject, binder);
	if (!context) return -1;
	if (ir_alpha_equal(context, premises[1].context) != 1) return 0;
	const struct ir_term *term = ir_datatype_indices_push(rules->data, premises[0].subject, premises[0].classifier,
		binder, premises[1].subject);
	const struct ir_term *class = apply(rules, rules->signature_class, 1, &bound);
	if (!term || !class) return -1;
	conclusion->sequent = (struct ir_sequent){IR_LOCAL, premises[0].context, term, class}; return 1;
}

static int signature_kind(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)verifier; (void)arguments;
	struct ir_datatype_verifier *rules = state;
	const struct ir_term *bound, *kind, *level;
	if (!ir_datatype_signature_view(rules, &premises[0], &bound)) return 0;
	int status = ir_datatype_signature_kind(rules->data, rules->pi, rules->cbpv, premises[0].subject, bound, &kind, &level);
	if (status != 1) return status;
	conclusion->sequent = (struct ir_sequent){IR_VALUE_TYPE, premises[0].context, kind, level}; return 1;
}

static int schema(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	struct ir_datatype_verifier *rules = state;
	const struct ir_term *bound;
	if (!ir_datatype_signature_view(rules, &premises[0], &bound) || premises[1].kind != IR_COMPUTATION_TYPE ||
		premises[1].classifier != bound || !ir_label_view(arguments[2], IR_LABEL_CONSTRUCTOR) ||
		arguments[3]->kind != IR_REFERENCE || arguments[3]->as.reference->kind != IR_BINDER) return 0;
	const struct ir_object *self = arguments[3]->as.reference;
	int occurs = ir_free_occurs(premises[0].context, self);
	if (occurs) return occurs < 0 ? -1 : 0;
	const struct ir_term *kind, *kind_bound;
	int status = ir_datatype_signature_kind(rules->data, rules->pi, rules->cbpv, premises[0].subject, bound, &kind, &kind_bound);
	if (status != 1) return status;
	const struct ir_term *context = ir_context_extend(verifier, premises[0].context, kind, self);
	if (!context) return -1;
	if (ir_alpha_equal(context, premises[1].context) != 1) return 0;
	const struct ir_term *normal = ir_conversion_request(rules->conversion, premises[1].subject);
	conclusion->computation = normal ? apply(rules, rules->schema_check, 6,
		(const struct ir_term *[]){bound, premises[0].subject, premises[0].context, arguments[2], arguments[3], normal}) : NULL;
	return conclusion->computation ? 2 : -1;
}

static int schemas_empty(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)verifier; (void)arguments;
	struct ir_datatype_verifier *rules = state;
	const struct ir_term *bound;
	if (!ir_datatype_signature_view(rules, &premises[0], &bound)) return 0;
	const struct ir_term *class = apply(rules, rules->schemas_class, 2,
		(const struct ir_term *[]){bound, premises[0].subject});
	if (!class) return -1;
	conclusion->sequent = (struct ir_sequent){IR_LOCAL, premises[0].context, rules->data->schemas_empty, class}; return 1;
}

static int schemas_push(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)verifier; (void)arguments;
	struct ir_datatype_verifier *rules = state;
	const struct ir_term *bound, *other, *label, *signature, *other_signature;
	if (!schemas_class_view(rules, &premises[0], rules->schema_class, &bound, &signature) ||
		!ir_datatype_schemas_judgement_view(rules, &premises[1], &other, &other_signature) || bound != other ||
		ir_alpha_equal(signature, other_signature) != 1 ||
		ir_datatype_captured_schemas_view(rules->data, premises[1].subject, NULL, NULL) ||
		ir_datatype_relation_schemas_view(rules->data, premises[1].subject, NULL) ||
		ir_datatype_scoped_relation_schemas_view(rules->data, premises[1].subject, NULL) ||
		!ir_same_context(&premises[0], &premises[1]) ||
		!ir_datatype_schema_view(rules->data, premises[0].subject, &label, NULL, NULL)) return 0;
	if (ir_datatype_schema_lookup(rules->data, premises[1].subject, label, NULL, NULL) != 0) return 0;
	const struct ir_term *list = ir_datatype_schemas_push(rules->data, premises[0].subject, premises[1].subject);
	if (!list) return -1;
	conclusion->sequent = (struct ir_sequent){IR_LOCAL, premises[0].context, list, premises[1].classifier}; return 1;
}

static int captures_empty(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)verifier; (void)arguments;
	struct ir_datatype_verifier *rules = state;
	if (premises[0].kind != IR_CONTEXT) return 0;
	conclusion->sequent = (struct ir_sequent){IR_LOCAL, premises[0].subject, rules->data->captures_empty, rules->captures_class};
	return 1;
}

static int captures_push(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)verifier; (void)arguments;
	struct ir_datatype_verifier *rules = state;
	if (premises[0].kind != IR_VALUE || premises[1].kind != IR_LOCAL || premises[1].classifier != rules->captures_class ||
		!ir_same_context(&premises[0], &premises[1])) return 0;
	const struct ir_term *list = ir_datatype_captures_push(rules->data, premises[0].subject, premises[1].subject);
	if (!list) return -1;
	conclusion->sequent = (struct ir_sequent){IR_LOCAL, premises[0].context, list, rules->captures_class}; return 1;
}

static int capture(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)verifier; (void)arguments;
	struct ir_datatype_verifier *rules = state;
	const struct ir_term *bound;
	if (!ir_datatype_schemas_type_view(rules, &premises[0], &bound) || premises[1].kind != IR_LOCAL ||
		premises[1].classifier != rules->captures_class || !ir_same_context(&premises[0], &premises[1]) ||
		ir_datatype_captured_schemas_view(rules->data, premises[0].subject, NULL, NULL)) return 0;
	const struct ir_term *rows = ir_datatype_captured_schemas(rules->data, premises[1].subject, premises[0].subject);
	if (!rows) return -1;
	conclusion->sequent = premises[0]; conclusion->sequent.subject = rows; return 1;
}

int ir_datatype_relation_recipe(struct ir_datatype_verifier *rules, const struct ir_sequent *code_p,
	const struct ir_sequent *rows_p, const struct ir_term *original, const struct ir_term *template,
	struct ir_conclusion *conclusion)
{
	struct ir_verifier *verifier = rules->verifier;
	const struct ir_term *seal, *bound, *signature, *rows_bound, *rows_signature, *kind, *kind_bound;
	if (!ir_datatype_schemas_judgement_view(rules, rows_p, &rows_bound, &rows_signature) ||
		!ir_datatype_family_view(rules->data, original, &seal, &bound, &signature, NULL) ||
		!ir_declaration_view(seal)) return 0;
	int empty = signature == rules->data->indices_empty;
	if (code_p->kind != (empty ? IR_VALUE_TYPE : IR_VALUE)) return 0;
	int status = ir_datatype_signature_kind(rules->data, rules->pi, rules->cbpv, signature, bound, &kind, &kind_bound);
	if (status != 1) return status;
	const struct ir_term *code = ir_datatype_code(rules->data, original, rules->data->indices_empty);
	const struct ir_term *canonical = ir_datatype_relation_description(rules->data, template ? template : original);
	if (!canonical) return 0;
	const struct ir_term *actual = ir_datatype_family(rules->data, seal, rows_bound, rows_signature, rows_p->subject);
	const struct ir_term *recipe = template ? ir_datatype_scoped_relation_schemas(rules->data, template) :
		ir_datatype_relation_schemas(rules->data, original);
	struct ir_sequent result = *rows_p; result.subject = recipe;
	const struct ir_term *check = actual && recipe ? ir_sequent_term(verifier, &result) : NULL;
	check = check ? ir_conversion_guard(rules->conversion, check, actual, canonical) : NULL;
	check = check ? ir_conversion_guard(rules->conversion, check, code_p->classifier, kind) : NULL;
	check = check && code ? ir_conversion_guard(rules->conversion, check, code_p->subject, code) : NULL;
	conclusion->computation = check;
	return check ? 2 : -1;
}

static int relation_schemas(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)verifier;
	return ir_same_context(&premises[0], &premises[1]) ?
		ir_datatype_relation_recipe(state, &premises[0], &premises[1], arguments[2], NULL, conclusion) : 0;
}

int ir_datatype_family_type(struct ir_datatype_verifier *rules, const struct ir_sequent *schemas,
	const struct ir_term *seal, const struct ir_term **bound, const struct ir_term **family, const struct ir_term **type)
{
	const struct ir_term *signature;
	if (!ir_datatype_schemas_judgement_view(rules, schemas, bound, &signature) || signature != rules->data->indices_empty) return 0;
	return ir_datatype_family_code(rules, schemas, seal, bound, family, type);
}

int ir_datatype_family_code(struct ir_datatype_verifier *rules, const struct ir_sequent *schemas,
	const struct ir_term *seal, const struct ir_term **bound, const struct ir_term **family, const struct ir_term **code)
{
	const struct ir_term *signature;
	if (!ir_datatype_schemas_judgement_view(rules, schemas, bound, &signature) || !ir_declaration_view(seal)) return 0;
	*family = ir_datatype_family(rules->data, seal, *bound, signature, schemas->subject);
	*code = *family ? ir_datatype_code(rules->data, *family, rules->data->indices_empty) : NULL;
	return *code ? 1 : -1;
}

static int code(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)verifier;
	struct ir_datatype_verifier *rules = state;
	const struct ir_term *bound, *family, *term, *signature, *kind, *level;
	int status = ir_datatype_family_code(rules, &premises[0], arguments[1], &bound, &family, &term);
	if (status != 1) return status;
	if (!ir_datatype_family_view(rules->data, family, NULL, NULL, &signature, NULL)) return 0;
	status = ir_datatype_signature_kind(rules->data, rules->pi, rules->cbpv, signature, bound, &kind, &level);
	if (status != 1) return status;
	conclusion->sequent = (struct ir_sequent){IR_VALUE, premises[0].context, term, kind}; return 1;
}

static int type(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)verifier;
	struct ir_datatype_verifier *rules = state;
	const struct ir_term *bound, *family, *term;
	int formed = ir_datatype_family_type(rules, &premises[0], arguments[1], &bound, &family, &term);
	if (formed != 1) return formed;
	conclusion->sequent = (struct ir_sequent){IR_VALUE_TYPE, premises[0].context, term, bound}; return 1;
}

static int constructor_signature(struct ir_datatype_verifier *rules, const struct ir_sequent *schemas,
	const struct ir_term *seal, const struct ir_term *label, const struct ir_term **bound,
	const struct ir_term **family, const struct ir_term **type)
{
	const struct ir_term *code, *body;
	int formed = ir_datatype_family_code(rules, schemas, seal, bound, family, &code);
	if (formed != 1) return formed;
	const struct ir_object *self;
	if (ir_datatype_schema_lookup(rules->data, schemas->subject, label, &self, &body) != 1) return 0;
	*type = ir_substitute(rules->data->language->graph, body, 1, &(struct ir_binding){self, code});
	return *type ? 1 : -1;
}

/* Checked schemas form each body under Self at the signature's code kind.
 * Their owned family code has that same kind, so typed substitution forms
 * the constructor computation type in the original context and universe. */
static int constructor_type(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)verifier;
	struct ir_datatype_verifier *rules = state;
	const struct ir_term *bound, *family, *type;
	int formed = constructor_signature(rules, &premises[0], arguments[1], arguments[2], &bound, &family, &type);
	if (formed != 1) return formed;
	conclusion->sequent = (struct ir_sequent){IR_COMPUTATION_TYPE, premises[0].context, type, bound};
	return 1;
}

static int constructor(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)verifier;
	struct ir_datatype_verifier *rules = state;
	if (premises[1].kind != IR_COMPUTATION_TYPE || !ir_same_context(&premises[0], &premises[1])) return 0;
	const struct ir_term *bound, *family, *body;
	int formed = constructor_signature(rules, &premises[0], arguments[2], arguments[3], &bound, &family, &body);
	if (formed != 1) return formed;
	if (premises[1].classifier != bound) return 0;
	const struct ir_term *value = ir_datatype_constructor(rules->data, family, arguments[3]);
	const struct ir_term *result = value ? ir_sequent_term(verifier,
		&(struct ir_sequent){IR_COMPUTATION, premises[0].context, value, premises[1].subject}) : NULL;
	conclusion->computation = result ? ir_conversion_guard(rules->conversion, result, premises[1].subject, body) : NULL;
	return conclusion->computation ? 2 : -1;
}

/* A checked literal value and its well-formed classifier may name convertible
 * views of the same family. Typed constructor congruence changes only that
 * metadata; the selected fields and result indices remain unchanged. */
static int value_family(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)arguments;
	struct ir_datatype_verifier *rules = state;
	const struct ir_term *original, *family, *label, *fields, *old_seal, *seal;
	if (premises[0].kind != IR_VALUE ||
		!ir_datatype_value_view(rules->data, premises[0].subject, &original, &label, &fields) ||
		!ir_datatype_type_view(rules->data, premises[0].classifier, &family, NULL) ||
		!ir_datatype_family_view(rules->data, original, &old_seal, NULL, NULL, NULL) ||
		!ir_datatype_family_view(rules->data, family, &seal, NULL, NULL, NULL) || old_seal != seal) return 0;
	const struct ir_term *value = ir_datatype_value(rules->data, family, label, fields);
	const struct ir_term *result = value ? ir_sequent_term(verifier,
		&(struct ir_sequent){IR_VALUE, premises[0].context, value, premises[0].classifier}) : NULL;
	conclusion->computation = result ? ir_conversion_guard(rules->conversion, result, original, family) : NULL;
	return conclusion->computation ? 2 : -1;
}

static int reduce(void *state, struct ir_graph *graph, const struct ir_term *term, struct ir_reduction *out)
{
	struct ir_datatype_verifier *rules = state;
	const struct ir_term *head, *a[6], *normal, *domain, *body;
	if (!ir_spine(term, 6, &head, a)) return 0;
	if (head == rules->constructor_check) {
		const struct ir_term *expected;
		if (!ir_conversion_normal(rules->conversion, a[4], &normal)) { out->argument = 4; return 2; }
		if (!ir_conversion_normal(rules->conversion, a[5], &expected)) { out->argument = 5; return 2; }
		if (ir_alpha_equal(normal, expected) != 1) return -1;
		const struct ir_term *value = ir_datatype_constructor(rules->data, a[1], a[2]);
		out->term = value ? ir_sequent_term(rules->verifier, &(struct ir_sequent){IR_COMPUTATION, a[0], value, a[3]}) : NULL;
		return out->term ? 1 : -1;
	}
	if (head != rules->schema_check) return 0;
	if (!ir_conversion_normal(rules->conversion, a[5], &normal)) { out->argument = 5; return 2; }
	if (!universe(rules, a[0]) ||
		!ir_label_view(a[3], IR_LABEL_CONSTRUCTOR) || a[4]->kind != IR_REFERENCE || a[4]->as.reference->kind != IR_BINDER) return -1;
	const struct ir_term *cursor = normal;
	while (ir_pi_view(rules->pi, cursor, &domain, NULL, &body)) {
		int occurs = ir_free_occurs(domain, a[4]->as.reference);
		if (occurs < 0 || (occurs && ir_datatype_position_read(rules->data, rules->pi, rules->cbpv,
			a[4]->as.reference, a[1], domain, NULL, NULL) != 1)) return -1;
		cursor = body;
	}
	const struct ir_term *parts[3];
	if (!ir_cbpv_view(rules->cbpv, IR_CBPV_F, cursor, parts) || parts[0] != rules->cbpv->total ||
		parts[1] != rules->cbpv->empty_effects) return -1;
	const struct ir_term *values;
	if (ir_datatype_self_indices(rules->data, rules->cbpv, a[4]->as.reference, a[1], parts[2], &values) != 1) return -1;
	const struct ir_term *row = ir_datatype_schema(rules->data, a[3], a[4]->as.reference, normal);
	const struct ir_term *class = apply(rules, rules->schema_class, 2, a);
	out->term = row && class ? ir_sequent_term(rules->verifier, &(struct ir_sequent){IR_LOCAL, a[2], row, class}) : NULL;
	(void)graph; return out->term ? 1 : -1;
}

struct ir_rule ir_datatype_verifier_rule(struct ir_datatype_verifier *rules)
{
	return (struct ir_rule){&control_owner, rules, reduce};
}

int ir_datatype_verifier_init(struct ir_datatype_verifier *rules, struct ir_datatypes *data,
	struct ir_pi_verifier *pi, struct ir_cbpv_verifier *cbpv)
{
	if (!pi->conversion || pi->conversion != cbpv->conversion || pi->conversion->verifier->active ||
		data->language != pi->conversion->verifier->language || pi->pi != cbpv->pi) return 0;
	*rules = (struct ir_datatype_verifier){.data = data, .pi = pi->pi, .cbpv = cbpv->cbpv,
		.verifier = pi->conversion->verifier, .conversion = pi->conversion};
	rules->signature_class = ir_language_intrinsic(data->language, "data_signature_v1", &class_owner);
	rules->schema_class = ir_language_intrinsic(data->language, "data_schema_v1", &class_owner);
	rules->schemas_class = ir_language_intrinsic(data->language, "data_schemas_v1", &class_owner);
	rules->schema_check = ir_language_intrinsic(data->language, "check_data_schema_v1", &control_owner);
	rules->constructor_check = ir_language_intrinsic(data->language, "check_data_constructor_v1", &control_owner);
	rules->captures_class = ir_language_intrinsic(data->language, "data_captures_class_v1", &class_owner);
	if (!rules->signature_class || !rules->schema_class || !rules->schemas_class || !rules->schema_check || !rules->constructor_check || !rules->captures_class) return 0;
	rules->signature = ir_verifier_register(rules->verifier, "proof_data_signature_v1", &proof_owner, 1, 1, rules, signature);
	rules->signature_push = ir_verifier_register(rules->verifier, "proof_data_signature_push_v1", &proof_owner, 3, 2, rules, signature_push);
	rules->signature_kind = ir_verifier_register(rules->verifier, "proof_data_signature_kind_v1", &proof_owner, 1, 1, rules, signature_kind);
	rules->schema = ir_verifier_register(rules->verifier, "proof_data_schema_v1", &proof_owner, 4, 2, rules, schema);
	rules->schemas_empty = ir_verifier_register(rules->verifier, "proof_data_schemas_empty_v1", &proof_owner, 1, 1, rules, schemas_empty);
	rules->schemas_push = ir_verifier_register(rules->verifier, "proof_data_schemas_push_v1", &proof_owner, 2, 2, rules, schemas_push);
	rules->relation_schemas = ir_verifier_register(rules->verifier, "proof_data_relation_schemas_v1", &proof_owner, 3, 2, rules, relation_schemas);
	rules->type = ir_verifier_register(rules->verifier, "proof_data_type_v1", &proof_owner, 2, 1, rules, type);
	rules->code = ir_verifier_register(rules->verifier, "proof_data_code_v1", &proof_owner, 2, 1, rules, code);
	rules->constructor = ir_verifier_register(rules->verifier, "proof_data_constructor_v1", &proof_owner, 4, 2, rules, constructor);
	rules->constructor_type = ir_verifier_register(rules->verifier, "proof_data_constructor_type_v1", &proof_owner, 3, 1, rules, constructor_type);
	rules->value_family = ir_verifier_register(rules->verifier, "proof_data_value_family_v1", &proof_owner, 1, 1, rules, value_family);
	rules->captures_empty = ir_verifier_register(rules->verifier, "proof_data_captures_empty_v1", &proof_owner, 1, 1, rules, captures_empty);
	rules->captures_push = ir_verifier_register(rules->verifier, "proof_data_captures_push_v1", &proof_owner, 2, 2, rules, captures_push);
	rules->capture = ir_verifier_register(rules->verifier, "proof_data_capture_v1", &proof_owner, 2, 2, rules, capture);
	return rules->signature && rules->signature_push && rules->signature_kind && rules->schema && rules->schemas_empty && rules->schemas_push && rules->type && rules->code && rules->constructor && rules->constructor_type && rules->value_family &&
		rules->relation_schemas && rules->captures_empty && rules->captures_push && rules->capture &&
		ir_verifier_compute(rules->verifier, ir_datatype_verifier_rule(rules));
}
