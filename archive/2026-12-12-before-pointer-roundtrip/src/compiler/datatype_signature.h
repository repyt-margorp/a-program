#ifndef __DATATYPE_SIGNATURE_H__
#define __DATATYPE_SIGNATURE_H__

#include "datatype.h"
#include "pi.h"
#include "cbpv.h"

/* Descriptive K(empty)=U_j, K(A::S)=U(Pi i:A.F TOTAL empty K(S)).
 * Stored domain bounds are untrusted until their signature is freshly checked.
 * Return 1 with kind/bound, 0 malformed, -1 resource failure. No checking or
 * evaluation occurs here; all binders remain ordinary protected Core Lambdas. */
int ir_datatype_signature_kind(struct ir_datatypes *, struct ir_pi *, struct ir_cbpv *,
	const struct ir_term *signature, const struct ir_term *fiber_bound,
	const struct ir_term **kind, const struct ir_term **kind_bound);
/* The same curried value-code application used by native Pi/F/U evidence.
 * Index vectors use argument-push cells ending at indices_empty. */
const struct ir_term *ir_datatype_code_apply(struct ir_datatypes *, struct ir_cbpv *,
	const struct ir_term *code, const struct ir_term *indices);
int ir_datatype_signature_drop(struct ir_datatypes *, const struct ir_term *signature,
	const struct ir_term *indices, const struct ir_term **remaining);
/* Recognize a complete positive self application, with self-free indices.
 * This is descriptive shape checking, not index typing. */
int ir_datatype_self_indices(struct ir_datatypes *, struct ir_cbpv *, const struct ir_object *self,
	const struct ir_term *signature, const struct ir_term *term, const struct ir_term **indices);

#endif
