#include "runtime.h"
#include "elaborator.h"
#include "compile.h"
#include "module_cli.h"
#include "store.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>

static const struct ir_proof_rule *proof_rule(struct ir_verifier *verifier, const struct ir_term *term)
{
	while (term->kind == IR_APPLICATION) term = term->as.application.function;
	for (size_t i = 0; i < verifier->rule_count; ++i)
		if (verifier->rules[i].operation == term) return &verifier->rules[i];
	return NULL;
}

static void family_labels(struct ir_runtime *runtime, const struct ir_term *subject)
{
	const struct ir_term *body, *family, *rows, *row, *label;
	for (;;) {
		if (ir_cbpv_view(&runtime->cbpv, IR_CBPV_RETURN, subject, &body) ||
			ir_cbpv_view(&runtime->cbpv, IR_CBPV_THUNK, subject, &body) ||
			ir_typed_lambda_view(&runtime->pi, subject, NULL, NULL, &body)) subject = body;
		else break;
	}
	if (!ir_datatype_type_view(&runtime->datatypes, subject, &family, NULL) ||
		!ir_datatype_family_view(&runtime->datatypes, family, NULL, NULL, NULL, &rows)) return;
	rows = ir_datatype_schema_rows(&runtime->datatypes, rows);
	fputs(" family labels:", stderr);
	for (size_t i = 0; i < 8 && rows != runtime->datatypes.schemas_empty; ++i) {
		if (!ir_datatype_schemas_view(&runtime->datatypes, rows, &row, &rows) ||
			!ir_datatype_schema_view(&runtime->datatypes, row, &label, NULL, NULL)) break;
		const char *name = ir_label_view(label, IR_LABEL_CONSTRUCTOR);
		fprintf(stderr, " %s", name ? name : "unnamed");
	}
	fputc('\n', stderr);
}

static int claim_path(struct ir_runtime *runtime, const struct ir_term *root, const struct ir_term *goal)
{
	struct ir_verifier *verifier = &runtime->verifier;
	struct ir_table parents = {0};
	const struct ir_term **stack = NULL, **arguments = NULL;
	size_t count = 0, capacity = 0, argument_capacity = 0;
	int result = 0;
	if (!ir_reserve((void **)&stack, &capacity, 1, sizeof(*stack)) ||
		!ir_table_put(&parents, root, NULL, 0, NULL)) goto done;
	stack[count++] = root;
	while (count) {
		const struct ir_term *term = stack[--count];
		if (term == goal) { result = 1; break; }
		const struct ir_proof_rule *rule = proof_rule(verifier, term);
		if (!rule) continue;
		if (!ir_reserve((void **)&arguments, &argument_capacity, rule->arity, sizeof(*arguments)) ||
			!ir_reserve((void **)&stack, &capacity, count + rule->premise_count, sizeof(*stack))) goto done;
		if (!ir_spine(term, rule->arity, NULL, arguments)) continue;
		for (size_t i = rule->premise_count; i; --i) {
			size_t index = rule->operation == verifier->proof_require && rule->premise_count == 2 ? 2 - i : i - 1;
			const struct ir_term *child = arguments[index];
			struct ir_entry *old = ir_table_find(&parents, child, NULL, 0);
			if (old && old->first) continue;
			if (!ir_table_put(&parents, child, NULL, 0, term)) goto done;
			stack[count++] = child;
		}
	}
	if (result) {
		for (size_t depth = 0; goal && depth < 40; ++depth) {
			const struct ir_proof_rule *rule = proof_rule(verifier, goal);
			const char *name = rule ? ir_language_name(verifier->language, rule->operation->as.reference) : NULL;
			fprintf(stderr, "claim ancestor%zu=%s\n", depth, name ? name : "unnamed");
			const struct ir_term *claim[5];
			if (rule && rule->operation == verifier->proof_claim && ir_spine(goal, 5, NULL, claim))
				family_labels(runtime, claim[3]);
			struct ir_entry *parent = ir_table_find(&parents, goal, NULL, 0);
			goal = parent && parent->first ? parent->value : NULL;
		}
	}
done:
	free(parents.entries); free(stack); free(arguments); return result;
}

/* Read the first claim and its recorded premise from an untrusted diagnostic
 * job. Alpha comparison locates a mismatch; this supplies no proof admission. */
static int compare_claim(void *state, const struct ir_module *input,
	struct ir_module *output, struct ir_diagnostic *diagnostic)
{
	struct ir_runtime *runtime = state;
	struct ir_verifier *verifier = &runtime->verifier;
	const struct ir_term *failure = ir_module_export(input, "failure", 7);
	const struct ir_term *head, *check[3], *job[2], *claim[5], *row[3];
	if (!failure || !ir_spine(failure, 3, &head, check) || head != verifier->rule ||
		!ir_spine(check[0], 2, &head, job) || head != verifier->pending ||
		!ir_spine(job[0], 5, &head, claim) || head != verifier->proof_claim) {
		diagnostic->message = "missing rejected claim job"; return 0;
	}
	const struct ir_term *results = check[1];
	size_t count = 0;
	while (results != verifier->empty_results) {
		if (!ir_spine(results, 3, &head, row) || head != verifier->premise) {
			diagnostic->message = "invalid diagnostic result row"; return 0;
		}
		++count;
		if (row[1] == claim[0]) break;
		results = row[0];
	}
	struct ir_sequent premise;
	if (results == verifier->empty_results || !ir_sequent_view(verifier, row[2], &premise)) {
		diagnostic->message = "claim premise not recorded"; return 0;
	}
	const struct ir_term *actual[] = {verifier->sorts[premise.kind], premise.context, premise.subject, premise.classifier};
	const char *names[] = {"kind", "context", "subject", "classifier"};
	head = claim[0];
	size_t arity = 0;
	while (head->kind == IR_APPLICATION) { ++arity; head = head->as.application.function; }
	const char *operation = head->kind == IR_REFERENCE ? ir_language_name(&runtime->language, head->as.reference) : NULL;
	fprintf(stderr, "premise certificate operation=%s arity=%zu\n", operation ? operation : "unnamed", arity);
	if (!claim_path(runtime, check[2], job[0])) {
		diagnostic->message = "rejected claim not found in proof premises"; return 0;
	}
	int exported = 0, certificates = getenv("IR_CLAIM_CERTIFICATES") != NULL;
	fprintf(stderr, "untrusted claim premise found after%zu result rows\n", count);
	for (size_t i = 0; i < 4; ++i) {
		int equal = ir_alpha_equal(claim[i + 1], actual[i]);
		fprintf(stderr, "%s exact=%d alpha=%d\n", names[i], claim[i + 1] == actual[i], equal);
		if (equal < 0) return 0;
		if (!equal && !exported) {
			struct ir_compute normalized[2];
			ir_compute_init(&normalized[0], runtime->graph, verifier->computations,
				verifier->computation_count, claim[i + 1], IR_NORMAL_FORM);
			ir_compute_init(&normalized[1], runtime->graph, verifier->computations,
				verifier->computation_count, actual[i], IR_NORMAL_FORM);
			for (size_t j = 0; j < 2; ++j) ir_compute_advance(&normalized[j], UINT64_C(10000));
			fprintf(stderr, "normalized statuses=%d/%d steps=%" PRIu64 "/%" PRIu64 " alpha=%d\n",
				normalized[0].status, normalized[1].status, normalized[0].steps, normalized[1].steps,
				ir_alpha_equal(normalized[0].term, normalized[1].term));
			if (!certificates && (!ir_module_emit(output, NULL, IR_DEFINITION, "left", claim[i + 1], NULL) ||
				!ir_module_emit(output, NULL, IR_DEFINITION, "right", actual[i], NULL))) return 0;
			exported = 1;
		}
	}
	if (certificates && exported) {
		struct ir_sequent expected = {premise.kind, claim[2], claim[3], claim[4]};
		if (verifier->sorts[expected.kind] != claim[1]) return 0;
		const struct ir_term *reduced = ir_proof(verifier, runtime->conversion.proof_reduce, 1, &claim[0]);
		const struct ir_term *original = ir_inferred_term(&runtime->inferred, claim[0], &premise);
		reduced = reduced ? ir_inferred_term(&runtime->inferred, reduced, &expected) : NULL;
		output->artifact = 1;
		return original && reduced && ir_module_emit(output, NULL, IR_DEFINITION, "original_premise", original, NULL) &&
			ir_module_emit(output, NULL, IR_DEFINITION, "reduced_premise", reduced, NULL);
	}
	if (!exported) diagnostic->message = "recorded claim has no alpha mismatch";
	return exported;
}

int main(int argc, char **argv)
{
	struct ir_runtime runtime;
	struct ir_elaborator elaborator = {0};
	struct ir_compiler compiler = {0};
	if (!ir_runtime_init(&runtime)) return 1;
	int status = 1;
	if (ir_elaborator_init(&elaborator, &runtime) &&
		ir_compiler_init(&compiler, &elaborator.core, &runtime.scalars, 0, NULL) &&
		ir_compiler_profile(&compiler, &runtime.checkpoints))
		status = ir_module_command(argc, argv, &runtime.pi, "untrusted claim comparison", &runtime, compare_claim, NULL);
	ir_elaborator_destroy(&elaborator); ir_runtime_destroy(&runtime);
	return status;
}
