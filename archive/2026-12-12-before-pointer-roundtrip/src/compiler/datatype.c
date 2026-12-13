#include "datatype.h"
#include "compute.h"

static const char data_owner;

static const struct ir_term *apply(struct ir_datatypes *data, const struct ir_term *operation,
	size_t count, const struct ir_term *const *arguments)
{
	for (size_t i = 0; operation && i < count; ++i) operation = ir_application(data->language->graph, operation, arguments[i]);
	return operation;
}

int ir_datatypes_init(struct ir_datatypes *data, struct ir_language *language)
{
	*data = (struct ir_datatypes){.language = language};
	const char *names[] = {"data_indices_empty_v1", "data_schemas_empty_v1", "data_schemas_push_v1",
		"data_schema_row_v1", "data_family_v1", "data_type_v1", "data_constructor_v1",
		"data_constructor_build_v2", "data_value_v1", "data_arguments_empty_v1", "data_arguments_push_v1",
		"data_motive_v1", "data_branch_v1", "data_branches_empty_v1", "data_branches_push_v1",
		"data_induction_v1", "data_induction_fields_v1", "data_declaration_v3", "data_member_v1",
		"data_declaration_v1", "data_captures_empty_v1", "data_captures_push_v1", "data_captured_schemas_v1", "data_match_v1", "data_match_infer_v1", "data_constructor_path_v1", "data_indices_push_v1", "data_code_v1", "data_constructor_build_v1", "data_declaration_v2", "data_relation_schemas_v1", "data_scoped_relation_schemas_v1"};
	const struct ir_term **slots[] = {&data->indices_empty, &data->schemas_empty, &data->schemas_push,
		&data->schema_row, &data->family, &data->type, &data->constructor,
		&data->constructor_build, &data->value, &data->arguments_empty, &data->arguments_push,
		&data->motive, &data->branch, &data->branches_empty, &data->branches_push, &data->induction, &data->induction_fields,
		&data->declaration, &data->member, &data->legacy_declaration, &data->captures_empty,
		&data->captures_push, &data->captured_schemas, &data->match, &data->match_infer, &data->constructor_path, &data->indices_push, &data->code, &data->legacy_constructor_build, &data->legacy_declaration_v2, &data->relation_schemas, &data->scoped_relation_schemas};
	for (size_t i = 0; i < sizeof(slots)/sizeof(*slots); ++i) {
		*slots[i] = ir_language_intrinsic(language, names[i], &data_owner);
		if (!*slots[i]) return 0;
	}
	data->observation = ir_language_intrinsic(language, "data_observation_v1", &data_owner);
	data->observation_fields = ir_language_intrinsic(language, "data_observation_fields_v1", &data_owner);
	return data->observation && data->observation_fields;
}

const struct ir_term *ir_datatype_indices_push(struct ir_datatypes *data, const struct ir_term *domain,
	const struct ir_term *domain_bound, const struct ir_object *binder, const struct ir_term *tail)
{
	const struct ir_term *rest = ir_lambda(data->language->graph, binder, tail);
	return rest ? apply(data, data->indices_push, 3, (const struct ir_term *[]){domain, domain_bound, rest}) : NULL;
}

int ir_datatype_indices_view(const struct ir_datatypes *data, const struct ir_term *term,
	const struct ir_term **domain, const struct ir_term **domain_bound, const struct ir_object **binder,
	const struct ir_term **tail)
{
	const struct ir_term *head, *a[3];
	if (!ir_spine(term, 3, &head, a) || head != data->indices_push || a[2]->kind != IR_LAMBDA) return 0;
	if (domain) *domain = a[0];
	if (domain_bound) *domain_bound = a[1];
	if (binder) *binder = a[2]->as.lambda.binder;
	if (tail) *tail = a[2]->as.lambda.body;
	return 1;
}

const struct ir_term *ir_datatype_family(struct ir_datatypes *data, const struct ir_term *seal,
	const struct ir_term *universe, const struct ir_term *indices, const struct ir_term *schemas)
{
	return apply(data, data->family, 4, (const struct ir_term *[]){seal, universe, indices, schemas});
}

const struct ir_term *ir_datatype_type(struct ir_datatypes *data, const struct ir_term *family, const struct ir_term *indices)
{
	return apply(data, data->type, 2, (const struct ir_term *[]){family, indices});
}

const struct ir_term *ir_datatype_schema(struct ir_datatypes *data, const struct ir_term *label,
	const struct ir_object *self, const struct ir_term *constructor_type)
{
	const struct ir_term *body = ir_lambda(data->language->graph, self, constructor_type);
	return body ? apply(data, data->schema_row, 2, (const struct ir_term *[]){label, body}) : NULL;
}

const struct ir_term *ir_datatype_schemas_push(struct ir_datatypes *data, const struct ir_term *row, const struct ir_term *tail)
{
	return apply(data, data->schemas_push, 2, (const struct ir_term *[]){row, tail});
}

const struct ir_term *ir_datatype_branch(struct ir_datatypes *data, const struct ir_term *label, const struct ir_term *body)
{
	return apply(data, data->branch, 2, (const struct ir_term *[]){label, body});
}

int ir_datatype_branch_view(const struct ir_datatypes *data, const struct ir_term *term,
	const struct ir_term **label, const struct ir_term **body)
{
	const struct ir_term *head, *a[2];
	if (!ir_spine(term, 2, &head, a) || head != data->branch) return 0;
	if (label) *label = a[0];
	if (body) *body = a[1];
	return 1;
}

const struct ir_term *ir_datatype_match(struct ir_datatypes *data, const struct ir_term *value,
	const struct ir_term *motive, const struct ir_term *branches)
{
	return apply(data, data->match, 3, (const struct ir_term *[]){value, motive, branches});
}

const struct ir_term *ir_datatype_branches_push(struct ir_datatypes *data, const struct ir_term *branch, const struct ir_term *tail)
{
	return apply(data, data->branches_push, 2, (const struct ir_term *[]){branch, tail});
}

const struct ir_term *ir_datatype_captures_push(struct ir_datatypes *data, const struct ir_term *value, const struct ir_term *tail)
{
	return apply(data, data->captures_push, 2, (const struct ir_term *[]){value, tail});
}

const struct ir_term *ir_datatype_captured_schemas(struct ir_datatypes *data, const struct ir_term *captures, const struct ir_term *rows)
{
	return captures == data->captures_empty ? rows : apply(data, data->captured_schemas, 2,
		(const struct ir_term *[]){captures, rows});
}

int ir_datatype_captured_schemas_view(const struct ir_datatypes *data, const struct ir_term *term,
	const struct ir_term **captures, const struct ir_term **rows)
{
	const struct ir_term *head, *a[2];
	if (!ir_spine(term, 2, &head, a) || head != data->captured_schemas) return 0;
	if (captures) *captures = a[0];
	if (rows) *rows = a[1];
	return 1;
}

const struct ir_term *ir_datatype_schema_rows(const struct ir_datatypes *data, const struct ir_term *term)
{
	const struct ir_term *rows;
	if (ir_datatype_captured_schemas_view(data, term, NULL, &rows)) term = rows;
	const struct ir_term *family;
	if (!ir_datatype_relation_schemas_view(data, term, &family) &&
		!ir_datatype_scoped_relation_schemas_view(data, term, &family)) return term;
	const struct ir_term *description = ir_datatype_relation_description(data, family);
	if (!description || !ir_datatype_family_view(data, description, NULL, NULL, NULL, &rows)) return NULL;
	ir_datatype_captured_schemas_view(data, rows, NULL, &rows);
	return rows;
}

const struct ir_term *ir_datatype_relation_schemas(struct ir_datatypes *data, const struct ir_term *family)
{
	return apply(data, data->relation_schemas, 1, &family);
}

int ir_datatype_relation_schemas_view(const struct ir_datatypes *data, const struct ir_term *term,
	const struct ir_term **family)
{
	const struct ir_term *head, *original;
	if (!ir_spine(term, 1, &head, &original) || head != data->relation_schemas) return 0;
	if (family) *family = original;
	return 1;
}

const struct ir_term *ir_datatype_relation_description(const struct ir_datatypes *data, const struct ir_term *family)
{
	return data->relation_description ? data->relation_description(data->relation_state, family) : NULL;
}

const struct ir_term *ir_datatype_scoped_relation_schemas(struct ir_datatypes *data, const struct ir_term *action)
{
	return apply(data, data->scoped_relation_schemas, 1, &action);
}

int ir_datatype_scoped_relation_schemas_view(const struct ir_datatypes *data, const struct ir_term *term,
	const struct ir_term **action)
{
	const struct ir_term *head, *operand;
	if (!ir_spine(term, 1, &head, &operand) || head != data->scoped_relation_schemas) return 0;
	if (action) *action = operand;
	return 1;
}

const struct ir_term *ir_datatype_constructor(struct ir_datatypes *data, const struct ir_term *family, const struct ir_term *label)
{
	return apply(data, data->constructor, 2, (const struct ir_term *[]){family, label});
}

const struct ir_term *ir_datatype_value(struct ir_datatypes *data, const struct ir_term *family,
	const struct ir_term *label, const struct ir_term *arguments)
{
	return apply(data, data->value, 3, (const struct ir_term *[]){family, label, arguments});
}

const struct ir_term *ir_datatype_arguments_push(struct ir_datatypes *data, const struct ir_term *value, const struct ir_term *tail)
{
	return apply(data, data->arguments_push, 2, (const struct ir_term *[]){value, tail});
}

int ir_datatype_constructor_view(const struct ir_datatypes *data, const struct ir_term *term,
	const struct ir_term **family, const struct ir_term **label)
{
	const struct ir_term *head, *a[2];
	if (!ir_spine(term, 2, &head, a) || head != data->constructor) return 0;
	if (family) *family = a[0];
	if (label) *label = a[1];
	return 1;
}

int ir_datatype_value_view(const struct ir_datatypes *data, const struct ir_term *term,
	const struct ir_term **family, const struct ir_term **label, const struct ir_term **arguments)
{
	const struct ir_term *head, *a[3];
	if (!ir_spine(term, 3, &head, a) || head != data->value) return 0;
	if (family) *family = a[0];
	if (label) *label = a[1];
	if (arguments) *arguments = a[2];
	return 1;
}

int ir_datatype_arguments_view(const struct ir_datatypes *data, const struct ir_term *term,
	const struct ir_term **value, const struct ir_term **tail)
{
	const struct ir_term *head, *a[2];
	if (!ir_spine(term, 2, &head, a) || head != data->arguments_push) return 0;
	if (value) *value = a[0];
	if (tail) *tail = a[1];
	return 1;
}

const struct ir_term *ir_datatype_apply_arguments(struct ir_datatypes *data, const struct ir_term *function,
	const struct ir_term *arguments)
{
	while (function && arguments != data->arguments_empty) {
		const struct ir_term *value;
		if (!ir_datatype_arguments_view(data, arguments, &value, &arguments)) return NULL;
		function = ir_application(data->language->graph, function, value);
	}
	return function;
}

static const struct ir_term *reverse_list(struct ir_datatypes *data, const struct ir_term *push,
	const struct ir_term *list, const struct ir_term *empty)
{
	const struct ir_term *result = empty;
	while (list != empty) {
		const struct ir_term *head, *parts[2];
		if (!ir_spine(list, 2, &head, parts) || head != push) return NULL;
		list = parts[1];
		result = apply(data, push, 2, (const struct ir_term *[]){parts[0], result});
		if (!result) return NULL;
	}
	return result;
}

const struct ir_term *ir_datatype_arguments_reverse(struct ir_datatypes *data, const struct ir_term *list, const struct ir_term *empty)
{
	return reverse_list(data, data->arguments_push, list, empty);
}

const struct ir_term *ir_datatype_branches_reverse(struct ir_datatypes *data, const struct ir_term *list)
{
	return reverse_list(data, data->branches_push, list, data->branches_empty);
}

const struct ir_term *ir_datatype_arguments_append(struct ir_datatypes *data, const struct ir_term *list,
	const struct ir_term *empty, const struct ir_term *value)
{
	const struct ir_term *reversed = ir_datatype_arguments_reverse(data, list, empty);
	reversed = reversed ? ir_datatype_arguments_push(data, value, reversed) : NULL;
	return reversed ? ir_datatype_arguments_reverse(data, reversed, empty) : NULL;
}

const struct ir_term *ir_datatype_code(struct ir_datatypes *data, const struct ir_term *family, const struct ir_term *indices)
{
	const struct ir_term *signature;
	if (!ir_datatype_family_view(data, family, NULL, NULL, &signature, NULL)) return NULL;
	if (signature == data->indices_empty && indices == data->indices_empty) return ir_datatype_type(data, family, indices);
	return apply(data, data->code, 2, (const struct ir_term *[]){family, indices});
}

int ir_datatype_family_view(const struct ir_datatypes *data, const struct ir_term *term, const struct ir_term **seal,
	const struct ir_term **universe, const struct ir_term **indices, const struct ir_term **schemas)
{
	const struct ir_term *head, *arguments[4];
	if (!ir_spine(term, 4, &head, arguments) || head != data->family) return 0;
	if (seal) *seal = arguments[0];
	if (universe) *universe = arguments[1];
	if (indices) *indices = arguments[2];
	if (schemas) *schemas = arguments[3];
	return 1;
}

int ir_datatype_type_view(const struct ir_datatypes *data, const struct ir_term *term,
	const struct ir_term **family, const struct ir_term **indices)
{
	const struct ir_term *head, *arguments[2];
	if (!ir_spine(term, 2, &head, arguments) || head != data->type) return 0;
	if (family) *family = arguments[0];
	if (indices) *indices = arguments[1];
	return 1;
}

int ir_datatype_schema_view(const struct ir_datatypes *data, const struct ir_term *term,
	const struct ir_term **label, const struct ir_object **self, const struct ir_term **constructor_type)
{
	const struct ir_term *head, *arguments[2];
	if (!ir_spine(term, 2, &head, arguments) || head != data->schema_row || arguments[1]->kind != IR_LAMBDA) return 0;
	if (label) *label = arguments[0];
	if (self) *self = arguments[1]->as.lambda.binder;
	if (constructor_type) *constructor_type = arguments[1]->as.lambda.body;
	return 1;
}

int ir_datatype_schemas_view(const struct ir_datatypes *data, const struct ir_term *term,
	const struct ir_term **row, const struct ir_term **tail)
{
	const struct ir_term *head, *arguments[2];
	if (!ir_spine(term, 2, &head, arguments) || head != data->schemas_push) return 0;
	if (row) *row = arguments[0];
	if (tail) *tail = arguments[1];
	return 1;
}
