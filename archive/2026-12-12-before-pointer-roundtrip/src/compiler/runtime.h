#ifndef __RUNTIME_H__
#define __RUNTIME_H__

#include "checkpoint.h"
#include "inferred.h"
#include "pi_verify.h"
#include "cbpv_hott.h"
#include "pi_family.h"
#include "rewrite.h"
#include "freshness.h"
#include "datatype_verify.h"
#include "datatype_compute.h"
#include "datatype_induction_verify.h"
#include "datatype_hott.h"

/* Checking and inert vocabulary only. Executable expression planning belongs
 * to optional clients; Core and semantic owners remain independent. */
struct ir_runtime {
	struct ir_graph *graph;
	struct ir_language language;
	struct ir_scalars scalars;
	struct ir_pi pi;
	struct ir_cbpv cbpv;
	struct ir_datatypes datatypes;
	struct ir_datatype_compute data_compute;
	struct ir_hott hott;
	struct ir_verifier verifier;
	struct ir_conversion conversion;
	struct ir_context_maps maps;
	struct ir_pi_verifier pi_rules;
	struct ir_cbpv_verifier cbpv_rules;
	struct ir_datatype_verifier data_rules;
	struct ir_datatype_induction_verifier induction_rules;
	struct ir_datatype_hott data_hott;
	struct ir_hott_verifier hott_rules;
	struct ir_hott_boundaries boundaries;
	struct ir_cbpv_hott cbpv_hott;
	struct ir_pi_families pi_families;
	struct ir_inferred inferred;
	struct ir_rewriter rewriter;
	struct ir_freshness freshness;
	struct ir_checkpoints checkpoints;
	struct ir_root_scope roots;
};
int ir_runtime_init(struct ir_runtime *);
/* Refuse destruction while verification/checkpoint handles borrow the runtime. */
int ir_runtime_destroy(struct ir_runtime *);

#endif
