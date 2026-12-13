#include "datatype_relation.h"
#include "datatype_signature.h"
#include "datatype_induction.h"
#include "declaration.h"
#include "hott.h"
#include "memory.h"
#include "store.h"

#include <stdlib.h>
#include <string.h>

struct relation_column {
	struct ir_action_pair pair;
	const struct ir_object *source;
	const struct ir_term *bound;
	int recursive;
};

struct relation_description {
	struct ir_action_scope scope;
	struct ir_boundary *boundaries;
	size_t boundary_capacity;
	struct relation_column *columns;
	size_t count, capacity;
};

static void destroy(struct relation_description *description)
{
	free(description->boundaries); free(description->columns);
}

static int initialize(struct relation_description *description, struct ir_datatype_compute *owner,
	const struct ir_action_scope *scope)
{
	*description = (struct relation_description){.scope = scope ? *scope : (struct ir_action_scope){
		.hott = owner->cbpv->hott, .environment = owner->cbpv->hott->empty}};
	if (!description->scope.count) return 1;
	if (!ir_reserve((void **)&description->boundaries, &description->boundary_capacity,
		description->scope.count, sizeof(*description->boundaries))) return 0;
	memcpy(description->boundaries, scope->boundaries, scope->count * sizeof(*scope->boundaries));
	description->scope.boundaries = description->boundaries;
	return 1;
}

static int independent(const struct relation_description *description, const struct ir_term *term)
{
	for (size_t i = 0; i < description->count; ++i) {
		if (!description->columns[i].recursive) continue;
		int occurs = ir_free_occurs(term, description->columns[i].source);
		if (occurs) return 0;
	}
	return 1;
}

static struct relation_column *column(struct relation_description *description,
	const struct ir_object *source, const struct ir_term *domain, const struct ir_term *bound, int recursive)
{
	if (description->count == SIZE_MAX || description->scope.count == SIZE_MAX) { ir_memory_fail(); return NULL; }
	if (!ir_reserve((void **)&description->columns, &description->capacity,
		description->count + 1, sizeof(*description->columns))) return NULL;
	struct relation_column *field = &description->columns[description->count++];
	*field = (struct relation_column){.source = source, .bound = bound, .recursive = recursive};
	if (!ir_hott_pair(&description->scope, domain, &field->pair)) return NULL;
	if (!recursive) {
		if (!ir_reserve((void **)&description->boundaries, &description->boundary_capacity,
			description->scope.count + 1, sizeof(*description->boundaries))) return NULL;
		description->boundaries[description->scope.count++] = (struct ir_boundary){source,
			field->pair.values[0], field->pair.values[1], field->pair.values[2]};
		description->scope.boundaries = description->boundaries;
		description->scope.environment = ir_hott_boundary(description->scope.hott,
			description->scope.environment, field->pair.values[0], field->pair.values[1], field->pair.values[2]);
		if (!description->scope.environment) return NULL;
	}
	return field;
}

static const struct ir_term *signature(struct ir_datatype_compute *owner, const struct ir_term *family,
	const struct ir_term *indices, const struct ir_term *bound, const struct ir_action_scope *scope)
{
	struct ir_datatypes *data = owner->data;
	struct ir_graph *graph = data->language->graph;
	struct relation_description description;
	const struct ir_term *result = NULL, *domain, *level;
	const struct ir_object *binder;
	if (!initialize(&description, owner, scope)) goto done;
	while (indices != data->indices_empty) {
		if (!ir_datatype_indices_view(data, indices, &domain, &level, &binder, &indices) ||
			!ir_universe_level(level, NULL) || !column(&description, binder, domain, level, 0)) goto done;
	}
	const struct ir_term *endpoints[2];
	for (size_t side = 0; side < 2; ++side) {
		const struct ir_term *values = data->indices_empty;
		for (size_t i = description.count; values && i; --i)
			values = ir_datatype_arguments_push(data, description.columns[i - 1].pair.values[side], values);
		const struct ir_term *endpoint = scope ? ir_hott_endpoint(scope, family, side) : family;
		endpoints[side] = values && endpoint ? ir_datatype_type(data, endpoint, values) : NULL;
		if (!endpoints[side]) goto done;
	}
	result = data->indices_empty;
	for (size_t side = 2; result && side; --side) {
		binder = ir_object_create(graph, IR_BINDER, NULL, NULL);
		result = binder ? ir_datatype_indices_push(data, endpoints[side - 1], bound, binder, result) : NULL;
	}
	for (size_t i = description.count; result && i; --i) {
		struct relation_column *field = &description.columns[i - 1];
		for (size_t j = 3; result && j; --j)
			result = ir_datatype_indices_push(data, field->pair.domains[j - 1], field->bound,
				field->pair.binders[j - 1], result);
	}
done:
	destroy(&description); return result;
}

static const struct ir_term *index_triples(struct ir_datatype_compute *owner,
	const struct relation_description *description, const struct ir_term *indices)
{
	struct ir_datatypes *data = owner->data;
	const struct ir_term *reversed = data->indices_empty;
	while (indices != data->indices_empty) {
		const struct ir_term *value;
		if (!ir_datatype_arguments_view(data, indices, &value, &indices) || !independent(description, value)) return NULL;
		const struct ir_term *parts[] = {ir_hott_endpoint(&description->scope, value, 0),
			ir_hott_endpoint(&description->scope, value, 1), ir_hott_child(&description->scope, value)};
		for (size_t i = 0; i < 3; ++i) {
			if (!parts[i]) return NULL;
			reversed = ir_datatype_arguments_push(data, parts[i], reversed);
			if (!reversed) return NULL;
		}
	}
	return ir_datatype_arguments_reverse(data, reversed, data->indices_empty);
}

static const struct ir_term *relation_arguments(struct ir_datatype_compute *owner,
	const struct relation_description *description,
	const struct ir_term *indices, const struct ir_term *left, const struct ir_term *right)
{
	struct ir_datatypes *data = owner->data;
	const struct ir_term *values = index_triples(owner, description, indices);
	values = values ? ir_datatype_arguments_append(data, values, data->indices_empty, left) : NULL;
	values = values ? ir_datatype_arguments_append(data, values, data->indices_empty, right) : NULL;
	return values;
}

const struct ir_term *ir_datatype_relation_arguments(struct ir_datatype_compute *owner,
	const struct ir_action_scope *scope, const struct ir_term *indices,
	const struct ir_term *left, const struct ir_term *right)
{
	if (!scope || scope->hott != owner->cbpv->hott) return NULL;
	struct relation_description description = {.scope = *scope};
	return relation_arguments(owner, &description, indices, left, right);
}

static const struct ir_term *self_instance(struct ir_datatype_compute *owner,
	const struct relation_description *description, const struct ir_term *self,
	const struct ir_term *indices, const struct ir_term *left, const struct ir_term *right)
{
	const struct ir_term *values = relation_arguments(owner, description, indices, left, right);
	return values ? ir_datatype_code_apply(owner->data, owner->cbpv, self, values) : NULL;
}

static const struct ir_term *row(struct ir_datatype_compute *owner, const struct ir_term *family,
	const struct ir_term *indices, const struct ir_term *original, const struct ir_action_scope *scope)
{
	struct ir_datatypes *data = owner->data;
	struct ir_graph *graph = data->language->graph;
	const struct ir_term *label, *cursor, *domain, *tail, *result = NULL;
	const struct ir_object *source_self, *binder;
	if (!ir_datatype_schema_view(data, original, &label, &source_self, &cursor)) return NULL;
	const struct ir_object *key = ir_object_create(graph, IR_BINDER, NULL, NULL);
	const struct ir_term *self = key ? ir_reference(graph, key) : NULL;
	const struct ir_term *code = ir_datatype_code(data, family, data->indices_empty);
	struct relation_description description;
	if (!initialize(&description, owner, scope)) goto done;
	if (!self || !code) goto done;
	while (ir_pi_view(owner->pi, cursor, &domain, &binder, &tail)) {
		int recursive = ir_free_occurs(domain, source_self);
		const struct ir_term *recursive_indices = NULL;
		if (recursive < 0 || !independent(&description, domain) ||
			(recursive && ir_datatype_self_indices(data, owner->cbpv, source_self, indices, domain, &recursive_indices) != 1)) goto done;
		const struct ir_term *instantiated = ir_substitute(graph, domain, 1, &(struct ir_binding){source_self, code});
		struct relation_column *field = instantiated ? column(&description, binder, instantiated, NULL, recursive) : NULL;
		if (!field) goto done;
		if (recursive) {
			field->pair.domains[2] = self_instance(owner, &description, self, recursive_indices,
				field->pair.values[0], field->pair.values[1]);
			if (!field->pair.domains[2]) goto done;
		}
		cursor = tail;
	}
	const struct ir_term *parts[3], *result_indices;
	if (!ir_cbpv_view(owner->cbpv, IR_CBPV_F, cursor, parts) || parts[0] != owner->cbpv->total ||
		parts[1] != owner->cbpv->empty_effects ||
		ir_datatype_self_indices(data, owner->cbpv, source_self, indices, parts[2], &result_indices) != 1) goto done;
	const struct ir_term *endpoints[2];
	for (size_t side = 0; side < 2; ++side) {
		const struct ir_term *arguments = data->arguments_empty;
		for (size_t i = description.count; arguments && i; --i)
			arguments = ir_datatype_arguments_push(data, description.columns[i - 1].pair.values[side], arguments);
		const struct ir_term *endpoint = scope ? ir_hott_endpoint(scope, family, side) : family;
		endpoints[side] = arguments && endpoint ? ir_datatype_value(data, endpoint, label, arguments) : NULL;
		if (!endpoints[side]) goto done;
	}
	result = self_instance(owner, &description, self, result_indices, endpoints[0], endpoints[1]);
	result = result ? ir_cbpv_apply(owner->cbpv, IR_CBPV_F, 3,
		(const struct ir_term *[]){owner->cbpv->total, owner->cbpv->empty_effects, result}) : NULL;
	for (size_t i = description.count; result && i; --i) {
		struct ir_action_pair *pair = &description.columns[i - 1].pair;
		result = ir_pi_telescope(owner->pi, 0, 3, pair->domains, pair->binders, result);
	}
	result = result ? ir_datatype_schema(data, label, key, result) : NULL;
done:
	destroy(&description); return result;
}

static const struct ir_term *expand(struct ir_datatype_compute *owner, const struct ir_term *family,
	const struct ir_action_scope *scope)
{
	struct ir_datatypes *data = owner->data;
	const struct ir_term *seal, *bound, *indices, *schemas;
	if (!owner->cbpv->hott || !ir_datatype_family_view(data, family, &seal, &bound, &indices, &schemas) ||
		!ir_declaration_view(seal) || !ir_universe_level(bound, NULL)) return NULL;
	const struct ir_term *result = NULL, **rows = NULL;
	size_t count = 0, capacity = 0;
	const struct ir_term *paired = signature(owner, family, indices, bound, scope);
	if (!paired) goto done;
	schemas = ir_datatype_schema_rows(data, schemas);
	while (schemas != data->schemas_empty) {
		const struct ir_term *original;
		if (!ir_datatype_schemas_view(data, schemas, &original, &schemas)) goto done;
		if (count == SIZE_MAX) { ir_memory_fail(); goto done; }
		if (!ir_reserve((void **)&rows, &capacity, count + 1, sizeof(*rows))) goto done;
		rows[count] = row(owner, family, indices, original, scope);
		if (!rows[count++]) goto done;
	}
	schemas = data->schemas_empty;
	for (size_t i = count; schemas && i; --i) schemas = ir_datatype_schemas_push(data, rows[i - 1], schemas);
	result = schemas ? ir_datatype_family(data, seal, bound, paired, schemas) : NULL;
done:
	free(rows); return result;
}

static const struct ir_term *description(void *state, const struct ir_term *family)
{
	struct ir_datatype_compute *owner = state;
	if (ir_datatype_family_view(owner->data, family, NULL, NULL, NULL, NULL)) return expand(owner, family, NULL);
	struct ir_action_scope scope; struct ir_boundary *storage = NULL;
	int status = ir_hott_action_scope(owner->cbpv->hott, family, &scope, &storage);
	if (status != 1 || scope.left || scope.right) { free(storage); return NULL; }
	const struct ir_term *result = scope.count ? ir_datatype_relation_description_scoped(owner, &scope) : expand(owner, scope.body, NULL);
	free(storage); return result;
}

const struct ir_term *ir_datatype_relation_description_scoped(struct ir_datatype_compute *owner,
	const struct ir_action_scope *scope)
{
	if (!scope || !scope->hott || scope->hott != owner->cbpv->hott || scope->left || scope->right ||
		!scope->body || !scope->environment || (scope->count && !scope->boundaries)) return NULL;
	for (size_t i = 0; i < scope->count; ++i) {
		const struct ir_boundary *entry = &scope->boundaries[i];
		if (!entry->binder || entry->binder->kind != IR_BINDER || !entry->left || !entry->right || !entry->witness) return NULL;
	}
	struct ir_datatypes *data = owner->data;
	const struct ir_term *relation = expand(owner, scope->body, scope), *seal, *bound, *indices, *rows;
	if (!relation || !ir_datatype_family_view(data, relation, &seal, &bound, &indices, &rows)) return NULL;
	const struct ir_term *captures = data->captures_empty;
	for (size_t i = scope->count; captures && i; --i) {
		const struct ir_boundary *entry = &scope->boundaries[i - 1];
		int occurs = ir_free_occurs(scope->body, entry->binder);
		if (occurs < 0) return NULL;
		if (!occurs) continue;
		const struct ir_term *values[] = {entry->left, entry->right, entry->witness};
		for (size_t j = 3; captures && j; --j)
			captures = ir_datatype_captures_push(data, values[j - 1], captures);
	}
	for (size_t side = 2; captures && side; --side) {
		const struct ir_term *family = ir_hott_endpoint(scope, scope->body, side - 1);
		const struct ir_term *code = family ? ir_datatype_code(data, family, data->indices_empty) : NULL;
		captures = code ? ir_datatype_captures_push(data, code, captures) : NULL;
	}
	rows = captures ? ir_datatype_captured_schemas(data, captures, rows) : NULL;
	return rows ? ir_datatype_family(data, seal, bound, indices, rows) : NULL;
}

int ir_datatype_relation_init(struct ir_datatype_compute *owner)
{
	if (owner->data->relation_description || owner->data->relation_state) return 0;
	owner->data->relation_description = description;
	owner->data->relation_state = owner;
	return 1;
}

const struct ir_term *ir_datatype_relation(struct ir_datatype_compute *owner, const struct ir_term *family)
{
	const struct ir_term *expanded = description(owner, family), *seal, *bound, *signature;
	if (!expanded || !ir_datatype_family_view(owner->data, expanded, &seal, &bound, &signature, NULL)) return NULL;
	const struct ir_term *schemas = ir_datatype_relation_schemas(owner->data, family);
	return schemas ? ir_datatype_family(owner->data, seal, bound, signature, schemas) : NULL;
}

int ir_datatype_relation_origin(struct ir_datatype_compute *owner, const struct ir_term *relation,
	const struct ir_term **family)
{
	const struct ir_term *seal, *schemas, *original, *original_seal;
	if (!ir_datatype_family_view(owner->data, relation, &seal, NULL, NULL, &schemas) ||
		!ir_datatype_relation_schemas_view(owner->data, schemas, &original) ||
		!ir_datatype_family_view(owner->data, original, &original_seal, NULL, NULL, NULL) ||
		!ir_declaration_view(original_seal)) return 0;
	int same = ir_alpha_equal(seal, original_seal);
	if (same == 1 && family) *family = original;
	return same;
}

const struct ir_term *ir_datatype_relation_diagonal(struct ir_datatype_compute *owner,
	const struct ir_term *relation, const struct ir_term *indices, const struct ir_term *value)
{
	if (!owner->cbpv->hott) return NULL;
	struct relation_description description = {.scope = {.hott = owner->cbpv->hott,
		.environment = owner->cbpv->hott->empty}};
	const struct ir_term *code = ir_datatype_code(owner->data, relation, owner->data->indices_empty);
	return code ? self_instance(owner, &description, code, indices, value, value) : NULL;
}

struct reflexivity_index {
	const struct ir_term *domain, *value, *motive_value;
	const struct ir_object *binder, *motive_binder;
};

const struct ir_term *ir_datatype_relation_reflexivity(struct ir_datatype_compute *owner,
	const struct ir_term *family, const struct ir_term *relation)
{
	struct ir_datatypes *data = owner->data;
	struct ir_graph *graph = data->language->graph;
	const struct ir_term *signature, *schemas;
	if (!owner->cbpv->hott || !ir_datatype_family_view(data, family, NULL, NULL, &signature, &schemas)) return NULL;
	struct reflexivity_index *fields = NULL;
	size_t count = 0, capacity = 0;
	const struct ir_term *result = NULL, *domain, *tail;
	const struct ir_object *original;
	while (signature != data->indices_empty) {
		if (!ir_datatype_indices_view(data, signature, &domain, NULL, &original, &tail)) goto done;
		if (count == SIZE_MAX) { ir_memory_fail(); goto done; }
		if (!ir_reserve((void **)&fields, &capacity, count + 1, sizeof(*fields))) goto done;
		struct reflexivity_index *field = &fields[count++];
		*field = (struct reflexivity_index){.domain = domain};
		field->binder = ir_object_create(graph, IR_BINDER, NULL, NULL);
		field->motive_binder = ir_object_create(graph, IR_BINDER, NULL, NULL);
		field->value = field->binder ? ir_reference(graph, field->binder) : NULL;
		field->motive_value = field->motive_binder ? ir_reference(graph, field->motive_binder) : NULL;
		if (!field->value || !field->motive_value) goto done;
		signature = ir_substitute(graph, tail, 1, &(struct ir_binding){original, field->value});
		if (!signature) goto done;
	}
	const struct ir_term *indices = data->indices_empty, *motive_indices = data->indices_empty;
	for (size_t i = count; indices && motive_indices && i; --i) {
		indices = ir_datatype_arguments_push(data, fields[i - 1].value, indices);
		motive_indices = ir_datatype_arguments_push(data, fields[i - 1].motive_value, motive_indices);
	}
	const struct ir_object *value_key = ir_object_create(graph, IR_BINDER, NULL, NULL);
	const struct ir_object *motive_key = ir_object_create(graph, IR_BINDER, NULL, NULL);
	const struct ir_term *value = value_key ? ir_reference(graph, value_key) : NULL;
	const struct ir_term *motive_value = motive_key ? ir_reference(graph, motive_key) : NULL;
	const struct ir_term *motive = motive_indices && motive_value ?
		ir_datatype_relation_diagonal(owner, relation, motive_indices, motive_value) : NULL;
	motive = motive ? ir_cbpv_apply(owner->cbpv, IR_CBPV_F, 3,
		(const struct ir_term *[]){owner->cbpv->total, owner->cbpv->empty_effects, motive}) : NULL;
	motive = motive ? ir_lambda(graph, motive_key, motive) : NULL;
	for (size_t i = count; motive && i; --i) motive = ir_lambda(graph, fields[i - 1].motive_binder, motive);
	if (!indices || !value || !motive) goto done;
	const struct ir_term *branches = data->branches_empty;
	schemas = ir_datatype_schema_rows(data, schemas);
	while (schemas != data->schemas_empty) {
		const struct ir_term *schema, *label;
		if (!ir_datatype_schemas_view(data, schemas, &schema, &schemas) ||
			!ir_datatype_schema_view(data, schema, &label, NULL, NULL)) goto done;
		const struct ir_term *body = ir_datatype_branch_diagonal(owner, family, label, motive, relation);
		const struct ir_term *branch = body ? ir_datatype_branch(data, label, body) : NULL;
		branches = branch ? ir_datatype_branches_push(data, branch, branches) : NULL;
		if (!branches) goto done;
	}
	branches = ir_datatype_branches_reverse(data, branches);
	result = branches ? ir_datatype_induction(data, family, motive, branches, value) : NULL;
	const struct ir_term *type = ir_datatype_type(data, family, indices);
	result = result && type ? ir_typed_lambda(owner->pi, type, value_key, result) : NULL;
	for (size_t i = count; result && i; --i)
		result = ir_typed_lambda(owner->pi, fields[i - 1].domain, fields[i - 1].binder, result);
done:
	free(fields); return result;
}

const struct ir_term *ir_datatype_relation_eliminate(struct ir_datatype_compute *owner,
	const struct ir_term *family, const struct ir_term *motive,
	const struct ir_term *branches, const struct ir_term *value)
{
	struct ir_datatypes *data = owner->data;
	struct ir_graph *graph = data->language->graph;
	const struct ir_term *signature;
	if (!owner->cbpv->hott || !ir_datatype_family_view(data, family, NULL, NULL, &signature, NULL)) return NULL;
	const struct ir_term *reversed = data->indices_empty;
	while (signature != data->indices_empty) {
		if (!ir_datatype_indices_view(data, signature, NULL, NULL, NULL, &signature)) return NULL;
		const struct ir_object *key = ir_object_create(graph, IR_BINDER, NULL, NULL);
		const struct ir_term *index = key ? ir_reference(graph, key) : NULL;
		reversed = index ? ir_datatype_arguments_push(data, index, reversed) : NULL;
		if (!reversed) return NULL;
	}
	const struct ir_term *indices = ir_datatype_arguments_reverse(data, reversed, data->indices_empty);
	const struct ir_object *key = ir_object_create(graph, IR_BINDER, NULL, NULL);
	const struct ir_term *z = key ? ir_reference(graph, key) : NULL;
	struct ir_action_scope scope = {.hott = owner->cbpv->hott, .environment = owner->cbpv->hott->empty};
	const struct ir_term *arguments = indices && z ? ir_datatype_relation_arguments(owner, &scope, indices, z, z) : NULL;
	const struct ir_term *witness = z ? ir_hott_act(scope.hott, z) : NULL;
	const struct ir_term *diagonal = arguments && witness ? ir_datatype_motive_instance(data, motive, arguments, witness) : NULL;
	diagonal = diagonal ? ir_lambda(graph, key, diagonal) : NULL;
	while (diagonal && reversed != data->indices_empty) {
		const struct ir_term *index;
		if (!ir_datatype_arguments_view(data, reversed, &index, &reversed) || index->kind != IR_REFERENCE) return NULL;
		diagonal = ir_lambda(graph, index->as.reference, diagonal);
	}
	if (!diagonal) return NULL;
	const struct ir_term *result = data->branches_empty;
	while (branches != data->branches_empty) {
		const struct ir_term *head, *entry[2], *parts[2];
		if (!ir_spine(branches, 2, &head, entry) || head != data->branches_push ||
			!ir_spine(entry[0], 2, &head, parts) || head != data->branch) return NULL;
		const struct ir_term *body = ir_datatype_branch_diagonal_elimination(owner, family, parts[0], diagonal, parts[1]);
		const struct ir_term *row = body ? ir_datatype_branch(data, parts[0], body) : NULL;
		result = row ? ir_datatype_branches_push(data, row, result) : NULL;
		if (!result) return NULL;
		branches = entry[1];
	}
	result = ir_datatype_branches_reverse(data, result);
	return result ? ir_datatype_induction(data, family, diagonal, result, value) : NULL;
}
