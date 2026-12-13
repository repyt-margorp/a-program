#include "elaboration_declaration.h"
#include "declaration.h"
#include "stage_symbols.h"
#include "datatype_compute.h"
#include "elaboration_induction.h"
#include "store.h"
#include "memory.h"

#include <stdlib.h>

static const struct ir_term *apply(struct ir_elaboration_declaration *adapter, const struct ir_term *op,
	size_t count, const struct ir_term *const *arguments)
{ return ir_elaboration_apply(adapter->datatype->source, op, count, arguments); }

static const struct ir_term *infer(struct ir_elaboration_declaration *adapter, const struct ir_term *context,
	const struct ir_term *environment, const struct ir_term *term, const struct ir_term *adapt)
{
	struct ir_elaboration *source = adapter->datatype->source;
	const struct ir_term *request = ir_elaboration_context(source, context, environment, term);
	return request ? apply(adapter, adapt, 1, &request) : NULL;
}

/* Keep supplied arguments. Native head computation exposes an actual code
 * prefix; stripping an EXTRACT/FORCE application would silently lose it. */
static int code_family(struct ir_elaboration_datatype *owner, const struct ir_term *term,
	const struct ir_term **family, const struct ir_term **prefix)
{
	struct ir_datatypes *data = owner->rules->data;
	const struct ir_term *head, *a[2], *cursor = term, *indices = NULL, *body, *child;
	struct ir_binding *binders = NULL;
	struct ir_table locals = {0};
	size_t count = 0, capacity = 0, amount = 0;
	unsigned char *selected = NULL;
	int result = 0, index_lambdas = 1;
	for (;;) {
		if (ir_datatype_type_view(data, cursor, family, &indices)) break;
		if (ir_spine(cursor, 2, &head, a) && head == data->code) { *family = a[0]; indices = a[1]; break; }
		/* A general namespace function may reveal a closed family while
		 * ignoring or computing its result indices. Preserve that namespace
		 * view; only a native curried code prefix supplies constructor fields. */
		if (count && ir_cbpv_view(owner->cbpv->cbpv, IR_CBPV_EXTRACT, cursor, &child) &&
			child->kind == IR_APPLICATION && ir_cbpv_view(owner->cbpv->cbpv, IR_CBPV_FORCE, child->as.application.function, &body)) {
			cursor = body; index_lambdas = 0; continue;
		}
		const struct ir_object *binder;
		if (!ir_cbpv_view(owner->cbpv->cbpv, IR_CBPV_THUNK, cursor, &child) ||
			!ir_typed_lambda_view(owner->pi->pi, child, NULL, &binder, &body) ||
			!ir_cbpv_view(owner->cbpv->cbpv, IR_CBPV_RETURN, body, &cursor)) goto done;
		struct ir_entry *old = ir_table_find(&locals, binder, NULL, 0);
		if (old && old->first) { index_lambdas = 0; continue; }
		if (!ir_reserve((void **)&binders, &capacity, count + 1, sizeof(*binders)) ||
			!ir_table_put(&locals, binder, NULL, 0, binder)) { result = -1; goto done; }
		binders[count++] = (struct ir_binding){binder, NULL};
	}
	cursor = indices;
	while (cursor != data->indices_empty) {
		if (!ir_datatype_arguments_view(data, cursor, &child, &cursor)) goto done;
		++amount;
	}
	*prefix = data->arguments_empty;
	if (amount < count) index_lambdas = 0;
	if (index_lambdas) {
		cursor = indices;
		for (size_t i = 0; i < amount; ++i) {
			if (!ir_datatype_arguments_view(data, cursor, &child, &cursor)) goto done;
			if (i < amount - count) {
				*prefix = ir_datatype_arguments_push(data, child, *prefix);
				if (!*prefix) { result = -1; goto done; }
			} else if (!ir_reference_is(child, binders[i - (amount - count)].binder)) index_lambdas = 0;
		}
	}
	*prefix = index_lambdas ? ir_datatype_arguments_reverse(data, *prefix, data->arguments_empty) : data->arguments_empty;
	if (!*prefix) { result = -1; goto done; }
	if (count) {
		selected = ir_calloc(count, 1);
		if (!selected) { result = -1; goto done; }
		int status = ir_free_closure(2, (const struct ir_term *[]){*family, *prefix}, count, binders, selected);
		if (status != 1) { result = status; goto done; }
		int open = 0;
		for (size_t i = 0; i < count; ++i) if (selected[i]) open = 1;
		if (open) {
			if (*prefix == data->arguments_empty) goto done;
			/* An index computed from an unapplied argument cannot become
			 * a supplied field. The closed family may still name constructors. */
			*prefix = data->arguments_empty;
			status = ir_free_closure(1, family, count, binders, selected);
			if (status != 1) { result = status; goto done; }
			for (size_t i = 0; i < count; ++i) if (selected[i]) goto done;
		}
	}
	result = 1;
done:
	free(locals.entries); free(binders); free(selected); return result;
}

int ir_elaboration_declaration_synthesize(struct ir_elaboration_declaration *adapter,
	const struct ir_elaboration_input *input, const struct ir_term **out)
{
	struct ir_elaboration_datatype *owner = adapter->datatype;
	const struct ir_term *head, *a[4];
	if (ir_spine(input->term, 4, &head, a) && head == owner->rules->data->declaration) {
		if (!ir_declaration_view(a[0]) || ir_datatype_captured_schemas_view(owner->rules->data, a[3], NULL, NULL)) return -1;
		const struct ir_term *zero = ir_universe(owner->pi->pi, "0");
		*out = zero ? apply(adapter, adapter->start, 7,
			(const struct ir_term *[]){input->context, input->environment, a[0], a[1], a[2], a[3], zero}) : NULL;
		return *out ? 1 : -1;
	}
	if (!ir_spine(input->term, 2, &head, a) || head != owner->rules->data->member) return 0;
	if (!ir_label_view(a[1], IR_LABEL_CONSTRUCTOR)) return -1;
	const struct ir_term *type = infer(adapter, input->context, input->environment, a[0], owner->source->as_value);
	*out = type ? apply(adapter, adapter->member, 4,
		(const struct ir_term *[]){input->context, input->environment, a[1], type}) : NULL;
	return *out ? 1 : -1;
}

int ir_elaboration_declaration_reduce(struct ir_elaboration_declaration *adapter, struct ir_graph *graph,
	const struct ir_term *term, struct ir_reduction *out)
{
	(void)graph;
	struct ir_elaboration_datatype *owner = adapter->datatype;
	struct ir_elaboration *source = owner->source;
	struct ir_datatypes *data = owner->rules->data;
	const struct ir_term *head, *a[13], *certificate;
	struct ir_sequent sequent;
	if (ir_spine(term, 3, &head, a) && head == adapter->captures) {
		if (a[2] == data->captures_empty) {
			out->term = ir_elaboration_native(source, owner->rules->captures_empty, 1, &a[0]);
			return out->term ? 1 : -1;
		}
		const struct ir_term *entry[2];
		if (!ir_spine(a[2], 2, &head, entry) || head != data->captures_push) return -1;
		const struct ir_term *value = infer(adapter, a[0], a[1], entry[0], source->as_term);
		value = value ? apply(adapter, source->as_value, 1, &value) : NULL;
		const struct ir_term *tail = apply(adapter, adapter->captures, 3, (const struct ir_term *[]){a[0], a[1], entry[1]});
		out->term = value && tail ? ir_elaboration_native(source, owner->rules->captures_push, 2,
			(const struct ir_term *[]){value, tail}) : NULL;
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 7, &head, a) && head == adapter->start) {
		if (!ir_universe_level(a[6], NULL)) return -1;
		const struct ir_term *sig = apply(adapter, owner->signature, 4,
			(const struct ir_term *[]){a[0], a[1], a[4], a[6]});
		out->term = sig ? apply(adapter, adapter->ready, 8,
			(const struct ir_term *[]){a[0], a[1], a[2], a[3], a[4], a[5], a[6], sig}) : NULL;
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 8, &head, a) && head == adapter->ready) {
		if (!ir_inferred_view(source->inferred, a[7], NULL, &sequent)) { out->argument = 7; return 2; }
		const struct ir_term *bound;
		if (!ir_datatype_signature_view(owner->rules, &sequent, &bound) || bound != a[6]) return -1;
		const struct ir_term *cursor = a[5], *reversed = data->schemas_empty, *row;
		while (cursor != data->schemas_empty) {
			if (!ir_datatype_schemas_view(data, cursor, &row, &cursor)) return -1;
			reversed = ir_datatype_schemas_push(data, row, reversed); if (!reversed) return -1;
		}
		const struct ir_term *empty = ir_elaboration_native(source, owner->rules->schemas_empty, 1, &a[7]);
		out->term = empty ? apply(adapter, adapter->scan, 10,
			(const struct ir_term *[]){a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], reversed, empty}) : NULL;
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 10, &head, a) && head == adapter->scan) {
		if (a[8] == data->schemas_empty) {
			const struct ir_term *captures = apply(adapter, adapter->captures, 3, (const struct ir_term *[]){a[0], a[1], a[3]});
			const struct ir_term *rows = captures ? ir_elaboration_native(source, owner->rules->capture, 2,
				(const struct ir_term *[]){a[9], captures}) : NULL;
			const struct ir_term *code = rows ? ir_elaboration_native(source, owner->rules->code, 2,
				(const struct ir_term *[]){rows, a[2]}) : NULL;
			out->term = code ? apply(adapter, a[4] == data->indices_empty ? source->as_domain : source->as_value, 1, &code) : NULL;
			return out->term ? 1 : -1;
		}
		const struct ir_term *row, *label, *self;
		if (!ir_datatype_schemas_view(data, a[8], &row, NULL)) return -1;
		const struct ir_term *body = ir_elaboration_datatype_schema_body(owner, a[1], a[7], row, &label, &self);
		out->term = body ? apply(adapter, adapter->body, 13,
			(const struct ir_term *[]){a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[8], a[9], label, self, body}) : NULL;
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 13, &head, a) && head == adapter->body) {
		if (!ir_inferred_view(source->inferred, a[12], &certificate, &sequent)) { out->argument = 12; return 2; }
		if ((sequent.kind != IR_VALUE_TYPE && sequent.kind != IR_COMPUTATION_TYPE) || !ir_universe_level(sequent.classifier, NULL)) return -1;
		const struct ir_term *bound = ir_universe_max(owner->pi->pi, a[6], sequent.classifier); if (!bound) return -1;
		if (bound != a[6]) {
			/* A candidate is not an assurance. Rebuild its signature and every
			 * schema at the larger, freshly observed bound. */
			out->term = apply(adapter, adapter->start, 7,
				(const struct ir_term *[]){a[0], a[1], a[2], a[3], a[4], a[5], bound});
			return out->term ? 1 : -1;
		}
		const struct ir_term *body = a[12];
		if (sequent.kind == IR_VALUE_TYPE) body = ir_elaboration_native(source, owner->cbpv->f, 3,
			(const struct ir_term *[]){body, owner->cbpv->cbpv->total, owner->cbpv->cbpv->empty_effects});
		const struct ir_term *row = body ? ir_elaboration_native(source, owner->rules->schema, 4,
			(const struct ir_term *[]){a[7], body, a[10], a[11]}) : NULL;
		const struct ir_term *rows = row ? ir_elaboration_native(source, owner->rules->schemas_push, 2,
			(const struct ir_term *[]){row, a[9]}) : NULL;
		const struct ir_term *tail;
		if (!ir_datatype_schemas_view(data, a[8], NULL, &tail)) return -1;
		out->term = rows ? apply(adapter, adapter->scan, 10,
			(const struct ir_term *[]){a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], tail, rows}) : NULL;
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 4, &head, a) && (head == adapter->member || head == adapter->member_head)) {
		if (!ir_inferred_view(source->inferred, a[3], &certificate, &sequent)) { out->argument = 3; return 2; }
		if (!ir_value_judgement(&sequent)) return -1;
		const struct ir_term *family = NULL, *prefix = NULL;
		int viewed = code_family(owner, sequent.subject, &family, &prefix);
		if (viewed < 0) return -2;
		if (viewed != 1) {
			if (head == adapter->member_head) return -1;
			const struct ir_term *headed = ir_elaboration_native(source, source->conversion->proof_head, 1, &a[3]);
			out->term = headed ? apply(adapter, adapter->member_head, 4,
				(const struct ir_term *[]){a[0], a[1], a[2], headed}) : NULL;
			return out->term ? 1 : -1;
		}
		const struct ir_term *constructor = ir_datatype_namespace_constructor(owner->induction->rules->compute, family, a[2], prefix);
		const struct ir_term *environment = ir_elaboration_binding(source, a[1], sequent.subject, a[3]);
		const struct ir_term *selected = constructor && environment ? ir_elaboration_context(source, a[0], environment, constructor) : NULL;
		/* Selecting a schema can otherwise discard the namespace producer. */
		out->term = selected ? ir_elaboration_native(source, owner->rules->verifier->proof_require, 2,
			(const struct ir_term *[]){a[3], selected}) : NULL;
		return out->term ? 1 : -1;
	}
	return 0;
}

int ir_elaboration_declaration_init(struct ir_elaboration_declaration *adapter, struct ir_elaboration_datatype *datatype)
{
	if (datatype->declaration || datatype->source->inferred->verifier->active) return 0;
	*adapter = (struct ir_elaboration_declaration){.datatype = datatype};
	struct ir_language *language = datatype->rules->data->language;
	adapter->start = ir_stage_symbol(language, IR_STAGE_DECLARATION_START);
	adapter->ready = ir_stage_symbol(language, IR_STAGE_DECLARATION_READY);
	adapter->scan = ir_stage_symbol(language, IR_STAGE_DECLARATION_SCAN);
	adapter->body = ir_stage_symbol(language, IR_STAGE_DECLARATION_BODY);
	adapter->member = ir_stage_symbol(language, IR_STAGE_DECLARATION_MEMBER_V2);
	adapter->member_head = ir_stage_symbol(language, IR_STAGE_DECLARATION_MEMBER_HEAD);
	adapter->captures = ir_stage_symbol(language, IR_STAGE_DECLARATION_CAPTURES);
	if (!adapter->start || !adapter->ready || !adapter->scan || !adapter->body || !adapter->member || !adapter->member_head || !adapter->captures) return 0;
	datatype->declaration = adapter; return 1;
}
