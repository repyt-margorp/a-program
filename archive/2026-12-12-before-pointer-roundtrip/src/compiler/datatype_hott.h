#ifndef __DATATYPE_HOTT_H__
#define __DATATYPE_HOTT_H__

#include "datatype_verify.h"
#include "datatype_compute.h"
#include "hott_boundary.h"

struct ir_datatype_hott {
	struct ir_datatype_verifier *formation;
	struct ir_hott_boundaries *boundaries;
	const struct ir_term *constructor, *path, *relation_schemas;
};
/* Raw equations share the existing Pi/CBPV action traversal. Register before
 * the qualified conversion registry is sealed. Neither function admits data. */
int ir_datatype_actions(struct ir_datatype_compute *, struct ir_hott *);
int ir_datatype_hott_init(struct ir_datatype_hott *, struct ir_datatype_verifier *, struct ir_hott_boundaries *);

#endif
