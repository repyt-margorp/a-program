#include "elaboration_match.h"
#include "memory.h"

#include <stdlib.h>

/* Complete syntax only. Beta at the actual uniform parameters recovers the
 * authored motive; native induction checks the full generalized candidate. */
int ir_elaboration_match_parameters(struct ir_elaboration_match *adapter,
	const struct ir_term *family, const struct ir_term *indices,
	const struct ir_term **motive, const struct ir_term **branches)
{
	struct ir_datatype_compute *owner = adapter->induction->rules->compute;
	struct ir_datatypes *data = owner->data;
	struct ir_graph *graph = data->language->graph;
	const struct ir_term *signature, *cursor = *motive;
	size_t expected = 1, supplied = 0;
	if (!ir_datatype_family_view(data, family, NULL, NULL, &signature, NULL)) return -1;
	while (signature != data->indices_empty) {
		if (!ir_datatype_indices_view(data, signature, NULL, NULL, NULL, &signature) || expected == SIZE_MAX) return -1;
		++expected;
	}
	while (cursor->kind == IR_LAMBDA) { ++supplied; cursor = cursor->as.lambda.body; }
	if (!supplied || supplied >= expected) return 0;
	size_t omitted = expected - supplied, uniform;
	int prefix = ir_datatype_uniform_prefix(owner, family, omitted, &uniform);
	if (prefix != 1) return prefix;
	if (uniform != omitted) return 0;
	if (omitted > SIZE_MAX / sizeof(const struct ir_term *)) return -2;
	const struct ir_term **actuals = ir_malloc(omitted * sizeof(*actuals));
	if (!actuals) return -2;
	int status = -1;
	for (size_t i = 0; i < omitted; ++i)
		if (!ir_datatype_arguments_view(data, indices, &actuals[i], &indices)) goto done;
	const struct ir_term *rows = *branches, *result = data->branches_empty, *completed = *motive;
	while (rows != data->branches_empty) {
		const struct ir_term *head, *entry[2], *label, *body;
		if (!ir_spine(rows, 2, &head, entry) || head != data->branches_push ||
			!ir_datatype_branch_view(data, entry[0], &label, &body)) goto done;
		struct ir_datatype_branch_description description = {0};
		int described = ir_datatype_describe_branch(owner, family, label, NULL, 1, &description);
		if (described != 1) { ir_datatype_branch_description_destroy(&description); status = -2; goto done; }
		cursor = body; supplied = 0;
		while (cursor->kind == IR_LAMBDA && cursor->as.lambda.body->kind == IR_LAMBDA) {
			++supplied; cursor = cursor->as.lambda.body->as.lambda.body;
		}
		size_t missing = supplied <= description.count ? description.count - supplied : 0;
		if (missing < omitted) { ir_datatype_branch_description_destroy(&description); goto done; }
		for (size_t i = 0; i < missing; ++i) if (!description.fields[i].index) {
			ir_datatype_branch_description_destroy(&description); goto done;
		}
		ir_datatype_branch_description_destroy(&description);
		/* Include every omitted field, preserving the original trailing-field
		 * convention. Only the uniform prefix abstracts captured actuals. */
		for (size_t i = missing; body && i; --i) {
			const struct ir_term *abstraction;
			if (i <= omitted) abstraction = ir_abstract_term(graph, body, actuals[i - 1]);
			else {
				const struct ir_object *key = ir_object_create(graph, IR_BINDER, NULL, NULL);
				abstraction = key ? ir_lambda(graph, key, body) : NULL;
			}
			const struct ir_object *ih = ir_object_create(graph, IR_BINDER, NULL, NULL);
			body = abstraction && ih ? ir_lambda(graph, ih, abstraction->as.lambda.body) : NULL;
			body = body ? ir_lambda(graph, abstraction->as.lambda.binder, body) : NULL;
		}
		const struct ir_term *row = body ? ir_datatype_branch(data, label, body) : NULL;
		result = row ? ir_datatype_branches_push(data, row, result) : NULL;
		if (!result) { status = -2; goto done; }
		rows = entry[1];
	}
	for (size_t i = omitted; completed && i; --i) completed = ir_abstract_term(graph, completed, actuals[i - 1]);
	result = completed ? ir_datatype_branches_reverse(data, result) : NULL;
	if (!result) { status = -2; goto done; }
	*motive = completed; *branches = result; status = 1;
done:
	free(actuals); return status;
}
