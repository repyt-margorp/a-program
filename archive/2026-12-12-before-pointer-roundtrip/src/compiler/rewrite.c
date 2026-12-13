#include "rewrite.h"

#include <string.h>

static const char proof_owner, data_owner;

static const struct ir_term *apply(struct ir_rewriter *rewriter, const struct ir_term *operation,
	size_t count, const struct ir_term *const *arguments)
{
	struct ir_graph *graph = rewriter->inferred->verifier->language->graph;
	for (size_t i = 0; operation && i < count; ++i) operation = ir_application(graph, operation, arguments[i]);
	return operation;
}

static int conclude(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	struct ir_rewriter *rewriter = state;
	const struct ir_term *head, *parts[3];
	if (!ir_label_view(arguments[4], IR_LABEL_REWRITE) || !ir_label_view(arguments[5], IR_LABEL_REWRITE) ||
		(premises[1].kind != IR_VALUE && premises[1].kind != IR_COMPUTATION) || premises[2].kind != premises[1].kind ||
		!ir_same_context(&premises[0], &premises[1]) || !ir_same_context(&premises[1], &premises[2]) || !ir_same_context(&premises[1], &premises[3]) ||
		!ir_spine(arguments[2], 1, &head, parts) || head != rewriter->hott->conversion->proof_reduce || parts[0] != arguments[1] ||
		ir_alpha_equal(premises[1].classifier, premises[2].classifier) != 1) return 0;
	const struct ir_term *descriptors[3];
	for (size_t i = 0; i < 3; ++i) {
		descriptors[i] = ir_inferred_term(rewriter->inferred, arguments[i + 1], &premises[i + 1]);
		if (!descriptors[i]) return -1;
	}
	const struct ir_term *subject = apply(rewriter, rewriter->result, 3, descriptors);
	const struct ir_term *classifier = apply(rewriter, rewriter->classifier, 4, (const struct ir_term *[]){arguments[1], arguments[0], arguments[4], arguments[5]});
	if (!subject || !classifier) return -1;
	conclusion->sequent = (struct ir_sequent){IR_LOCAL, premises[1].context, subject, classifier};
	const struct ir_term *continuation = ir_sequent_term(verifier, &conclusion->sequent);
	if (!continuation) return -1;
	return ir_hott_confirmation_check(rewriter->hott, &premises[0], &premises[1], &premises[2], &premises[3], continuation, &conclusion->computation);
}

static const struct ir_term *intrinsic(struct ir_rewriter *rewriter, const char *name)
{
	struct ir_language *language = rewriter->inferred->verifier->language;
	const struct ir_object *object = ir_object_create(language->graph, IR_SEMANTIC, &data_owner, NULL);
	const struct ir_term *term = object ? ir_reference(language->graph, object) : NULL;
	return term && ir_language_register(language, name, term) ? term : NULL;
}

int ir_rewriter_init(struct ir_rewriter *rewriter, struct ir_inferred *inferred, struct ir_hott_verifier *hott, struct ir_scalars *scalars)
{
	if (inferred->verifier != hott->verifier || scalars->language != hott->verifier->language || hott->verifier->active) return 0;
	*rewriter = (struct ir_rewriter){.inferred = inferred, .hott = hott, .scalars = scalars};
	rewriter->result = intrinsic(rewriter, "rewrite_result_v1");
	rewriter->classifier = intrinsic(rewriter, "rewritten_program_v1");
	rewriter->proof = ir_verifier_register(hott->verifier, "proof_rewrite_v1", &proof_owner, 6, 4, rewriter, conclude);
	return rewriter->result && rewriter->classifier && rewriter->proof;
}

const struct ir_term *ir_rewrite_request(struct ir_rewriter *rewriter, const struct ir_term *source, const struct ir_term *type,
	const struct ir_term *witness, const char *root_name, const char *type_name)
{
	struct ir_verifier *verifier = rewriter->inferred->verifier;
	const struct ir_term *reduced = ir_proof(verifier, rewriter->hott->conversion->proof_reduce, 1, &source);
	const struct ir_term *confirmation = ir_hott_confirmation_proof(rewriter->hott, type, source, reduced, witness);
	const struct ir_term *root = ir_label(rewriter->scalars, IR_LABEL_REWRITE, root_name, strlen(root_name));
	const struct ir_term *type_label = ir_label(rewriter->scalars, IR_LABEL_REWRITE, type_name, strlen(type_name));
	return ir_proof(verifier, rewriter->proof, 6, (const struct ir_term *[]){type, source, reduced, confirmation, root, type_label});
}

int ir_rewrite_view(struct ir_rewriter *rewriter, const struct ir_sequent *sequent,
	const struct ir_term **original, const struct ir_term **reduced, const struct ir_term **confirmation)
{
	const struct ir_term *head, *records[3], *keys[4];
	if (sequent->kind != IR_LOCAL || !ir_spine(sequent->classifier, 4, &head, keys) || head != rewriter->classifier ||
		!ir_spine(sequent->subject, 3, &head, records) || head != rewriter->result) return 0;
	for (size_t i = 0; i < 3; ++i)
		if (!ir_inferred_view(rewriter->inferred, records[i], NULL, NULL)) return 0;
	if (original) *original = records[0];
	if (reduced) *reduced = records[1];
	if (confirmation) *confirmation = records[2];
	return 1;
}

int ir_rewrite_selectors(struct ir_rewriter *rewriter, const struct ir_sequent *sequent,
	const char **root_name, const char **type_name)
{
	const struct ir_term *head, *keys[4];
	if (!ir_rewrite_view(rewriter, sequent, NULL, NULL, NULL) ||
		!ir_spine(sequent->classifier, 4, &head, keys)) return 0;
	const char *root = ir_label_view(keys[2], IR_LABEL_REWRITE), *type = ir_label_view(keys[3], IR_LABEL_REWRITE);
	if (!root || !type) return 0;
	if (root_name) *root_name = root;
	if (type_name) *type_name = type;
	return 1;
}

const struct ir_term *ir_rewrite_evidence(struct ir_rewriter *rewriter, const struct ir_sequent *sequent)
{
	const struct ir_term *original, *reduced, *confirmation, *head, *keys[4], *certificates[3];
	if (!ir_rewrite_view(rewriter, sequent, &original, &reduced, &confirmation) ||
		!ir_rewrite_selectors(rewriter, sequent, NULL, NULL) ||
		!ir_spine(sequent->classifier, 4, &head, keys)) return NULL;
	const struct ir_term *descriptors[] = {original, reduced, confirmation};
	for (size_t i = 0; i < 3; ++i)
		if (!ir_inferred_view(rewriter->inferred, descriptors[i], &certificates[i], NULL)) return NULL;
	if (certificates[0] != keys[0]) return NULL;
	const struct ir_term *proof = ir_proof(rewriter->inferred->verifier, rewriter->proof, 6,
		(const struct ir_term *[]){keys[1], certificates[0], certificates[1], certificates[2], keys[2], keys[3]});
	return proof ? ir_inferred_term(rewriter->inferred, proof, sequent) : NULL;
}
