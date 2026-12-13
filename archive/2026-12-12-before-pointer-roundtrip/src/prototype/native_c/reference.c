#include "lower.h"

#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

static int label_is(const struct ir_term *left, const struct ir_term *right)
{
	const char *a = ir_label_view(left, IR_LABEL_CONSTRUCTOR), *b = ir_label_view(right, IR_LABEL_CONSTRUCTOR);
	return a && b && !strcmp(a, b);
}

/* Differential execution through existing native equations only. This file
 * belongs to the artifact frontend, never to generated target executables. */
static const struct ir_term *input_list(struct nc_program *p, int argc, char **argv)
{
	const struct nc_native_abi *a = &p->native_abi;
	const struct ir_term *empty = p->data.arguments_empty;
	const struct ir_term *list = ir_datatype_value(&p->data, a->list, a->nil, empty);
	for (int i = argc; list && i; --i) {
		const unsigned char *text = (const unsigned char *)argv[i - 1]; uint32_t value = 0;
		if (!*text) return NULL;
		while (*text) {
			if (*text < '0' || *text > '9' || value > (UINT32_MAX - (*text - '0')) / 10) return NULL;
			value = value * 10 + *text++ - '0';
		}
		const struct ir_term *number = ir_datatype_value(&p->data, a->nat, a->zero, empty);
		for (uint32_t j = 0; number && j < value; ++j) {
			const struct ir_term *fields = ir_datatype_arguments_push(&p->data, number, empty);
			number = fields ? ir_datatype_value(&p->data, a->nat, a->succ, fields) : NULL;
		}
		const struct ir_term *fields = number ? ir_datatype_arguments_push(&p->data, list, empty) : NULL;
		fields = fields ? ir_datatype_arguments_push(&p->data, number, fields) : NULL;
		list = fields ? ir_datatype_value(&p->data, a->list, a->cons, fields) : NULL;
	}
	return list;
}

static int output_list(struct nc_program *p, const struct ir_term *list, FILE *file)
{
	const struct nc_native_abi *a = &p->native_abi;
	uint32_t *numbers = NULL; size_t count = 0, capacity = 0; int status = 0;
	for (;;) {
		const struct ir_term *family, *label, *fields, *number, *tail;
		if (!ir_datatype_value_view(&p->data, list, &family, &label, &fields) || ir_alpha_equal(family, a->list) != 1) goto done;
		if (label_is(label, a->nil) && fields == p->data.arguments_empty) break;
		if (!label_is(label, a->cons) || !ir_datatype_arguments_view(&p->data, fields, &number, &fields) ||
			!ir_datatype_arguments_view(&p->data, fields, &tail, &fields) || fields != p->data.arguments_empty) goto done;
		uint32_t value = 0;
		for (;;) {
			if (!ir_datatype_value_view(&p->data, number, &family, &label, &fields) || ir_alpha_equal(family, a->nat) != 1) goto done;
			if (label_is(label, a->zero) && fields == p->data.arguments_empty) break;
			if (!label_is(label, a->succ) || value == UINT32_MAX || !ir_datatype_arguments_view(&p->data, fields, &number, &fields) ||
				fields != p->data.arguments_empty) goto done;
			++value;
		}
		if (!ir_reserve((void **)&numbers, &capacity, count + 1, sizeof(*numbers))) goto done;
		numbers[count++] = value; list = tail;
	}
	for (size_t i = 0; i < count; ++i) if (fprintf(file, "%s%" PRIu32, i ? " " : "", numbers[i]) < 0) goto done;
	status = fputc('\n', file) != EOF && !fflush(file);
done:
	free(numbers); return status;
}

int nc_program_reference(struct nc_program *p, int argc, char **argv, FILE *file)
{
	/* The reference uses the supported ordinary owners. Route observations
	 * through this scratch description and exclude borrowed HOTT callbacks. */
	p->cbpv.observe_state = &p->compute; p->cbpv.observe = ir_datatype_observe; p->cbpv.hott = NULL;
	const struct ir_term *input = input_list(p, argc, argv), *term = p->root->term;
	if (p->entry_force) term = ir_cbpv_apply(&p->cbpv, IR_CBPV_FORCE, 1, &term);
	term = term && input ? ir_application(p->scratch, term, input) : NULL;
	term = term ? ir_cbpv_apply(&p->cbpv, IR_CBPV_EXTRACT, 1, &term) : NULL;
	if (!term) return 0;
	const struct ir_rule rules[] = {ir_pi_rule(&p->pi), ir_cbpv_rule(&p->cbpv), ir_datatype_compute_rule(&p->compute)};
	struct ir_compute work;
	ir_compute_init(&work, p->scratch, rules, sizeof(rules) / sizeof(*rules), term, IR_NORMAL_FORM);
	enum ir_compute_status status = ir_compute_advance(&work, UINT64_C(50000000));
	fprintf(stderr, "native reference: %" PRIu64 " common contractions; status=%d\n", work.steps, status);
	return status == IR_COMPUTE_DONE && output_list(p, work.term, file);
}
