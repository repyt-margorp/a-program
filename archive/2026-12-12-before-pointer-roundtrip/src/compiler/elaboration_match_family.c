#include "elaboration_match.h"
#include "stage_symbols.h"
#include "memory.h"
#include "store.h"

#include <stdlib.h>

struct code_field { const struct ir_term *domain; const struct ir_object *binder; };

static const struct ir_term *apply(struct ir_elaboration_match *adapter, const struct ir_term *op,
	size_t count, const struct ir_term *const *arguments)
{
	return ir_elaboration_apply(adapter->induction->datatype->source, op, count, arguments);
}

/* Reify the payload of a checked returning classifier under its ordinary Pi
 * prefix. Native checking of this new function supplies type-code evidence. */
static const struct ir_term *type_code(struct ir_elaboration_match *adapter, const struct ir_term *classifier,
	const struct ir_term *family, const struct ir_term *label, const struct ir_term **returning)
{
	struct ir_elaboration_datatype *owner = adapter->induction->datatype;
	struct code_field *fields = NULL;
	size_t count = 0, capacity = 0;
	const struct ir_term *result = NULL;
	size_t arity;
	if (!ir_datatype_branch_arity(adapter->induction->rules->compute, family, label, &arity)) goto done;
	for (size_t i = 0; i < arity; ++i) {
		const struct ir_term *domain, *body;
		const struct ir_object *binder;
		if (!ir_pi_view(owner->pi->pi, classifier, &domain, &binder, &body) ||
			!ir_reserve((void **)&fields, &capacity, count + 1, sizeof(*fields))) goto done;
		fields[count++] = (struct code_field){domain, binder};
		classifier = body;
	}
	const struct ir_term *parts[3];
	if (!ir_cbpv_view(owner->cbpv->cbpv, IR_CBPV_F, classifier, parts)) goto done;
	*returning = classifier; result = parts[2];
	for (size_t i = count; result && i; --i)
		result = ir_typed_lambda(owner->pi->pi, fields[i - 1].domain, fields[i - 1].binder, result);
done:
	free(fields); return result;
}

static const struct ir_term *code_motive(struct ir_elaboration_match *adapter, const struct ir_term *family, const struct ir_term *level)
{
	struct ir_elaboration_datatype *owner = adapter->induction->datatype;
	struct ir_graph *graph = owner->rules->data->language->graph;
	const struct ir_object *z = ir_object_create(graph, IR_BINDER, NULL, NULL);
	const struct ir_term *type = ir_cbpv_apply(owner->cbpv->cbpv, IR_CBPV_F, 3,
		(const struct ir_term *[]){owner->cbpv->cbpv->total, owner->cbpv->cbpv->empty_effects, level});
	const struct ir_term *motive = z && type ? ir_lambda(graph, z, type) : NULL;
	return motive ? ir_datatype_motive_lift(owner->rules->data, family, motive) : NULL;
}

const struct ir_term *ir_elaboration_match_family(struct ir_elaboration_match *adapter,
	const struct ir_term *context, const struct ir_term *environment, const struct ir_term *family,
	const struct ir_term *branches, const struct ir_term *value)
{
	struct ir_elaboration *source = adapter->induction->datatype->source;
	struct ir_datatypes *data = adapter->induction->rules->formation->data;
	return apply(adapter, adapter->family_rows, 8, (const struct ir_term *[]){context, environment,
		family, branches, value, branches, data->branches_empty, source->empty});
}

int ir_elaboration_match_family_reduce(struct ir_elaboration_match *adapter, struct ir_graph *graph,
	const struct ir_term *term, struct ir_reduction *out)
{
	struct ir_elaboration_datatype *owner = adapter->induction->datatype;
	struct ir_elaboration *source = owner->source;
	struct ir_datatypes *data = owner->rules->data;
	const struct ir_term *head, *a[12], *parts[3], *original[3];
	struct ir_sequent code;
	if (ir_spine(term, 8, &head, a) && head == adapter->family_rows) {
		if (a[5] == data->branches_empty) {
			if (!ir_cbpv_view(owner->cbpv->cbpv, IR_CBPV_F, a[7], parts)) return -1;
			const struct ir_term *cursor = a[6], *branches = data->branches_empty;
			while (cursor != data->branches_empty) {
				const struct ir_term *row[2];
				if (!ir_spine(cursor, 2, &head, row) || head != data->branches_push) return -1;
				branches = apply(adapter, data->branches_push, 2, (const struct ir_term *[]){row[0], branches});
				if (!branches) return -1;
				cursor = row[1];
			}
			const struct ir_object *z = ir_object_create(graph, IR_BINDER, NULL, NULL);
			const struct ir_term *value = z ? ir_reference(graph, z) : NULL;
			const struct ir_term *motive = code_motive(adapter, a[2], parts[2]);
			const struct ir_term *selection = value && motive ? ir_datatype_induction(data, a[2], motive, branches, value) : NULL;
			const struct ir_term *selected = selection ? ir_cbpv_apply(owner->cbpv->cbpv, IR_CBPV_EXTRACT, 1, &selection) : NULL;
			const struct ir_term *result = selected ? ir_cbpv_apply(owner->cbpv->cbpv, IR_CBPV_F, 3,
				(const struct ir_term *[]){parts[0], parts[1], selected}) : NULL;
			motive = result ? ir_lambda(graph, z, result) : NULL;
			motive = motive ? ir_datatype_motive_lift(data, a[2], motive) : NULL;
			out->term = motive ? ir_elaboration_match_lower(adapter, a[0], a[1], a[2], motive, a[3], a[4]) : NULL;
			return out->term ? 1 : -1;
		}
		const struct ir_term *entry[2], *row[2];
		if (!ir_spine(a[5], 2, &head, entry) || head != data->branches_push ||
			!ir_spine(entry[0], 2, &head, row) || head != data->branch ||
			!ir_label_view(row[0], IR_LABEL_CONSTRUCTOR)) return -1;
		const struct ir_term *task = ir_elaboration_match_branch(adapter, a[0], a[1], a[2], row[0], row[1]);
		out->term = task ? apply(adapter, adapter->family_branch, 11,
			(const struct ir_term *[]){a[0], a[1], a[2], a[3], a[4], entry[1], a[6], a[7], row[0], row[1], task}) : NULL;
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 11, &head, a) && head == adapter->family_branch) {
		if (!ir_inferred_view(source->inferred, a[10], NULL, &code)) { out->argument = 10; return 2; }
		if (code.kind != IR_COMPUTATION) return -1;
		const struct ir_term *returning, *expression = type_code(adapter, code.classifier, a[2], a[8], &returning);
		const struct ir_term *task = expression ? ir_elaboration_context(source, a[0], a[1], expression) : NULL;
		task = task ? apply(adapter, source->as_computation, 1, &task) : NULL;
		out->term = task ? apply(adapter, adapter->family_code, 12,
			(const struct ir_term *[]){a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[8], a[9], task, returning}) : NULL;
		return out->term ? 1 : -1;
	}
	if (!ir_spine(term, 12, &head, a) || head != adapter->family_code) return 0;
	if (!ir_inferred_view(source->inferred, a[10], NULL, &code)) { out->argument = 10; return 2; }
	if (code.kind != IR_COMPUTATION) return -1;
	const struct ir_term *classifier = code.classifier;
	size_t arity;
	if (!ir_datatype_branch_arity(adapter->induction->rules->compute, a[2], a[8], &arity)) return -1;
	for (size_t i = 0; i < arity; ++i)
		if (!ir_pi_view(owner->pi->pi, classifier, NULL, NULL, &classifier)) return -1;
	if (!ir_cbpv_total_f(owner->cbpv->cbpv, classifier, parts) || !ir_universe_level(parts[2], NULL) ||
		!ir_cbpv_view(owner->cbpv->cbpv, IR_CBPV_F, a[11], original)) return -1;
	const struct ir_term *profile = ir_cbpv_apply(owner->cbpv->cbpv, IR_CBPV_F, 3,
		(const struct ir_term *[]){original[0], original[1], parts[2]});
	if (!profile || (a[7] != source->empty && ir_alpha_equal(a[7], profile) != 1)) return -1;
	const struct ir_term *motive = code_motive(adapter, a[2], parts[2]);
	const struct ir_term *body = motive ? ir_datatype_branch_apply(adapter->induction->rules->compute, a[2], a[8], motive, code.subject) : NULL;
	const struct ir_term *row = body ? apply(adapter, data->branch, 2, (const struct ir_term *[]){a[8], body}) : NULL;
	const struct ir_term *reversed = row ? apply(adapter, data->branches_push, 2, (const struct ir_term *[]){row, a[6]}) : NULL;
	const struct ir_term *environment = ir_elaboration_binding(source, a[1], code.subject, a[10]);
	out->term = reversed && environment ? apply(adapter, adapter->family_rows, 8,
		(const struct ir_term *[]){a[0], environment, a[2], a[3], a[4], a[5], reversed, profile}) : NULL;
	return out->term ? 1 : -1;
}
