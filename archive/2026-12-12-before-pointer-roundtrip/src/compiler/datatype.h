#ifndef __DATATYPE_H__
#define __DATATYPE_H__

#include "language.h"

/* Inert datatype descriptions. Seals, universes, signatures and schemas are
 * ordinary operands; construction/decoding establishes no formation proof. */
struct ir_datatypes {
	struct ir_language *language;
	const struct ir_term *indices_empty, *schemas_empty, *schemas_push, *schema_row, *family, *type;
	const struct ir_term *constructor, *constructor_build, *value, *arguments_empty, *arguments_push;
	const struct ir_term *motive, *branch, *branches_empty, *branches_push, *induction, *induction_fields;
	const struct ir_term *declaration, *member, *match, *match_infer;
	const struct ir_term *legacy_declaration, *captures_empty, *captures_push, *captured_schemas;
	const struct ir_term *constructor_path;
	const struct ir_term *indices_push;
	const struct ir_term *code, *legacy_constructor_build;
	const struct ir_term *legacy_declaration_v2;
	const struct ir_term *relation_schemas, *scoped_relation_schemas;
	const struct ir_term *observation, *observation_fields;
	/* Borrowed local descriptor owner. Expansion constructs ordinary IR only;
	 * it performs no evaluation, checking or private result caching. */
	void *relation_state;
	const struct ir_term *(*relation_description)(void *, const struct ir_term *family);
};
int ir_datatypes_init(struct ir_datatypes *, struct ir_language *);
const struct ir_term *ir_datatype_indices_push(struct ir_datatypes *, const struct ir_term *domain,
	const struct ir_term *domain_bound, const struct ir_object *binder, const struct ir_term *tail);
int ir_datatype_indices_view(const struct ir_datatypes *, const struct ir_term *,
	const struct ir_term **domain, const struct ir_term **domain_bound, const struct ir_object **binder,
	const struct ir_term **tail);
const struct ir_term *ir_datatype_family(struct ir_datatypes *, const struct ir_term *seal,
	const struct ir_term *universe, const struct ir_term *indices, const struct ir_term *schemas);
const struct ir_term *ir_datatype_type(struct ir_datatypes *, const struct ir_term *family, const struct ir_term *indices);
const struct ir_term *ir_datatype_schema(struct ir_datatypes *, const struct ir_term *label,
	const struct ir_object *self, const struct ir_term *constructor_type);
const struct ir_term *ir_datatype_schemas_push(struct ir_datatypes *, const struct ir_term *row, const struct ir_term *tail);
const struct ir_term *ir_datatype_branch(struct ir_datatypes *, const struct ir_term *label, const struct ir_term *body);
int ir_datatype_branch_view(const struct ir_datatypes *, const struct ir_term *, const struct ir_term **label,
	const struct ir_term **body);
const struct ir_term *ir_datatype_match(struct ir_datatypes *, const struct ir_term *value,
	const struct ir_term *motive, const struct ir_term *branches);
const struct ir_term *ir_datatype_branches_push(struct ir_datatypes *, const struct ir_term *branch, const struct ir_term *tail);
const struct ir_term *ir_datatype_branches_reverse(struct ir_datatypes *, const struct ir_term *);
const struct ir_term *ir_datatype_constructor(struct ir_datatypes *, const struct ir_term *family, const struct ir_term *label);
const struct ir_term *ir_datatype_value(struct ir_datatypes *, const struct ir_term *family,
	const struct ir_term *label, const struct ir_term *arguments);
const struct ir_term *ir_datatype_arguments_push(struct ir_datatypes *, const struct ir_term *value, const struct ir_term *tail);
const struct ir_term *ir_datatype_apply_arguments(struct ir_datatypes *, const struct ir_term *function,
	const struct ir_term *arguments);
const struct ir_term *ir_datatype_arguments_reverse(struct ir_datatypes *, const struct ir_term *list, const struct ir_term *empty);
const struct ir_term *ir_datatype_arguments_append(struct ir_datatypes *, const struct ir_term *list,
	const struct ir_term *empty, const struct ir_term *value);
const struct ir_term *ir_datatype_code(struct ir_datatypes *, const struct ir_term *family, const struct ir_term *indices);
int ir_datatype_constructor_view(const struct ir_datatypes *, const struct ir_term *, const struct ir_term **family,
	const struct ir_term **label);
int ir_datatype_value_view(const struct ir_datatypes *, const struct ir_term *, const struct ir_term **family,
	const struct ir_term **label, const struct ir_term **arguments);
int ir_datatype_arguments_view(const struct ir_datatypes *, const struct ir_term *, const struct ir_term **value,
	const struct ir_term **tail);
int ir_datatype_family_view(const struct ir_datatypes *, const struct ir_term *, const struct ir_term **seal,
	const struct ir_term **universe, const struct ir_term **indices, const struct ir_term **schemas);
int ir_datatype_type_view(const struct ir_datatypes *, const struct ir_term *, const struct ir_term **family,
	const struct ir_term **indices);
int ir_datatype_schema_view(const struct ir_datatypes *, const struct ir_term *, const struct ir_term **label,
	const struct ir_object **self, const struct ir_term **constructor_type);
int ir_datatype_schemas_view(const struct ir_datatypes *, const struct ir_term *, const struct ir_term **row,
	const struct ir_term **tail);
/* Captures stay in family identity; row lookup only projects their schemas.
 * Construction/decoding establishes no capture typing or formation. */
const struct ir_term *ir_datatype_captures_push(struct ir_datatypes *, const struct ir_term *value, const struct ir_term *tail);
const struct ir_term *ir_datatype_captured_schemas(struct ir_datatypes *, const struct ir_term *captures, const struct ir_term *rows);
int ir_datatype_captured_schemas_view(const struct ir_datatypes *, const struct ir_term *, const struct ir_term **captures, const struct ir_term **rows);
const struct ir_term *ir_datatype_schema_rows(const struct ir_datatypes *, const struct ir_term *);
const struct ir_term *ir_datatype_relation_schemas(struct ir_datatypes *, const struct ir_term *family);
int ir_datatype_relation_schemas_view(const struct ir_datatypes *, const struct ir_term *, const struct ir_term **family);
const struct ir_term *ir_datatype_scoped_relation_schemas(struct ir_datatypes *, const struct ir_term *action);
int ir_datatype_scoped_relation_schemas_view(const struct ir_datatypes *, const struct ir_term *, const struct ir_term **action);
const struct ir_term *ir_datatype_relation_description(const struct ir_datatypes *, const struct ir_term *family);

#endif
