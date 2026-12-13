#include "inferred.h"
#include "module.h"
#include "declaration.h"
#include "store.h"
#include "memory.h"

#include <stdlib.h>

static const char descriptor_owner;

int ir_inferred_init(struct ir_inferred *inferred, struct ir_verifier *verifier)
{
	*inferred = (struct ir_inferred){.verifier = verifier};
	const struct ir_object *object = ir_object_create(verifier->language->graph, IR_SEMANTIC, &descriptor_owner, NULL);
	inferred->constructor = object ? ir_reference(verifier->language->graph, object) : NULL;
	inferred->detailed = ir_language_intrinsic(verifier->language, "inferred_v2", &descriptor_owner);
	inferred->derivation = ir_language_intrinsic(verifier->language, "inferred_derivation_v1", &descriptor_owner);
	inferred->binding = ir_language_intrinsic(verifier->language, "inferred_binding_v1", &descriptor_owner);
	return inferred->constructor && inferred->detailed && inferred->derivation && inferred->binding &&
		ir_language_register(verifier->language, "inferred_v1", inferred->constructor);
}

const struct ir_term *ir_inferred_detailed(struct ir_inferred *inferred, const struct ir_term *certificate,
	const struct ir_sequent *sequent, const struct ir_term *details)
{
	struct ir_graph *graph = inferred->verifier->language->graph;
	const struct ir_term *term = ir_application(graph, inferred->detailed, certificate);
	term = term ? ir_application(graph, term, ir_sequent_term(inferred->verifier, sequent)) : NULL;
	return term && details ? ir_application(graph, term, details) : NULL;
}

const struct ir_term *ir_inferred_term(struct ir_inferred *inferred, const struct ir_term *certificate, const struct ir_sequent *sequent)
{
	struct ir_graph *graph = inferred->verifier->language->graph;
	return ir_application(graph, ir_application(graph, inferred->constructor, certificate), ir_sequent_term(inferred->verifier, sequent));
}

int ir_inferred_view(const struct ir_inferred *inferred, const struct ir_term *term,
	const struct ir_term **certificate, struct ir_sequent *sequent)
{
	const struct ir_term *head, *arguments[3];
	int basic = ir_spine(term, 2, &head, arguments) && head == inferred->constructor;
	if ((!basic && (!ir_spine(term, 3, &head, arguments) || head != inferred->detailed)) ||
		!ir_sequent_view(inferred->verifier, arguments[1], sequent)) return 0;
	if (certificate) *certificate = arguments[0];
	return 1;
}

static const struct ir_term *details(const struct ir_inferred *inferred, const struct ir_term *descriptor)
{
	const struct ir_term *head, *arguments[3];
	return ir_spine(descriptor, 3, &head, arguments) && head == inferred->detailed &&
		ir_sequent_view(inferred->verifier, arguments[1], NULL) ? arguments[2] : NULL;
}

const struct ir_term *ir_inferred_derivation(struct ir_inferred *inferred, const struct ir_term *typed_certificate)
{
	struct ir_graph *graph = inferred->verifier->language->graph;
	return typed_certificate ? ir_application(graph, inferred->derivation, typed_certificate) : NULL;
}

struct derivation_pair { const struct ir_term *certificate, *typed; };

/* Only the differing operation/premise skeleton is visited. Identical raw
 * parameters stop immediately; descriptor premises become their exact claims.
 * The pair memo also bounds malformed shared input without replaying proofs. */
static int derivation_link(const struct ir_inferred *inferred, const struct ir_term *certificate,
	const struct ir_term *typed)
{
	struct derivation_pair *stack = NULL;
	size_t count = 0, capacity = 0;
	struct ir_table seen = {0}; int result = -1;
	if (!ir_reserve((void **)&stack, &capacity, 1, sizeof(*stack))) goto done;
	stack[count++] = (struct derivation_pair){certificate, typed};
	while (count) {
		struct derivation_pair pair = stack[--count];
		if (pair.certificate == pair.typed) continue;
		struct ir_entry *entry = ir_table_find(&seen, pair.certificate, pair.typed, 0);
		if (entry && entry->first) continue;
		if (!ir_table_put(&seen, pair.certificate, pair.typed, 0, pair.typed)) goto done;
		const struct ir_term *proof;
		struct ir_sequent sequent;
		if (ir_inferred_view(inferred, pair.typed, &proof, &sequent)) {
			struct ir_verifier *verifier = inferred->verifier;
			const struct ir_term *claim = ir_proof(verifier, verifier->proof_claim, 5,
				(const struct ir_term *[]){proof, verifier->sorts[sequent.kind], sequent.context, sequent.subject, sequent.classifier});
			if (!claim) goto done;
			if (claim != pair.certificate) { result = 0; goto done; }
			continue;
		}
		if (pair.certificate->kind != pair.typed->kind) { result = 0; goto done; }
		if (pair.typed->kind == IR_REFERENCE) {
			if (pair.certificate->as.reference != pair.typed->as.reference) { result = 0; goto done; }
		} else if (pair.typed->kind == IR_LAMBDA) {
			if (pair.certificate->as.lambda.binder != pair.typed->as.lambda.binder) { result = 0; goto done; }
			if (!ir_reserve((void **)&stack, &capacity, count + 1, sizeof(*stack))) goto done;
			stack[count++] = (struct derivation_pair){pair.certificate->as.lambda.body, pair.typed->as.lambda.body};
		} else {
			if (!ir_reserve((void **)&stack, &capacity, count + 2, sizeof(*stack))) goto done;
			stack[count++] = (struct derivation_pair){pair.certificate->as.application.function, pair.typed->as.application.function};
			stack[count++] = (struct derivation_pair){pair.certificate->as.application.argument, pair.typed->as.application.argument};
		}
	}
	result = 1;
done:
	free(stack); free(seen.entries); return result;
}

int ir_inferred_derivation_view(const struct ir_inferred *inferred, const struct ir_term *descriptor,
	const struct ir_term **typed_certificate)
{
	const struct ir_term *term = details(inferred, descriptor), *head, *typed, *certificate;
	if (!term || !ir_spine(term, 1, &head, &typed) || head != inferred->derivation ||
		!ir_inferred_view(inferred, descriptor, &certificate, NULL)) return 0;
	int status = derivation_link(inferred, certificate, typed);
	if (status == 1 && typed_certificate) *typed_certificate = typed;
	return status;
}

const struct ir_term *ir_inferred_binding(struct ir_inferred *inferred, const struct ir_term *descriptor,
	const struct ir_term *origin)
{
	const struct ir_term *certificate;
	struct ir_sequent sequent;
	if (!ir_declaration_view(origin) || !ir_inferred_view(inferred, descriptor, &certificate, &sequent)) return NULL;
	struct ir_graph *graph = inferred->verifier->language->graph;
	const struct ir_term *term = ir_application(graph, inferred->binding, origin);
	term = term ? ir_application(graph, term, descriptor) : NULL;
	return term ? ir_inferred_detailed(inferred, certificate, &sequent, term) : NULL;
}

int ir_inferred_binding_view(const struct ir_inferred *inferred, const struct ir_term *descriptor,
	const struct ir_term **origin, const struct ir_term **original)
{
	const struct ir_term *term = details(inferred, descriptor), *head, *arguments[2];
	if (!term || !ir_spine(term, 2, &head, arguments) || head != inferred->binding ||
		!ir_declaration_view(arguments[0]) || !ir_inferred_view(inferred, arguments[1], NULL, NULL)) return 0;
	const struct ir_term *outer_proof, *inner_proof;
	struct ir_sequent outer, inner;
	if (!ir_inferred_view(inferred, descriptor, &outer_proof, &outer) ||
		!ir_inferred_view(inferred, arguments[1], &inner_proof, &inner) || outer_proof != inner_proof ||
		outer.kind != inner.kind || outer.context != inner.context || outer.subject != inner.subject || outer.classifier != inner.classifier) return 0;
	if (origin) *origin = arguments[0];
	if (original) *original = arguments[1];
	return 1;
}

const struct ir_term *ir_inferred_claim(struct ir_inferred *inferred, const struct ir_term *term)
{
	const struct ir_term *certificate;
	struct ir_sequent sequent;
	if (!ir_inferred_view(inferred, term, &certificate, &sequent)) return NULL;
	struct ir_verifier *verifier = inferred->verifier;
	return ir_proof(verifier, verifier->proof_claim, 5, (const struct ir_term *[]){certificate,
		verifier->sorts[sequent.kind], sequent.context, sequent.subject, sequent.classifier});
}

int ir_inferred_claim_view(const struct ir_inferred *inferred, const struct ir_term *term, struct ir_sequent *sequent)
{
	const struct ir_term *head, *arguments[5];
	if (!ir_spine(term, 5, &head, arguments) || head != inferred->verifier->proof_claim) return 0;
	for (size_t i = 0; i < IR_JUDGEMENT_COUNT; ++i) {
		if (arguments[1] != inferred->verifier->sorts[i]) continue;
		if (sequent) *sequent = (struct ir_sequent){(enum ir_judgement)i, arguments[2], arguments[3], arguments[4]};
		return 1;
	}
	return 0;
}

const struct ir_term *ir_inferred_obligation(struct ir_inferred *inferred, const struct ir_statement *statement)
{
	if (statement->kind == IR_DEFINITION || statement->kind == IR_REQUIRED)
		return ir_inferred_view(inferred, statement->term, NULL, NULL) ? ir_inferred_claim(inferred, statement->term) : statement->term;
	if (statement->kind != IR_EXPECTATION && statement->kind != IR_ASSURANCE) return NULL;
	struct ir_sequent sequent;
	if (!statement->type || !ir_inferred_view(inferred, statement->term, NULL, &sequent) ||
		(statement->kind == IR_EXPECTATION && sequent.kind != IR_VALUE && sequent.kind != IR_COMPUTATION)) return NULL;
	const struct ir_term *claim = ir_inferred_claim(inferred, statement->term);
	struct ir_verifier *verifier = inferred->verifier;
	return claim ? ir_proof(verifier, verifier->proof_claim, 5, (const struct ir_term *[]){claim,
		verifier->sorts[sequent.kind], sequent.context, sequent.subject, statement->type}) : NULL;
}

const struct ir_term *ir_inferred_require(struct ir_inferred *inferred, const struct ir_statement *statement,
	const struct ir_term *continuation)
{
	struct ir_verifier *verifier = inferred->verifier;
	if (!statement || !statement->term || !continuation || ir_verifier_exportable(verifier, statement->term) != 1 ||
		(statement->type && ir_verifier_exportable(verifier, statement->type) != 1)) return NULL;
	const struct ir_term *required = ir_inferred_obligation(inferred, statement);
	return required ? ir_proof(verifier, verifier->proof_require, 2,
		(const struct ir_term *[]){required, continuation}) : NULL;
}
