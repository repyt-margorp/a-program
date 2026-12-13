#include "lower.h"
#include "datatype_induction.h"
#include "declaration.h"
#include "memory.h"

#include <stdlib.h>
#include <string.h>

static const char *const names[] = {
	"lambda", "application", "variable", "return", "thunk", "force", "extract", "bind",
	"value", "constructor", "constructor_build", "induction", "observation", "code", "type", "nominal", "unknown"
};

static void *allocate(struct nc_program *p, size_t count, size_t size)
{
	if (size && count > SIZE_MAX / size) { p->error = "description size overflow"; return NULL; }
	void *result = ir_graph_allocate(p->scratch, count * size);
	if (!result) p->error = "description allocation failure";
	else memset(result, 0, count * size);
	return result;
}

static size_t identity(struct nc_program *p, const struct ir_object *object)
{
	struct ir_entry *old = ir_table_find(&p->objects, object, NULL, 0);
	if (old && old->first) return *(const size_t *)old->value;
	size_t *id = allocate(p, 1, sizeof(*id));
	if (!id || p->identity_count == SIZE_MAX) return 0;
	*id = ++p->identity_count;
	return ir_table_put(&p->objects, object, NULL, 0, id) ? *id : 0;
}

static size_t label_id(struct nc_program *p, const struct ir_term *label)
{
	const char *name = ir_label_view(label, IR_LABEL_CONSTRUCTOR);
	if (!name) return 0;
	for (size_t i = 0; i < p->label_count; ++i) if (!strcmp(p->labels[i], name)) return i + 1;
	if (!ir_reserve((void **)&p->labels, &p->label_capacity, p->label_count + 1, sizeof(*p->labels))) return 0;
	p->labels[p->label_count++] = name; return p->label_count;
}

static size_t family_id(struct nc_program *p, const struct ir_term *family)
{
	const struct ir_term *seal;
	if (!ir_datatype_family_view(&p->data, family, &seal, NULL, NULL, NULL) || !ir_declaration_view(seal) ||
		!ir_table_put(&p->families, seal->as.reference, NULL, 0, seal)) return 0;
	return identity(p, seal->as.reference);
}

static struct nc_node *node(struct nc_program *p, const struct ir_term *term)
{
	if (!term) return NULL;
	struct ir_entry *old = ir_table_find(&p->terms, term, NULL, 0);
	if (old && old->first) return (struct nc_node *)old->value;
	struct nc_node *result = allocate(p, 1, sizeof(*result));
	if (!result || !ir_reserve((void **)&p->nodes, &p->capacity, p->count + 1, sizeof(*p->nodes))) return NULL;
	result->term = term; result->id = p->count;
	p->nodes[p->count++] = result;
	return ir_table_put(&p->terms, term, NULL, 0, result) ? result : NULL;
}

static int children(struct nc_program *p, struct nc_node *n, size_t count, const struct ir_term *const *terms)
{
	n->children = count ? allocate(p, count, sizeof(*n->children)) : NULL; n->count = count;
	if (count && !n->children) return 0;
	for (size_t i = 0; i < count; ++i) if (!(n->children[i] = node(p, terms[i]))) return 0;
	return 1;
}

static int arguments(struct nc_program *p, struct nc_node *n, const struct ir_term *list)
{
	const struct ir_term *cursor = list, *value; size_t count = 0;
	while (cursor != p->data.arguments_empty) {
		if (!ir_datatype_arguments_view(&p->data, cursor, &value, &cursor) || count == SIZE_MAX) return 0;
		++count;
	}
	n->count = count; n->children = count ? allocate(p, count, sizeof(*n->children)) : NULL;
	if (count && !n->children) return 0;
	for (size_t i = 0; i < count; ++i) {
		if (!ir_datatype_arguments_view(&p->data, list, &value, &list) || !(n->children[i] = node(p, value))) return 0;
	}
	return 1;
}

static int cases(struct nc_program *p, struct nc_node *n, const struct ir_term *family, const struct ir_term *rows)
{
	const struct ir_term *cursor = rows, *head, *a[2]; size_t count = 0;
	while (cursor != p->data.branches_empty) {
		if (!ir_spine(cursor, 2, &head, a) || head != p->data.branches_push || count == SIZE_MAX) return 0;
		++count; cursor = a[1];
	}
	n->cases = count ? allocate(p, count, sizeof(*n->cases)) : NULL; n->case_count = count;
	if (count && !n->cases) return 0;
	const struct ir_object *recursive = ir_object_create(p->scratch, IR_BINDER, NULL, NULL);
	const struct ir_term *recur = recursive ? ir_reference(p->scratch, recursive) : NULL;
	n->binder = recursive ? identity(p, recursive) : 0;
	if (!recur || !n->binder) return 0;
	for (size_t j = 0; j < count; ++j) {
		const struct ir_term *label, *body;
		if (!ir_spine(rows, 2, &head, a) || head != p->data.branches_push ||
			!ir_datatype_branch_view(&p->data, a[0], &label, &body)) return 0;
		rows = a[1]; struct nc_case *branch = &n->cases[j];
		branch->label = label_id(p, label); branch->body = node(p, body);
		struct ir_datatype_branch_description description = {0};
		int result = ir_datatype_describe_branch(&p->compute, family, label, NULL, 1, &description);
		if (result == 1) {
			branch->count = description.count;
			branch->fields = description.count ? allocate(p, description.count, sizeof(*branch->fields)) : NULL;
			if (description.count && !branch->fields) result = 0;
		}
		for (size_t i = 0; result == 1 && i < description.count; ++i) {
			const struct ir_datatype_branch_field *field = &description.fields[i];
			branch->fields[i].binder = identity(p, field->binder);
			if (!branch->fields[i].binder) { result = 0; break; }
			if (!field->position.value) continue;
			++p->recursive_fields; branch->fields[i].pointwise = field->position.count;
			if (field->position.count) ++p->pointwise_fields;
			if (field->position.count > p->max_pointwise_arity) p->max_pointwise_arity = field->position.count;
			/* The same positive-position owner used by native induction builds
			 * the field's pointwise call. A free recursor binder keeps this
			 * finite; the target binds it to the compiled recursion function. */
			const struct ir_term *ih = ir_application(p->scratch, recur, field->position.value);
			ih = ih ? ir_datatype_position_abstract(&p->pi, &field->position, ih, 1) : NULL;
			ih = ih ? ir_cbpv_apply(&p->cbpv, IR_CBPV_THUNK, 1, &ih) : NULL;
			branch->fields[i].ih = ih ? node(p, ih) : NULL;
			if (!branch->fields[i].ih) result = 0;
		}
		ir_datatype_branch_description_destroy(&description);
		if (result != 1 || !branch->label || !branch->body) return 0;
		++p->branch_count;
	}
	return 1;
}

static int expand(struct nc_program *p, struct nc_node *n)
{
	const struct ir_term *term = n->term, *head, *a[4], *family, *label, *fields, *body;
	const struct ir_object *binder;
	if (ir_typed_lambda_view(&p->pi, term, NULL, &binder, &body) || term->kind == IR_LAMBDA) {
		if (term->kind == IR_LAMBDA) { binder = term->as.lambda.binder; body = term->as.lambda.body; }
		n->form = NC_LAMBDA; n->binder = identity(p, binder);
		return n->binder && children(p, n, 1, &body);
	}
	static const enum ir_cbpv_form forms[] = {IR_CBPV_RETURN, IR_CBPV_THUNK, IR_CBPV_FORCE, IR_CBPV_EXTRACT, IR_CBPV_BIND};
	static const enum nc_form outputs[] = {NC_RETURN, NC_THUNK, NC_FORCE, NC_EXTRACT, NC_BIND};
	for (size_t i = 0; i < sizeof(forms) / sizeof(*forms); ++i) if (ir_cbpv_view(&p->cbpv, forms[i], term, a)) {
		n->form = outputs[i]; return children(p, n, ir_cbpv_arity(forms[i]), a);
	}
	if (ir_datatype_value_view(&p->data, term, &family, &label, &fields)) {
		n->form = NC_VALUE; n->family = family_id(p, family); n->label = label_id(p, label);
		return n->family && n->label && arguments(p, n, fields);
	}
	if (ir_datatype_constructor_view(&p->data, term, &family, &label)) {
		n->form = NC_CONSTRUCTOR; n->family = family_id(p, family); n->label = label_id(p, label);
		return n->family && n->label && ir_datatype_branch_arity(&p->compute, family, label, &n->arity);
	}
	if (ir_spine(term, 4, &head, a) && head == p->data.constructor_build) {
		n->form = NC_CONSTRUCTOR_BUILD; return arguments(p, n, a[3]);
	}
	if (ir_spine(term, 4, &head, a) && (head == p->data.induction || head == p->data.observation)) {
		n->form = head == p->data.induction ? NC_INDUCTION : NC_OBSERVATION; n->family = family_id(p, a[0]);
		return n->family && children(p, n, 1, &a[3]) && cases(p, n, a[0], a[2]);
	}
	if (ir_spine(term, 2, &head, a) && head == p->data.code) { n->form = NC_CODE; return arguments(p, n, a[1]); }
	if (ir_universe_level(term, NULL) || ir_pi_view(&p->pi, term, NULL, NULL, NULL) ||
		ir_cbpv_view(&p->cbpv, IR_CBPV_F, term, NULL) || ir_cbpv_view(&p->cbpv, IR_CBPV_U, term, NULL) ||
		ir_datatype_type_view(&p->data, term, NULL, NULL)) { n->form = NC_TYPE; return 1; }
	if (term->kind == IR_APPLICATION) {
		n->form = NC_APPLICATION;
		return children(p, n, 2, (const struct ir_term *[]){term->as.application.function, term->as.application.argument});
	}
	if (term->kind != IR_REFERENCE) return 0;
	if (term->as.reference->kind == IR_BINDER) { n->form = NC_VARIABLE; n->binder = identity(p, term->as.reference); return n->binder != 0; }
	if (ir_declaration_view(term)) { n->form = NC_NOMINAL; n->binder = identity(p, term->as.reference); return n->binder != 0; }
	n->form = NC_UNKNOWN; return 1;
}

int nc_program_init(struct nc_program *p, struct ir_runtime *r)
{
	*p = (struct nc_program){0}; p->scratch = ir_graph_create();
	if (!p->scratch) return 0;
	p->language = r->language; p->language.graph = p->scratch;
	p->pi = r->pi; p->pi.language = &p->language;
	p->cbpv = r->cbpv; p->cbpv.language = &p->language;
	p->data = r->datatypes; p->data.language = &p->language;
	p->data.relation_state = NULL; p->data.relation_description = NULL;
	p->compute = (struct ir_datatype_compute){&p->data, &p->pi, &p->cbpv}; return 1;
}

int nc_program_build(struct nc_program *p, const struct ir_term *term)
{
	p->root = node(p, term); if (!p->root) return 0;
	for (size_t i = 0; i < p->count; ++i) {
		struct nc_node *n = p->nodes[i];
		if (!expand(p, n)) { if (!p->error) p->error = "unsupported or malformed executable description"; return 0; }
		++p->forms[n->form];
		if (!ir_graph_owns(p->scratch, n->term)) ++p->original_count;
	}
	return 1;
}

static int two_labels(struct nc_program *p, const struct ir_term *family, const char *first,
	const char *second, const struct ir_term **a, const struct ir_term **b)
{
	const struct ir_term *schemas, *signature;
	*a = *b = NULL;
	if (!ir_datatype_family_view(&p->data, family, NULL, NULL, &signature, &schemas) || signature != p->data.indices_empty ||
		!(schemas = ir_datatype_schema_rows(&p->data, schemas))) return 0;
	size_t count = 0;
	while (schemas != p->data.schemas_empty) {
		const struct ir_term *row, *label;
		if (!ir_datatype_schemas_view(&p->data, schemas, &row, &schemas) ||
			!ir_datatype_schema_view(&p->data, row, &label, NULL, NULL)) return 0;
		const char *name = ir_label_view(label, IR_LABEL_CONSTRUCTOR);
		if (!name) return 0;
		if (!strcmp(name, first)) *a = label;
		else if (!strcmp(name, second)) *b = label;
		else return 0;
		++count;
	}
	return count == 2 && *a && *b;
}

int nc_program_list_abi(struct nc_program *p, const struct ir_sequent *entry)
{
	const struct ir_term *type = entry->classifier, *domain, *result, *returns[3], *list, *indices, *nil, *cons;
	if (entry->kind == IR_VALUE) {
		if (!ir_cbpv_view(&p->cbpv, IR_CBPV_U, type, &type)) return 0;
		p->entry_force = 1;
	} else if (entry->kind != IR_COMPUTATION) return 0;
	if (!ir_pi_view(&p->pi, type, &domain, NULL, &result) || !ir_cbpv_total_f(&p->cbpv, result, returns) ||
		ir_alpha_equal(domain, returns[2]) != 1 || !ir_datatype_type_view(&p->data, domain, &list, &indices) ||
		indices != p->data.indices_empty || !two_labels(p, list, "nil", "cons", &nil, &cons)) return 0;
	struct ir_datatype_branch_description descriptions[4] = {{0}}; int status = 0;
	const struct ir_term *nat, *zero, *succ;
	if (ir_datatype_describe_branch(&p->compute, list, nil, NULL, 1, &descriptions[0]) != 1 || descriptions[0].count ||
		ir_datatype_describe_branch(&p->compute, list, cons, NULL, 1, &descriptions[1]) != 1 || descriptions[1].count != 2) goto done;
	const struct ir_datatype_branch_field *fields = descriptions[1].fields;
	if (!ir_datatype_type_view(&p->data, fields[0].domain, &nat, &indices) || indices != p->data.indices_empty ||
		fields[0].position.value || fields[1].position.count || fields[1].position.value != fields[1].value ||
		!two_labels(p, nat, "zero", "succ", &zero, &succ)) goto done;
	if (ir_datatype_describe_branch(&p->compute, nat, zero, NULL, 1, &descriptions[2]) != 1 || descriptions[2].count ||
		ir_datatype_describe_branch(&p->compute, nat, succ, NULL, 1, &descriptions[3]) != 1 || descriptions[3].count != 1 ||
		descriptions[3].fields[0].position.count || descriptions[3].fields[0].position.value != descriptions[3].fields[0].value) goto done;
	p->abi = (struct nt_profile){family_id(p, list), label_id(p, nil), label_id(p, cons),
		family_id(p, nat), label_id(p, zero), label_id(p, succ)};
	p->native_abi = (struct nc_native_abi){list, nil, cons, nat, zero, succ};
	status = p->abi.list_family && p->abi.nil && p->abi.cons && p->abi.nat_family && p->abi.zero && p->abi.succ;
done:
	for (size_t i = 0; i < 4; ++i) ir_datatype_branch_description_destroy(&descriptions[i]);
	if (!status && !p->error) p->error = "entry does not support the explicit nominal List Nat ABI";
	return status;
}

int nc_program_inventory(const struct nc_program *p, FILE *file)
{
	fprintf(file, "{\"scope\":\"freshly admitted executable model including finite IH closures\",\"nodes\":%zu,\"original_nodes\":%zu,\"nominal_families\":%zu,\"forms\":{", p->count, p->original_count, p->families.count);
	for (size_t i = 0; i < NC_FORM_COUNT; ++i) fprintf(file, "%s\"%s\":%zu", i ? "," : "", names[i], p->forms[i]);
	fprintf(file, "},\"branches\":%zu,\"recursive_fields\":%zu,\"pointwise_fields\":%zu,\"max_pointwise_arity\":%zu,\"unknown_owners\":[",
		p->branch_count, p->recursive_fields, p->pointwise_fields, p->max_pointwise_arity);
	size_t unknown = 0;
	for (size_t i = 0; i < p->count; ++i) if (p->nodes[i]->form == NC_UNKNOWN) {
		const char *name = ir_language_name(&p->language, p->nodes[i]->term->as.reference);
		fprintf(file, "%s\"%s\"", unknown++ ? "," : "", name ? name : "anonymous");
	}
	fprintf(file, "]}\n");
	return !ferror(file);
}

void nc_program_destroy(struct nc_program *p)
{
	free(p->nodes); free(p->labels); free(p->terms.entries); free(p->objects.entries); free(p->families.entries);
	ir_graph_destroy(p->scratch); *p = (struct nc_program){0};
}
