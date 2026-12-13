#include "datatype_signature.h"
#include "store.h"

#include <stdlib.h>

struct index_field {
	const struct ir_term *domain, *bound;
	const struct ir_object *binder;
};

int ir_datatype_signature_kind(struct ir_datatypes *data, struct ir_pi *pi, struct ir_cbpv *cbpv,
	const struct ir_term *signature, const struct ir_term *fiber_bound,
	const struct ir_term **kind, const struct ir_term **kind_bound)
{
	*kind = NULL; *kind_bound = NULL;
	if (!ir_universe_level(fiber_bound, NULL)) return 0;
	struct index_field *fields = NULL;
	size_t count = 0, capacity = 0;
	int status = 0;
	while (signature != data->indices_empty) {
		struct index_field field;
		if (!ir_datatype_indices_view(data, signature, &field.domain, &field.bound, &field.binder, &signature) ||
			!ir_universe_level(field.bound, NULL)) goto done;
		if (!ir_reserve((void **)&fields, &capacity, count + 1, sizeof(*fields))) { status = -1; goto done; }
		fields[count++] = field;
	}
	const struct ir_term *result = fiber_bound, *level = ir_universe_successor(pi, fiber_bound);
	for (size_t i = count; result && level && i; --i) {
		result = ir_cbpv_apply(cbpv, IR_CBPV_F, 3, (const struct ir_term *[]){cbpv->total, cbpv->empty_effects, result});
		result = result ? ir_pi_type(pi, fields[i - 1].domain, fields[i - 1].binder, result) : NULL;
		result = result ? ir_cbpv_apply(cbpv, IR_CBPV_U, 1, &result) : NULL;
		level = ir_universe_max(pi, fields[i - 1].bound, level);
	}
	if (!result || !level) { status = -1; goto done; }
	*kind = result; *kind_bound = level; status = 1;
done:
	free(fields); return status;
}

const struct ir_term *ir_datatype_code_apply(struct ir_datatypes *data, struct ir_cbpv *cbpv,
	const struct ir_term *code, const struct ir_term *indices)
{
	while (code && indices != data->indices_empty) {
		const struct ir_term *value;
		if (!ir_datatype_arguments_view(data, indices, &value, &indices)) return NULL;
		code = ir_cbpv_apply(cbpv, IR_CBPV_FORCE, 1, &code);
		code = code ? ir_application(data->language->graph, code, value) : NULL;
		code = code ? ir_cbpv_apply(cbpv, IR_CBPV_EXTRACT, 1, &code) : NULL;
	}
	return code;
}

int ir_datatype_signature_drop(struct ir_datatypes *data, const struct ir_term *signature,
	const struct ir_term *indices, const struct ir_term **remaining)
{
	while (indices != data->indices_empty) {
		const struct ir_term *value, *tail;
		const struct ir_object *binder;
		if (!ir_datatype_arguments_view(data, indices, &value, &indices) ||
			!ir_datatype_indices_view(data, signature, NULL, NULL, &binder, &tail)) return 0;
		signature = ir_substitute(data->language->graph, tail, 1, &(struct ir_binding){binder, value});
		if (!signature) return -1;
	}
	*remaining = signature; return 1;
}

int ir_datatype_self_indices(struct ir_datatypes *data, struct ir_cbpv *cbpv, const struct ir_object *self,
	const struct ir_term *signature, const struct ir_term *term, const struct ir_term **indices)
{
	const struct ir_term *result = data->indices_empty, *application;
	while (ir_cbpv_view(cbpv, IR_CBPV_EXTRACT, term, &application)) {
		const struct ir_term *prefix;
		if (application->kind != IR_APPLICATION || !ir_cbpv_view(cbpv, IR_CBPV_FORCE, application->as.application.function, &prefix)) return 0;
		int occurs = ir_free_occurs(application->as.application.argument, self);
		if (occurs) return occurs < 0 ? -1 : 0;
		result = ir_datatype_arguments_push(data, application->as.application.argument, result);
		if (!result) return -1;
		term = prefix;
	}
	if (!ir_reference_is(term, self)) return 0;
	const struct ir_term *cursor = result;
	while (signature != data->indices_empty) {
		if (!ir_datatype_indices_view(data, signature, NULL, NULL, NULL, &signature) ||
			!ir_datatype_arguments_view(data, cursor, NULL, &cursor)) return 0;
	}
	if (cursor != data->indices_empty) return 0;
	*indices = result; return 1;
}
