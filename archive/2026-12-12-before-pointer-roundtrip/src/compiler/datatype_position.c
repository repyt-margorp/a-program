#include "datatype_position.h"
#include "store.h"

#include <stdlib.h>

int ir_datatype_position_read(struct ir_datatypes *data, struct ir_pi *pi, struct ir_cbpv *cbpv,
	const struct ir_object *self, const struct ir_term *signature,
	const struct ir_term *type, const struct ir_term *value, struct ir_datatype_position *output)
{
	struct ir_graph *graph = data->language->graph;
	int computation = 0;
	for (;;) {
		const struct ir_term *indices, *child, *domain, *body, *parts[3];
		const struct ir_object *binder;
		if (!computation) {
			int leaf = ir_datatype_self_indices(data, cbpv, self, signature, type, &indices);
			if (leaf < 0) return -1;
			if (leaf) {
				if (output) { output->indices = indices; output->value = value; }
				return 1;
			}
			if (!ir_cbpv_view(cbpv, IR_CBPV_U, type, &child)) return 0;
			type = child; computation = 1;
			if (output) {
				value = ir_cbpv_apply(cbpv, IR_CBPV_FORCE, 1, &value);
				if (!value) return -1;
			}
		} else if (ir_pi_view(pi, type, &domain, &binder, &body)) {
			int occurs = ir_free_occurs(domain, self);
			if (occurs) return occurs < 0 ? -1 : 0;
			if (output) {
				const struct ir_object *fresh = ir_object_create(graph, IR_BINDER, binder->owner, binder->payload);
				const struct ir_term *key = fresh ? ir_reference(graph, fresh) : NULL;
				if (!key || !ir_reserve((void **)&output->binders, &output->capacity,
					output->count + 1, sizeof(*output->binders))) return -1;
				output->binders[output->count++] = (struct ir_pi_parameter){domain, fresh};
				body = ir_substitute(graph, body, 1, &(struct ir_binding){binder, key});
				value = ir_application(graph, value, key);
				if (!body || !value) return -1;
			}
			type = body;
		} else {
			if (!ir_cbpv_view(cbpv, IR_CBPV_F, type, parts) ||
				parts[0] != cbpv->total || parts[1] != cbpv->empty_effects) return 0;
			type = parts[2]; computation = 0;
			if (output) {
				value = ir_cbpv_apply(cbpv, IR_CBPV_EXTRACT, 1, &value);
				if (!value) return -1;
			}
		}
	}
}

const struct ir_term *ir_datatype_position_abstract(struct ir_pi *pi,
	const struct ir_datatype_position *position, const struct ir_term *body, int introduction)
{
	return ir_pi_parameters(pi, introduction, position->count, position->binders, body);
}

void ir_datatype_position_destroy(struct ir_datatype_position *position)
{
	free(position->binders); *position = (struct ir_datatype_position){0};
}
