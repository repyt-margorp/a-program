#ifndef __DATATYPE_VERIFY_H__
#define __DATATYPE_VERIFY_H__

#include "datatype.h"
#include "pi_verify.h"
#include "cbpv_verify.h"
#include "scalar.h"

/* Native formation/introduction. State is borrowed until verifier destruction;
 * execution is a separate pure owner and HOTT laws are not implied. */
struct ir_datatype_verifier {
	struct ir_datatypes *data;
	struct ir_pi *pi;
	struct ir_cbpv *cbpv;
	struct ir_verifier *verifier;
	struct ir_conversion *conversion;
	const struct ir_term *signature_class, *schema_class, *schemas_class, *schema_check;
	const struct ir_term *constructor_check;
	const struct ir_term *signature, *schema, *schemas_empty, *schemas_push, *type, *constructor;
	const struct ir_term *constructor_type;
	const struct ir_term *value_family;
	const struct ir_term *captures_class, *captures_empty, *captures_push, *capture;
	const struct ir_term *signature_push, *signature_kind;
	const struct ir_term *code;
	const struct ir_term *relation_schemas;
};
int ir_datatype_verifier_init(struct ir_datatype_verifier *, struct ir_datatypes *, struct ir_pi_verifier *, struct ir_cbpv_verifier *);
/* Descriptive judgement views only, not admission. Signature identity is
 * retained; only fully applied family codes supply indexed fiber types. */
int ir_datatype_signature_view(const struct ir_datatype_verifier *, const struct ir_sequent *, const struct ir_term **universe);
int ir_datatype_schemas_type_view(const struct ir_datatype_verifier *, const struct ir_sequent *, const struct ir_term **universe);
int ir_datatype_schemas_judgement_view(const struct ir_datatype_verifier *, const struct ir_sequent *,
	const struct ir_term **universe, const struct ir_term **signature);
/* Construction from an already freshly checked schemas premise. A caller's
 * displayed sequent alone is not evidence for any returned term. */
int ir_datatype_family_type(struct ir_datatype_verifier *, const struct ir_sequent *schemas,
	const struct ir_term *seal, const struct ir_term **bound, const struct ir_term **family, const struct ir_term **type);
int ir_datatype_family_code(struct ir_datatype_verifier *, const struct ir_sequent *schemas,
	const struct ir_term *seal, const struct ir_term **bound, const struct ir_term **family, const struct ir_term **code);
/* Shared recipe conclusion for checked code and complete ordinary rows.
 * The owning native rule checks same-context or a matching typed boundary;
 * a non-NULL action template selects the scoped recipe. */
int ir_datatype_relation_recipe(struct ir_datatype_verifier *, const struct ir_sequent *code,
	const struct ir_sequent *rows, const struct ir_term *original, const struct ir_term *action,
	struct ir_conclusion *);
struct ir_rule ir_datatype_verifier_rule(struct ir_datatype_verifier *);

#endif
