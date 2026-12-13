#ifndef __ELABORATION_APPLICATION_H__
#define __ELABORATION_APPLICATION_H__

#include "elaboration_pi.h"
#include "datatype.h"

/* Pi prefix proposals and checking. The existing argument cells are borrowed
 * solely as inert sequences; datatype formation supplies no application rule. */
struct ir_elaboration_application {
	struct ir_elaboration_pi *pi;
	struct ir_datatypes *sequences;
	const struct ir_term *start, *typed, *find, *head, *arguments, *argument;
	const struct ir_term *prefix, *build, *match, *matched, *apply;
};
int ir_elaboration_application_init(struct ir_elaboration_application *, struct ir_elaboration_pi *, struct ir_datatypes *);
int ir_elaboration_application_reduce(struct ir_elaboration_application *, struct ir_graph *,
	const struct ir_term *, struct ir_reduction *);

#endif
