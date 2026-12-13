#include "datatype_induction.h"
#include "datatype_relation.h"
#include "memory.h"
#include "store.h"

#include <stdlib.h>

struct observed_field { const struct ir_term *domain; const struct ir_object *binder; };

static const struct ir_term *observe_branch(struct ir_datatype_compute *owner,
	const struct ir_term *branch, size_t count, enum ir_cbpv_form form)
{
	struct observed_field *fields = NULL; size_t capacity = 0;
	const struct ir_term *result = NULL;
	if (!ir_reserve((void **)&fields, &capacity, count, sizeof(*fields))) goto done;
	for (size_t i = 0; i < count; ++i)
		if (!ir_typed_lambda_view(owner->pi, branch, &fields[i].domain, &fields[i].binder, &branch)) goto done;
	result = ir_cbpv_apply(owner->cbpv, form, 1, &branch);
	for (size_t i = count; result && i; --i)
		result = ir_typed_lambda(owner->pi, fields[i - 1].domain, fields[i - 1].binder, result);
done:
	free(fields); return result;
}

static const struct ir_term *map_branches(struct ir_datatype_compute *owner,
	const struct ir_term *family, const struct ir_term *original, enum ir_cbpv_form form)
{
	struct ir_datatypes *data = owner->data;
	const struct ir_term *head, *schemas;
	if (!ir_datatype_family_view(data, family, NULL, NULL, NULL, &schemas)) return NULL;
	const struct ir_term *rows = ir_datatype_schema_rows(data, schemas), *row, *tail, *label;
	size_t required = 0;
	while (rows != data->schemas_empty) {
		if (!ir_datatype_schemas_view(data, rows, &row, &tail) ||
			!ir_datatype_schema_view(data, row, &label, NULL, NULL)) return NULL;
		int eligible = ir_datatype_branch_nonrecursive(owner, family, label);
		if (eligible != 1) return NULL;
		const struct ir_term *body;
		if (ir_datatype_branch_lookup(data, original, label, &body) != 1) return NULL;
		++required; rows = tail;
	}
	const struct ir_term *branches = data->branches_empty, *cursor = original;
	size_t supplied = 0;
	while (cursor != data->branches_empty) {
		const struct ir_term *branch, *entry[2];
		if (!ir_spine(cursor, 2, &head, entry) || head != data->branches_push ||
			!ir_datatype_branch_view(data, entry[0], &label, &branch)) return NULL;
		cursor = entry[1]; size_t arity;
		if (!ir_datatype_branch_arity(owner, family, label, &arity)) return NULL;
		branch = observe_branch(owner, branch, arity, form);
		if (!branch) return NULL;
		row = ir_datatype_branch(data, label, branch);
		branches = row ? ir_datatype_branches_push(data, row, branches) : NULL;
		if (!branches) return NULL;
		++supplied;
	}
	return supplied == required ? ir_datatype_branches_reverse(data, branches) : NULL;
}

int ir_datatype_observe(void *state, struct ir_graph *graph,
	const struct ir_term *term, const struct ir_term **result)
{
	struct ir_datatype_compute *owner = state;
	struct ir_datatypes *data = owner->data;
	const struct ir_term *head, *a[4], *signature;
	if (!ir_spine(term, 4, &head, a) || head != data->induction ||
		!ir_datatype_family_view(data, a[0], NULL, NULL, &signature, NULL)) return 0;
	const struct ir_term *origin;
	if (owner->cbpv->hott && ir_datatype_relation_origin(owner, a[0], &origin) != 0) return 0;
	/* A single selected pure fiber is insufficient: every branch is observed. */
	const struct ir_term *motive = a[1];
	while (signature != data->indices_empty) {
		if (!ir_datatype_indices_view(data, signature, NULL, NULL, NULL, &signature) ||
			!motive || motive->kind != IR_LAMBDA) return 0;
		motive = motive->as.lambda.body;
	}
	if (!motive || motive->kind != IR_LAMBDA || !ir_cbpv_total_f(owner->cbpv, motive->as.lambda.body, NULL)) return 0;
	const struct ir_term *branches = map_branches(owner, a[0], a[2], IR_CBPV_EXTRACT);
	if (!branches) return 0;
	const struct ir_term *out = branches ? data->observation : NULL;
	const struct ir_term *fields[] = {a[0], a[1], branches, a[3]};
	for (size_t i = 0; out && i < 4; ++i) out = ir_application(graph, out, fields[i]);
	*result = out; return out ? 1 : -1;
}

const struct ir_term *ir_datatype_observation_expand(struct ir_datatype_compute *owner, const struct ir_term *term)
{
	const struct ir_term *head, *a[4];
	if (!ir_spine(term, 4, &head, a) || head != owner->data->observation) return NULL;
	const struct ir_term *branches = map_branches(owner, a[0], a[2], IR_CBPV_RETURN);
	const struct ir_term *computation = branches ? ir_datatype_induction(owner->data, a[0], a[1], branches, a[3]) : NULL;
	return computation ? ir_cbpv_apply(owner->cbpv, IR_CBPV_EXTRACT, 1, &computation) : NULL;
}
