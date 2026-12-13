#ifndef A_PROGRAM_IR_REWRITE_ELABORATION_H
#define A_PROGRAM_IR_REWRITE_ELABORATION_H

#include "inferred.h"
#include "conversion.h"

struct ir_elaboration;
struct ir_elaboration_input { const struct ir_term *context, *environment, *term; };
struct ir_elaboration_owner {
	const void *owner;
	void *state;
	/* 1 handled, 0 unrecognized (applications decompose generically), -1 invalid
	 * work, -2 operational fault. All owner callbacks preserve that distinction.
	 * Context carries a proposed context certificate; consumers independently
	 * verify the completed claim before admitting a fact. */
	int (*synthesize)(void *, struct ir_elaboration *, const struct ir_elaboration_input *, const struct ir_term **);
	int (*apply)(void *, struct ir_elaboration *, const struct ir_elaboration_input *, const struct ir_term *function, const struct ir_term **);
	int (*adapt)(void *, struct ir_elaboration *, const struct ir_term *operation, const struct ir_term *descriptor, const struct ir_term **);
	/* Typed operand/classifier and optional scoped boundary; empty denotes
	 * ambient unary Act. A NULL owner supplies canonical Act and selected-
	 * boundary fallback, while semantic owners handle selected structure. */
	int (*action)(void *, struct ir_elaboration *, const struct ir_elaboration_input *,
		const struct ir_term *operand, const struct ir_term *type, const struct ir_term *boundary, const struct ir_term **);
	/* Classifier-directed action of an ordinary computation application whose
	 * head may belong to another owner. The callee is independently inferred;
	 * a logical failure may fall back to the structural owner. */
	int (*application_action)(void *, struct ir_elaboration *, const struct ir_elaboration_input *,
		const struct ir_term *operand, const struct ir_term *type, const struct ir_term *boundary, const struct ir_term **);
	/* Motive discovery returns a formed computation TYPE, never a claim that
	 * the original term inhabits it. Full body checking remains mandatory.
	 * hint returns 1 for a tentative candidate, 2 for the classifier of any
	 * valid occurrence (tried before full synthesis), or 0 when inapplicable.
	 * hint_apply receives a formed callee computation type and describes its
	 * argument-independent codomain without claiming a callee term proof;
	 * it must agree with ordinary application whenever that call is valid. */
	int (*hint)(void *, struct ir_elaboration *, const struct ir_elaboration_input *, const struct ir_term **);
	int (*hint_apply)(void *, struct ir_elaboration *, const struct ir_elaboration_input *,
		const struct ir_term *function, const struct ir_term **);
	/* Check at a formed expected type; native conversion remains mandatory.
	 * Return 0 when unrecognized, 1 for a fallback proposal, 2 for tentative
	 * priority, 3 for a syntax-directed rule with recursive body checking. */
	int (*check)(void *, struct ir_elaboration *, const struct ir_elaboration_input *,
		const struct ir_term *expected, const struct ir_term **);
	/* Descriptive executable-subject projection. Masks select code-contributing
	 * typed premises and, within them, called computations or forced callable values. No evaluation or
	 * proof admission occurs here. Return 1 recognized, 0 otherwise. */
	int (*code_inputs)(void *, const struct ir_proof_rule *, uint64_t *code, uint64_t *calls);
	/* Planning only: 0 ordinary synthesis first, 1 expected checking first,
	 * 2 ask the strict child through the shared iterative query. No type fact. */
	int (*check_first)(void *, struct ir_elaboration *, const struct ir_term *, const struct ir_term **child);
};
struct ir_elaboration {
	struct ir_inferred *inferred;
	struct ir_conversion *conversion;
	const struct ir_term *infer, *context, *direct, *prove, *finish, *empty, *binding, *native, *attempt;
	const struct ir_term *normalized, *rule_result;
	const struct ir_term *result_hint, *result_known, *result_callee, *check, *definition_check;
	/* Installed by semantic elaboration owners; all are ordinary IR operations. */
	const struct ir_term *application, *callee, *action, *action_ready, *as_value, *as_type, *as_computation, *as_term, *as_domain, *assert;
	const struct ir_term *recover_application, *recover_typed;
	/* Optional Pi-owner service for closing a computation and its formed CF. */
	const struct ir_term *abstract_computation, *apply_computation, *apply_arguments;
	struct ir_elaboration_owner *owners;
	size_t owner_count, owner_capacity;
};
int ir_elaboration_init(struct ir_elaboration *, struct ir_inferred *, struct ir_conversion *);
int ir_elaboration_check_first(struct ir_elaboration *, const struct ir_term *);
void ir_elaboration_destroy(struct ir_elaboration *);
int ir_elaboration_owner(struct ir_elaboration *, struct ir_elaboration_owner);
int ir_elaboration_adapt(struct ir_elaboration *, const struct ir_term *operation, const struct ir_term *descriptor, const struct ir_term **);
const struct ir_term *ir_elaboration_apply(struct ir_elaboration *, const struct ir_term *operation,
	size_t count, const struct ir_term *const *arguments);
const struct ir_term *ir_elaboration_intrinsic(struct ir_elaboration *, const char *name, const void *owner);
const struct ir_term *ir_elaboration_request(struct ir_elaboration *, const struct ir_term *context_certificate,
	const struct ir_term *environment, const struct ir_term *source);
const struct ir_term *ir_elaboration_context(struct ir_elaboration *, const struct ir_term *context,
	const struct ir_term *environment, const struct ir_term *source);
const struct ir_term *ir_elaboration_result_hint(struct ir_elaboration *, const struct ir_term *context,
	const struct ir_term *environment, const struct ir_term *term);
const struct ir_term *ir_elaboration_check(struct ir_elaboration *, const struct ir_term *context,
	const struct ir_term *environment, const struct ir_term *term, const struct ir_term *expected);
/* Computed descriptions can be normalized by ordinary IR work before fresh
 * inference. This grants no typing or subject claim for an authored term;
 * callers retain the producer's native formation obligations. */
const struct ir_term *ir_elaboration_normalized_context(struct ir_elaboration *, const struct ir_term *context,
	const struct ir_term *environment, const struct ir_term *description);
const struct ir_term *ir_elaboration_prove(struct ir_elaboration *, const struct ir_term *certificate);
/* Fresh checking with the original sequent retained, notably for a context
 * domain whose syntax must match the existing native Lambda context. */
const struct ir_term *ir_elaboration_prove_exact(struct ir_elaboration *, const struct ir_term *certificate);
/* Pending premise proposals precede raw native-rule parameters. The same native
 * callback builds conditional result data and exact claimed dependencies.
 * Programs are excluded. Consumers freshly check the resulting certificate
 * before assurance/publication; a displayed result grants no authority. */
const struct ir_term *ir_elaboration_native(struct ir_elaboration *, const struct ir_term *operation,
	size_t count, const struct ir_term *const *arguments);
const struct ir_term *ir_elaboration_binding(struct ir_elaboration *, const struct ir_term *environment,
	const struct ir_term *source, const struct ir_term *inferred);
/* Inspect inert bindings in nearest-first order. The selector receives the
 * source key and untrusted descriptor; 1 selects, 0 continues, -1 faults.
 * Return 1 found, 0 absent, -1 malformed/fault. This admits no evidence. */
int ir_elaboration_find(struct ir_elaboration *, const struct ir_term *environment,
	int (*select)(void *, const struct ir_term *, const struct ir_term *), void *state,
	const struct ir_term **descriptor);
const struct ir_term *ir_elaboration_action(struct ir_elaboration *, const struct ir_term *context,
	const struct ir_term *environment, const struct ir_term *operand, const struct ir_term *boundary);
/* Invoke continuation(closed computation descriptor, formed CF descriptor).
 * Inputs and continuation are ordinary pending IR, never proof authority. */
const struct ir_term *ir_elaboration_abstract_computation(struct ir_elaboration *, const struct ir_term *computation,
	const struct ir_term *type, const struct ir_term *continuation);
/* Pi-owner application of two pending descriptors, without interpreting their
 * administrative terms as source or recovering implicit prefixes. A checked
 * argument-boundary adapter may introduce ordinary typed lambdas. */
/* Apply native value-phase argument descriptors through the shared Pi/CBPV
 * application cursor. TOTAL F extraction and U forcing use existing rules. */
const struct ir_term *ir_elaboration_apply_arguments(struct ir_elaboration *, const struct ir_term *function,
	const struct ir_term *arguments);
const struct ir_term *ir_elaboration_apply_computation(struct ir_elaboration *, const struct ir_term *function,
	const struct ir_term *argument);
/* Rebuild descriptive code through the same native conditional constructors.
 * The optional selector may replace a callee by an inert marker.
 * Results confer no typing. 1 success, 0 malformed, -1 operational fault. */
void ir_elaboration_code_inputs(struct ir_elaboration *, const struct ir_proof_rule *,
	uint64_t *code, uint64_t *calls);
int ir_elaboration_code(struct ir_elaboration *, const struct ir_term *descriptor,
	int (*select)(void *, const struct ir_term *, const struct ir_term **), void *,
	const struct ir_term **code);
/* Two descriptive projections share one descriptor traversal and native views.
 * The second may transform proposed executable subjects; neither admits typing.
 * A selected callee is also passed to the hook with a NULL operation.
 * Hook statuses: 0 unchanged, 1 replaced, -1 invalid, -2 operational fault. */
int ir_elaboration_code_pair(struct ir_elaboration *, const struct ir_term *,
	int (*select)(void *, const struct ir_term *, const struct ir_term **), void *,
	int (*observe)(void *, const struct ir_term *, const struct ir_term *, size_t,
		const struct ir_sequent *, const struct ir_term *, const struct ir_term **),
	void *, const struct ir_term **code, const struct ir_term **observation);
struct ir_rule ir_elaboration_rule(struct ir_elaboration *);

#endif
