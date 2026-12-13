#include "constructor_pattern.h"
#include "scalar.h"

#include <string.h>

int ir_datatype_constructor_disjoint(struct ir_datatypes *data,
	const struct ir_term *left, const struct ir_term *right)
{
	const struct ir_term *left_family, *right_family, *left_label, *right_label;
	if (!ir_datatype_value_view(data, left, &left_family, &left_label, NULL) ||
		!ir_datatype_value_view(data, right, &right_family, &right_label, NULL)) return 0;
	int equal = ir_alpha_equal(left_family, right_family);
	if (equal != 1) return equal < 0 ? -1 : 0;
	const char *l = ir_label_view(left_label, IR_LABEL_CONSTRUCTOR);
	const char *r = ir_label_view(right_label, IR_LABEL_CONSTRUCTOR);
	return l && r && strcmp(l, r) != 0;
}
