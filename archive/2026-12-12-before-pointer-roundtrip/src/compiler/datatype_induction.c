#include "datatype_induction.h"
#include "declaration.h"
#include "store.h"
#include "datatype_signature.h"
#include "datatype_position.h"
#include "hott.h"
#include "datatype_relation.h"

#include <stdlib.h>

const struct ir_term *ir_datatype_motive_instance(struct ir_datatypes *data, const struct ir_term *motive,
	const struct ir_term *indices, const struct ir_term *value)
{
	struct ir_graph *graph = data->language->graph;
	while (indices != data->indices_empty) {
		const struct ir_term *index;
		if (!motive || motive->kind != IR_LAMBDA || !ir_datatype_arguments_view(data, indices, &index, &indices)) return NULL;
		motive = ir_substitute(graph, motive->as.lambda.body, 1, &(struct ir_binding){motive->as.lambda.binder, index});
	}
	return motive && motive->kind == IR_LAMBDA ? ir_substitute(graph, motive->as.lambda.body, 1,
		&(struct ir_binding){motive->as.lambda.binder, value}) : NULL;
}

const struct ir_term *ir_datatype_motive_lift(struct ir_datatypes *data, const struct ir_term *family,
	const struct ir_term *motive)
{
	const struct ir_term *signature;
	if (!motive || motive->kind != IR_LAMBDA || !ir_datatype_family_view(data, family, NULL, NULL, &signature, NULL)) return NULL;
	while (signature != data->indices_empty) {
		if (!ir_datatype_indices_view(data, signature, NULL, NULL, NULL, &signature)) return NULL;
		const struct ir_object *key = ir_object_create(data->language->graph, IR_BINDER, NULL, NULL);
		motive = key ? ir_lambda(data->language->graph, key, motive) : NULL;
		if (!motive) return NULL;
	}
	return motive;
}

int ir_datatype_branch_arity(struct ir_datatype_compute *owner, const struct ir_term *family,
	const struct ir_term *label, size_t *count)
{
	const struct ir_term *schemas, *body;
	*count = 0;
	if (!ir_datatype_family_view(owner->data, family, NULL, NULL, NULL, &schemas) ||
		ir_datatype_schema_lookup(owner->data, schemas, label, NULL, &body) != 1) return 0;
	while (ir_pi_view(owner->pi, body, NULL, NULL, &body)) ++*count;
	return 1;
}

/* Transient descriptive construction, shared by native types and source
 * templates. Every result/key is ordinary IR; no continuation lives here. */
int ir_datatype_describe_branch(struct ir_datatype_compute *owner, const struct ir_term *family,
	const struct ir_term *label, const struct ir_term *motive, int case_only, struct ir_datatype_branch_description *description)
{
	struct ir_datatypes *data = owner->data;
	struct ir_graph *graph = data->language->graph;
	const struct ir_term *seal, *bound, *indices, *schemas, *cursor;
	const struct ir_object *self;
	if ((motive && motive->kind != IR_LAMBDA) ||
		!ir_datatype_family_view(data, family, &seal, &bound, &indices, &schemas) ||
		!ir_declaration_view(seal) || !ir_universe_level(bound, NULL) ||
		ir_datatype_schema_lookup(data, schemas, label, &self, &cursor) != 1) return -1;
	const struct ir_term *type = ir_datatype_code(data, family, data->indices_empty);
	if (!type) return -1;
	const struct ir_term *domain, *body;
	const struct ir_object *original;
	while (ir_pi_view(owner->pi, cursor, &domain, &original, &body)) {
		int occurs = ir_free_occurs(domain, self);
		if (occurs < 0 || (occurs && ir_datatype_position_read(data, owner->pi, owner->cbpv,
			self, indices, domain, NULL, NULL) != 1)) return -1;
		if (occurs && !motive && !case_only) return 0;
		if (!ir_reserve((void **)&description->fields, &description->capacity,
			description->count + 1, sizeof(*description->fields))) return -1;
		struct ir_datatype_branch_field *field = &description->fields[description->count++];
		*field = (struct ir_datatype_branch_field){0};
		field->domain = ir_substitute(graph, domain, 1, &(struct ir_binding){self, type});
		field->binder = ir_object_create(graph, IR_BINDER, original->owner, original->payload);
		field->value = field->binder ? ir_reference(graph, field->binder) : NULL;
		if (!field->domain || !field->value) return -1;
		if (occurs) {
			struct ir_datatype_position position = {0};
			int valid = ir_datatype_position_read(data, owner->pi, owner->cbpv,
				self, indices, domain, field->value, &position);
			if (valid == 1 && motive) {
				const struct ir_term *ih = ir_datatype_motive_instance(data, motive, position.indices, position.value);
				ih = ir_datatype_position_abstract(owner->pi, &position, ih, 0);
				field->ih_domain = ih ? ir_cbpv_apply(owner->cbpv, IR_CBPV_U, 1, &ih) : NULL;
				field->ih_binder = ir_object_create(graph, IR_BINDER, NULL, NULL);
				if (!field->ih_domain || !field->ih_binder) valid = -1;
			}
			if (valid == 1) for (size_t i = 0; i + 1 < description->count; ++i) {
				int used = ir_free_occurs(position.indices, description->fields[i].binder);
				if (used < 0) { valid = -1; break; }
				if (used) description->fields[i].index = 1;
			}
			if (valid != 1) { ir_datatype_position_destroy(&position); return -1; }
			field->position = position;
		}
		/* Keep self uninstantiated until all recursive positions are classified.
		 * Only ordinary field substitution advances this descriptive telescope. */
		cursor = ir_substitute(graph, body, 1, &(struct ir_binding){original, field->value});
		if (!cursor) return -1;
	}
	const struct ir_term *parts[3];
	if (!ir_cbpv_view(owner->cbpv, IR_CBPV_F, cursor, parts) ||
		parts[0] != owner->cbpv->total || parts[1] != owner->cbpv->empty_effects) return -1;
	const struct ir_term *result_indices;
	if (ir_datatype_self_indices(data, owner->cbpv, self, indices, parts[2], &result_indices) != 1) return -1;
	description->result_indices = result_indices;
	for (size_t i = 0; i < description->count; ++i) {
		int used = ir_free_occurs(result_indices, description->fields[i].binder);
		if (used < 0) return -1;
		if (used) description->fields[i].index = 1;
	}
	if (motive) {
		const struct ir_term *arguments = data->arguments_empty;
		for (size_t i = description->count; arguments && i; --i)
			arguments = ir_datatype_arguments_push(data, description->fields[i - 1].value, arguments);
		const struct ir_term *value = arguments ? ir_datatype_value(data, family, label, arguments) : NULL;
		description->result = value ? ir_datatype_motive_instance(data, motive, result_indices, value) : NULL;
		if (!description->result) return -1;
	}
	return 1;
}

const struct ir_term *ir_datatype_branch_preimage(struct ir_datatype_compute *owner,
	const struct ir_term *family, const struct ir_term *label,
	const struct ir_term *arguments, const struct ir_term *classifier)
{
	struct ir_datatypes *data = owner->data;
	struct ir_graph *graph = data->language->graph;
	struct ir_datatype_branch_description description = {0};
	const struct ir_term *result = NULL, *cursor = arguments;
	if (ir_datatype_describe_branch(owner, family, label, NULL, 1, &description) != 1) goto done;
	const struct ir_term *indices = description.result_indices;
	for (size_t i = 0; i < description.count; ++i) {
		const struct ir_term *field;
		if (!ir_datatype_arguments_view(data, cursor, &field, &cursor)) goto done;
		indices = ir_substitute(graph, indices, 1, &(struct ir_binding){description.fields[i].binder, field});
		if (!indices) goto done;
	}
	if (cursor != data->arguments_empty) goto done;
	const struct ir_term *constructor = ir_datatype_value(data, family, label, arguments);
	result = constructor ? ir_abstract_term(graph, classifier, constructor) : NULL;
	/* The induction's nominal family is fixed over its index telescope. Shield
	 * that exact description before abstracting index values: e.g. a Vec nil
	 * schema's literal zero must remain zero when its fiber index varies. */
	const struct ir_term *fixed = result ? ir_abstract_term(graph, result, family) : NULL;
	result = fixed ? fixed->as.lambda.body : NULL;
	/* Abstract later index patterns first, preserving larger dependent patterns
	 * before earlier subpatterns. Native motive/branch checking validates the
	 * proposed generalization, including ambiguous or repeated indices. */
	indices = ir_datatype_arguments_reverse(data, indices, data->indices_empty);
	if (!indices) result = NULL;
	while (result && indices != data->indices_empty) {
		const struct ir_term *index;
		if (!ir_datatype_arguments_view(data, indices, &index, &indices)) { result = NULL; break; }
		result = ir_abstract_term(graph, result, index);
	}
	result = result ? ir_substitute(graph, result, 1, &(struct ir_binding){fixed->as.lambda.binder, family}) : NULL;
done:
	ir_datatype_branch_description_destroy(&description); return result;
}

void ir_datatype_branch_description_destroy(struct ir_datatype_branch_description *description)
{
	for (size_t i = 0; i < description->count; ++i) ir_datatype_position_destroy(&description->fields[i].position);
	free(description->fields); *description = (struct ir_datatype_branch_description){0};
}

static const struct ir_term *branch_telescope(struct ir_datatype_compute *owner,
	const struct ir_datatype_branch_description *description, const struct ir_term *body, int lambda)
{
	const struct ir_term *(*bind)(struct ir_pi *, const struct ir_term *, const struct ir_object *, const struct ir_term *) =
		lambda ? ir_typed_lambda : ir_pi_type;
	for (size_t i = description->count; body && i; --i) {
		const struct ir_datatype_branch_field *field = &description->fields[i - 1];
		if (field->ih_domain) body = bind(owner->pi, field->ih_domain, field->ih_binder, body);
		body = body ? bind(owner->pi, field->domain, field->binder, body) : NULL;
	}
	return body;
}

int ir_datatype_branch_nonrecursive(struct ir_datatype_compute *owner,
	const struct ir_term *family, const struct ir_term *label)
{
	const struct ir_term *seal, *bound, *indices, *schemas, *cursor;
	const struct ir_object *self;
	if (!ir_datatype_family_view(owner->data, family, &seal, &bound, &indices, &schemas) ||
		!ir_declaration_view(seal) || !ir_universe_level(bound, NULL) ||
		ir_datatype_schema_lookup(owner->data, schemas, label, &self, &cursor) != 1) return -1;
	const struct ir_term *domain, *tail;
	while (ir_pi_view(owner->pi, cursor, &domain, NULL, &tail)) {
		int recursive = ir_free_occurs(domain, self);
		if (recursive) return recursive < 0 ? -1 : 0;
		cursor = tail;
	}
	const struct ir_term *parts[3];
	if (!ir_cbpv_total_f(owner->cbpv, cursor, parts)) return -1;
	const struct ir_term *result_indices;
	return ir_datatype_self_indices(owner->data, owner->cbpv, self, indices, parts[2], &result_indices);
}

const struct ir_term *ir_datatype_branch_type(struct ir_datatype_compute *owner,
	const struct ir_term *family, const struct ir_term *label, const struct ir_term *motive)
{
	if (!motive) return NULL;
	struct ir_datatype_branch_description description = {0};
	const struct ir_term *result = NULL;
	if (ir_datatype_describe_branch(owner, family, label, motive, 0, &description) != 1) goto done;
	result = branch_telescope(owner, &description, description.result, 0);
done:
	ir_datatype_branch_description_destroy(&description); return result;
}

int ir_datatype_branch_bind(struct ir_graph *graph, const struct ir_datatype_branch_description *description,
	const struct ir_term *raw, int retain_untyped_ih, const struct ir_term **body)
{
	*body = NULL;
	size_t supplied = 0;
	const struct ir_term *template = raw;
	while (template && template->kind == IR_LAMBDA) {
		if (template->as.lambda.body->kind != IR_LAMBDA) return -1;
		++supplied; template = template->as.lambda.body->as.lambda.body;
	}
	if (supplied > description->count) return -1;
	size_t omitted = description->count - supplied;
	for (size_t i = 0; i < description->count; ++i) {
		const struct ir_datatype_branch_field *field = &description->fields[i];
		if (i < omitted) {
			if (!field->index) return -1;
			continue;
		}
		if (!raw || raw->kind != IR_LAMBDA || raw->as.lambda.body->kind != IR_LAMBDA) return -1;
		const struct ir_object *original = raw->as.lambda.binder;
		const struct ir_object *ih = raw->as.lambda.body->as.lambda.binder;
		raw = raw->as.lambda.body->as.lambda.body;
		if (!field->ih_domain && !retain_untyped_ih && ir_free_occurs(raw, ih) != 0) return -1;
		/* Discovery may rename an untyped IH placeholder. Only the ordinary
		 * checked branch path supplies its domain and admits an actual use. */
		int bind_ih = field->ih_domain || (retain_untyped_ih && field->ih_binder);
		const struct ir_term *ih_value = bind_ih ? ir_reference(graph, field->ih_binder) : NULL;
		if (bind_ih && !ih_value) return -1;
		struct ir_binding bindings[] = {{original, field->value}, {ih, ih_value}};
		raw = ir_substitute(graph, raw, bind_ih ? 2 : 1, bindings);
		if (!raw) return -1;
	}
	if (!raw || raw->kind == IR_LAMBDA) return -1;
	*body = raw; return 1;
}

static int template_lambda(struct ir_datatype_compute *owner, const struct ir_term *family,
	const struct ir_term *label, const struct ir_term *motive, int case_only, const struct ir_term *type, const struct ir_term *raw,
	const struct ir_term **result)
{
	struct ir_datatype_branch_description description = {0};
	struct ir_graph *graph = owner->data->language->graph;
	int status = ir_datatype_describe_branch(owner, family, label, motive, case_only, &description);
	*result = NULL;
	if (status != 1) goto done;
	if (type) for (size_t i = 0; i < description.count; ++i) {
		struct ir_datatype_branch_field *field = &description.fields[i];
		const struct ir_term *domain, *tail;
		const struct ir_object *binder;
		if (!ir_pi_view(owner->pi, type, &domain, &binder, &tail)) { status = -1; goto done; }
		field->domain = domain;
		type = ir_substitute(graph, tail, 1, &(struct ir_binding){binder, field->value});
		if (!type) { status = -1; goto done; }
		if (field->ih_domain) {
			if (!ir_pi_view(owner->pi, type, &domain, &binder, &tail)) { status = -1; goto done; }
			const struct ir_term *ih = ir_reference(graph, field->ih_binder);
			field->ih_domain = domain;
			type = ih ? ir_substitute(graph, tail, 1, &(struct ir_binding){binder, ih}) : NULL;
			if (!type) { status = -1; goto done; }
		}
	}
	status = ir_datatype_branch_bind(graph, &description, raw, 0, &raw);
	if (status != 1) goto done;
	raw = branch_telescope(owner, &description, raw, 1);
	*result = raw;
	if (!raw) status = -1;
done:
	ir_datatype_branch_description_destroy(&description); return status;
}

int ir_datatype_branch_lambda(struct ir_datatype_compute *owner, const struct ir_term *family,
	const struct ir_term *label, const struct ir_term *motive, const struct ir_term *raw,
	const struct ir_term **result)
{
	return template_lambda(owner, family, label, motive, 0, NULL, raw, result);
}

int ir_datatype_branch_lambda_typed(struct ir_datatype_compute *owner, const struct ir_term *family,
	const struct ir_term *label, const struct ir_term *motive, const struct ir_term *type,
	const struct ir_term *raw, const struct ir_term **result)
{
	if (!type) return -1;
	return template_lambda(owner, family, label, motive, 0, type, raw, result);
}

int ir_datatype_case_lambda(struct ir_datatype_compute *owner, const struct ir_term *family,
	const struct ir_term *label, const struct ir_term *raw, const struct ir_term **result)
{
	return template_lambda(owner, family, label, NULL, 1, NULL, raw, result);
}

int ir_datatype_case_lambda_typed(struct ir_datatype_compute *owner, const struct ir_term *family,
	const struct ir_term *label, const struct ir_term *type, const struct ir_term *raw,
	const struct ir_term **result)
{
	if (!type) return -1;
	return template_lambda(owner, family, label, NULL, 1, type, raw, result);
}

const struct ir_term *ir_datatype_branch_apply(struct ir_datatype_compute *owner,
	const struct ir_term *family, const struct ir_term *label, const struct ir_term *motive,
	const struct ir_term *callee)
{
	struct ir_datatype_branch_description description = {0};
	const struct ir_term *result = NULL;
	if (!motive || ir_datatype_describe_branch(owner, family, label, motive, 0, &description) != 1) goto done;
	result = callee;
	for (size_t i = 0; result && i < description.count; ++i)
		result = ir_application(owner->data->language->graph, result, description.fields[i].value);
	result = branch_telescope(owner, &description, result, 1);
done:
	ir_datatype_branch_description_destroy(&description); return result;
}

static const struct ir_term *diagonal_branch(struct ir_datatype_compute *owner,
	const struct ir_term *family, const struct ir_term *label, const struct ir_term *motive,
	const struct ir_term *callee, int extract_ih)
{
	if (!owner->cbpv->hott) return NULL;
	struct ir_datatype_branch_description description = {0};
	const struct ir_term *result = NULL;
	if (ir_datatype_describe_branch(owner, family, label, motive, 0, &description) != 1) goto done;
	result = callee;
	for (size_t i = 0; result && i < description.count; ++i) {
		const struct ir_datatype_branch_field *field = &description.fields[i];
		const struct ir_term *witness;
		if (field->ih_domain && extract_ih) {
			const struct ir_term *computation;
			if (!ir_cbpv_view(owner->cbpv, IR_CBPV_U, field->ih_domain, &computation) ||
				!ir_cbpv_total_f(owner->cbpv, computation, NULL)) { result = NULL; goto done; }
			witness = ir_reference(owner->data->language->graph, field->ih_binder);
			witness = witness ? ir_cbpv_apply(owner->cbpv, IR_CBPV_FORCE, 1, &witness) : NULL;
			witness = witness ? ir_cbpv_apply(owner->cbpv, IR_CBPV_EXTRACT, 1, &witness) : NULL;
		} else witness = ir_hott_act(owner->cbpv->hott, field->value);
		const struct ir_term *arguments[] = {field->value, field->value, witness};
		for (size_t j = 0; result && j < 3; ++j)
			result = arguments[j] ? ir_application(owner->data->language->graph, result, arguments[j]) : NULL;
		if (result && field->ih_domain && !extract_ih) {
			const struct ir_term *ih = ir_reference(owner->data->language->graph, field->ih_binder);
			result = ih ? ir_application(owner->data->language->graph, result, ih) : NULL;
		}
	}
	result = result ? branch_telescope(owner, &description, result, 1) : NULL;
done:
	ir_datatype_branch_description_destroy(&description); return result;
}

const struct ir_term *ir_datatype_branch_diagonal(struct ir_datatype_compute *owner,
	const struct ir_term *family, const struct ir_term *label, const struct ir_term *motive,
	const struct ir_term *relation)
{
	const struct ir_term *callee = ir_datatype_constructor(owner->data, relation, label);
	return callee ? diagonal_branch(owner, family, label, motive, callee, 1) : NULL;
}

const struct ir_term *ir_datatype_branch_diagonal_elimination(struct ir_datatype_compute *owner,
	const struct ir_term *family, const struct ir_term *label, const struct ir_term *motive,
	const struct ir_term *callee)
{
	return diagonal_branch(owner, family, label, motive, callee, 0);
}

static const struct ir_term *apply(struct ir_datatypes *data, const struct ir_term *operation,
	size_t count, const struct ir_term *const *arguments)
{
	for (size_t i = 0; operation && i < count; ++i)
		operation = ir_application(data->language->graph, operation, arguments[i]);
	return operation;
}

const struct ir_term *ir_datatype_induction(struct ir_datatypes *data, const struct ir_term *family,
	const struct ir_term *motive, const struct ir_term *branches, const struct ir_term *scrutinee)
{
	return apply(data, data->induction, 4, (const struct ir_term *[]){family, motive, branches, scrutinee});
}

int ir_datatype_induction_reduce(struct ir_datatype_compute *owner, struct ir_graph *graph,
	const struct ir_term *term, struct ir_reduction *out)
{
	struct ir_datatypes *data = owner->data;
	const struct ir_term *head, *a[6], *family, *label, *arguments, *schemas;
	if (ir_spine(term, 4, &head, a) && (head == data->induction || head == data->observation)) {
		int observed = head == data->observation;
		if (a[1]->kind != IR_LAMBDA ||
			!ir_datatype_family_view(data, a[0], NULL, NULL, NULL, &schemas)) return -1;
		if (!ir_datatype_value_view(data, a[3], &family, &label, &arguments)) {
			const struct ir_term *canonical, *value;
			if (!observed && owner->cbpv->hott && ir_spine(a[3], 1, &canonical, &value) && canonical == owner->cbpv->hott->act) {
				int origin = ir_datatype_relation_origin(owner, a[0], &family);
				if (origin < 0) return -1;
				if (origin) {
					out->term = ir_datatype_relation_eliminate(owner, family, a[1], a[2], value);
					return out->term ? 1 : -1;
				}
			}
			out->argument = 3; return 2;
		}
		const struct ir_object *self;
		const struct ir_term *body, *branch;
		const struct ir_term *left_seal, *right_seal;
		if (!ir_datatype_family_view(data, a[0], &left_seal, NULL, NULL, NULL) ||
			!ir_datatype_family_view(data, family, &right_seal, NULL, NULL, NULL) ||
			!ir_declaration_view(left_seal) || !ir_reference_is(right_seal, left_seal->as.reference)) return -1;
		/* Constructor computation dispatches on its declaration and label.
		 * Native induction separately checks the complete scrutinee classifier,
		 * including captures; this equation does not equate family descriptions. */
		if (ir_datatype_schema_lookup(data, schemas, label, &self, &body) != 1 ||
			ir_datatype_branch_lookup(data, a[2], label, &branch) != 1) return -1;
		const struct ir_term *remaining = ir_lambda(graph, self, body);
		out->term = remaining ? apply(data, observed ? data->observation_fields : data->induction_fields, 6,
			(const struct ir_term *[]){a[0], a[1], a[2], remaining, arguments, branch}) : NULL;
		return out->term ? 1 : -1;
	}
	if (!ir_spine(term, 6, &head, a) || (head != data->induction_fields && head != data->observation_fields)) return 0;
	int observed = head == data->observation_fields;
	if (a[1]->kind != IR_LAMBDA || a[3]->kind != IR_LAMBDA) return -1;
	const struct ir_object *self = a[3]->as.lambda.binder;
	const struct ir_term *signature;
	if (!ir_datatype_family_view(data, a[0], NULL, NULL, &signature, NULL)) return -1;
	const struct ir_term *cursor = a[3]->as.lambda.body, *domain, *body;
	const struct ir_object *field;
	if (ir_pi_view(owner->pi, cursor, &domain, &field, &body)) {
		int occurs = ir_free_occurs(domain, self);
		if (observed && occurs) return occurs < 0 ? -2 : -1;
		const struct ir_term *value, *tail;
		if (occurs < 0 || !ir_datatype_arguments_view(data, a[4], &value, &tail)) return -1;
		const struct ir_term *branch = ir_application(graph, a[5], value);
		if (occurs) {
			struct ir_datatype_position position = {0};
			int valid = ir_datatype_position_read(data, owner->pi, owner->cbpv,
				self, signature, domain, value, &position);
			const struct ir_term *recursive = valid == 1
				? ir_datatype_induction(data, a[0], a[1], a[2], position.value) : NULL;
			recursive = ir_datatype_position_abstract(owner->pi, &position, recursive, 1);
			ir_datatype_position_destroy(&position);
			if (valid != 1) return valid < 0 ? -2 : -1;
			const struct ir_term *ih = recursive ? ir_cbpv_apply(owner->cbpv, IR_CBPV_THUNK, 1, &recursive) : NULL;
			branch = branch && ih ? ir_application(graph, branch, ih) : NULL;
		}
		body = ir_substitute(graph, body, 1, &(struct ir_binding){field, value});
		const struct ir_term *remaining = body ? ir_lambda(graph, self, body) : NULL;
		out->term = remaining && branch ? apply(data, observed ? data->observation_fields : data->induction_fields, 6,
			(const struct ir_term *[]){a[0], a[1], a[2], remaining, tail, branch}) : NULL;
		return out->term ? 1 : -1;
	}
	const struct ir_term *parts[3];
	if (a[4] != data->arguments_empty || !ir_cbpv_view(owner->cbpv, IR_CBPV_F, cursor, parts) ||
		parts[0] != owner->cbpv->total || parts[1] != owner->cbpv->empty_effects) return -1;
	const struct ir_term *result_indices;
	if (ir_datatype_self_indices(data, owner->cbpv, self, signature, parts[2], &result_indices) != 1) return -1;
	out->term = a[5]; return 1;
}
