#include "elaboration_graph_observation.h"
#include "elaboration_graph_scope.h"
#include "elaboration_graph_recursion.h"
#include "elaboration_induction.h"
#include "declaration.h"
#include "memory.h"

#include <stdlib.h>

static const struct ir_term *apply(struct ir_elaboration_graph *owner, const struct ir_term *op,
	size_t count, const struct ir_term *const *arguments)
{ return ir_elaboration_apply(owner->datatype->source, op, count, arguments); }

int ir_elaboration_graph_observe(struct ir_elaboration_graph *owner, const struct ir_term *descriptor,
	const struct ir_term *operation, size_t count, const struct ir_sequent *premises,
	const struct ir_term *code, const struct ir_term **observation, const struct ir_term **record)
{
	*record = NULL;
	struct ir_elaboration *source = owner->datatype->source;
	struct ir_cbpv *cbpv = owner->datatype->cbpv->cbpv;
	struct ir_datatype_induction_verifier *rules = owner->datatype->induction->rules;
	struct ir_datatypes *data = rules->formation->data;
	const struct ir_term *head, *a[5], *body = code, *identity;
	if (!operation) {
		const struct ir_term *value;
		int thunk = ir_cbpv_view(cbpv, IR_CBPV_THUNK, body, &value);
		if (thunk) body = value;
		if (!ir_spine(body, 1, &head, &identity) || head != owner->named_call) return 0;
		*observation = thunk ? ir_cbpv_apply(cbpv, IR_CBPV_THUNK, 1, &identity) : identity;
		return *observation ? 1 : -2;
	}
	if (ir_spine(operation, 1, &head, a) && head == owner->datatype->cbpv->extract) {
		struct ir_sequent value;
		const struct ir_term *type;
		if (ir_inferred_view(source->inferred, descriptor, NULL, &value) && value.kind == IR_VALUE &&
			ir_cbpv_view(cbpv, IR_CBPV_U, value.classifier, &type)) {
			*observation = owner->probe_phase; return 1;
		}
	}
	size_t discriminant;
	if (count == 5 && ir_spine(operation, 5, &head, a) && head == rules->induction) discriminant = 3;
	else if (count == 4 && ir_spine(operation, 4, &head, a) && head == rules->uniform_induction) discriminant = 2;
	else return 0;
	struct ir_sequent frame, rows;
	const struct ir_term *family, *motive;
	if (!(ir_inferred_view(source->inferred, a[0], NULL, &frame) || ir_inferred_claim_view(source->inferred, a[0], &frame)) ||
		!ir_inferred_view(source->inferred, a[1], NULL, &rows) ||
		!ir_datatype_motive_view(rules, &frame, &family, &motive, NULL) || !premises) return -1;
	int recursive = 0;
	const struct ir_term *branches = rows.subject;
	while (branches != data->branches_empty) {
		const struct ir_term *parts[2], *label, *raw;
		if (!ir_spine(branches, 2, &head, parts) || head != data->branches_push ||
			!ir_datatype_branch_view(data, parts[0], &label, &raw)) return -1;
		struct ir_datatype_branch_description description = {0};
		int status = ir_datatype_describe_branch(rules->compute, family, label, motive, 0, &description);
		if (status != 1) {
			ir_datatype_branch_description_destroy(&description); return status < 0 ? -2 : -1;
		}
		unsigned char *used = description.count ? ir_calloc(description.count, 1) : NULL;
		if (description.count && !used) { ir_datatype_branch_description_destroy(&description); return -2; }
		const struct ir_term *branch = ir_elaboration_graph_branch_code(owner, &description, raw, used);
		for (size_t i = 0; branch && i < description.count; ++i) recursive |= used[i];
		free(used); ir_datatype_branch_description_destroy(&description);
		if (!branch) return -2;
		branches = parts[1];
	}
	identity = ir_declaration(data->language);
	const struct ir_term *flag = recursive ? data->branches_empty : data->arguments_empty;
	*record = identity ? apply(owner, owner->observed, 3, (const struct ir_term *[]){identity, descriptor, flag}) : NULL;
	*observation = identity ? apply(owner, owner->observation, 2,
		(const struct ir_term *[]){identity, premises[discriminant].subject}) : NULL;
	return *record && *observation ? 1 : -2;
}

/* Private call keys are free binder references in probe code only. Resolve
 * them in one simultaneous Core substitution; descriptor registries never
 * enter beta and no function origin is inferred from code shape. */
const struct ir_term *ir_elaboration_graph_probe_resolve(struct ir_elaboration_graph *owner,
	const struct ir_term *probe, const struct ir_term *registry)
{
	struct ir_datatypes *data = owner->datatype->rules->data;
	struct ir_binding *bindings = NULL;
	size_t count = 0, capacity = 0;
	const struct ir_term *result = NULL, *record, *fields[5];
	while (registry != data->arguments_empty) {
		if (!ir_datatype_arguments_view(data, registry, &record, &registry)) goto done;
		if (!ir_elaboration_graph_callee_view(owner, record, fields)) continue;
		const struct ir_term *child = ir_elaboration_graph_registry_projection(owner, fields[4], 2);
		if (fields[0]->kind != IR_REFERENCE || fields[0]->as.reference->kind != IR_BINDER) goto done;
		child = child ? ir_cbpv_apply(owner->datatype->cbpv->cbpv, IR_CBPV_FORCE, 1, &child) : owner->probe_phase;
		if (!child || !ir_reserve((void **)&bindings, &capacity, count + 1, sizeof(*bindings))) goto done;
		bindings[count++] = (struct ir_binding){fields[0]->as.reference, child};
	}
	result = ir_substitute(data->language->graph, probe, count, bindings);
done:
	free(bindings); return result;
}

int ir_elaboration_graph_probe_case(struct ir_elaboration_graph *owner, struct ir_table *observations,
	const struct ir_term *probe, const struct ir_term *arguments, const struct ir_term *fixed)
{
	if (!probe) return 0;
	struct ir_datatypes *data = owner->datatype->rules->data;
	struct ir_cbpv *cbpv = owner->datatype->cbpv->cbpv;
	const struct ir_term *body, *domain, *tail, *actual, *head, *parts[3];
	const struct ir_object *binder;
	struct ir_binding *bindings = NULL;
	size_t count = 0, capacity = 0;
	int result = 0;
	if (!ir_cbpv_view(cbpv, IR_CBPV_THUNK, probe, &body)) return 0;
	while (arguments != data->arguments_empty && ir_typed_lambda_view(owner->datatype->pi->pi, body, &domain, &binder, &tail)) {
		if (!ir_datatype_arguments_view(data, arguments, &actual, &arguments) ||
			!ir_reserve((void **)&bindings, &capacity, count + 1, sizeof(*bindings))) { result = -1; goto done; }
		bindings[count++] = (struct ir_binding){binder, actual}; body = tail;
	}
	for (;;) {
		if (ir_spine(body, 2, &head, parts) && head == owner->observation) break;
		if (ir_cbpv_view(cbpv, IR_CBPV_BIND, body, parts) || ir_cbpv_view(cbpv, IR_CBPV_EXTRACT, body, parts) ||
			ir_cbpv_view(cbpv, IR_CBPV_RETURN, body, parts)) { body = parts[0]; continue; }
		if (body->kind != IR_APPLICATION) goto done;
		body = body->as.application.function;
	}
	struct ir_entry *entry = ir_table_find(observations, parts[0], NULL, 0);
	if (!entry || !entry->first || !ir_spine(entry->value, 3, &head, parts) || head != owner->observed ||
		parts[2] != data->arguments_empty) goto done;
	const struct ir_term *tag[2];
	if (!ir_spine(body, 2, &head, tag)) goto done;
	const struct ir_term *discriminant = ir_substitute(data->language->graph, tag[1], count, bindings);
	if (!discriminant) { result = -1; goto done; }
	while (fixed != data->arguments_empty) {
		if (!ir_datatype_arguments_view(data, fixed, &actual, &fixed)) { result = -1; goto done; }
		if (discriminant == actual && actual->kind == IR_REFERENCE && actual->as.reference->kind == IR_BINDER) goto done;
	}
	result = 1;
done:
	free(bindings); return result;
}
