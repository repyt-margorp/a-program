#ifndef A_PROGRAM_IR_REWRITE_VERIFY_H
#define A_PROGRAM_IR_REWRITE_VERIFY_H

#include "language.h"
#include "compute.h"

enum ir_judgement {
	IR_CONTEXT, IR_VALUE_TYPE, IR_COMPUTATION_TYPE, IR_VALUE, IR_COMPUTATION, IR_LOCAL, IR_DATA, IR_JUDGEMENT_COUNT
};
/* For formation, classifier is a universe bound. In particular a computation
 * type's bound is not value-universe inhabitance. IR_LOCAL is owner-local
 * logical evidence. IR_DATA has empty context and describes computed artifacts;
 * it establishes no logical judgement or context regularity. Views grant no trust. */
struct ir_sequent {
	enum ir_judgement kind;
	const struct ir_term *context, *subject, *classifier;
};
struct ir_verifier;
struct ir_result_index;
struct ir_exportability;
enum ir_proof_kind { IR_PROOF_RULE, IR_PROOF_PROGRAM };
struct ir_conclusion {
	struct ir_sequent sequent;
	const struct ir_term *computation;
};
struct ir_proof_rule {
	const struct ir_term *operation;
	size_t arity, premise_count;
	enum ir_proof_kind kind;
	void *state;
	/* The rule checks a conditional conclusion's local/context/classifier
	 * conditions. The verifier supplies freshly checked premises; source planning
	 * may use the same callback on untrusted proposals, which grants no authority
	 * and must retain exact premise claims for independent final verification.
	 * Other arguments
	 * are untrusted rule parameters. 1 immediate sequent, 2 pending checking IR,
	 * 0 invalid, -1 allocation failure. Pending work uses the fixed registry.
	 * No recursive evaluation or registry mutation belongs in this callback. */
	int (*conclude)(void *, struct ir_verifier *, const struct ir_term *const *,
		const struct ir_sequent *, struct ir_conclusion *);
};
struct ir_verifier {
	struct ir_language *language;
	const struct ir_term *check, *rule, *commit, *sequent, *empty_results, *premise, *pending, *empty_work;
	const struct ir_term *empty_context, *context_extend, *no_classifier;
	const struct ir_term *sorts[IR_JUDGEMENT_COUNT];
	const struct ir_term *proof_empty_context, *proof_context_extend, *proof_variable, *proof_claim, *proof_require;
	const struct ir_term *proof_weaken, *proof_context_of, *proof_context_parent;
	struct ir_proof_rule *rules;
	size_t rule_count, rule_capacity, active;
	struct ir_rule *computations;
	size_t computation_count, computation_capacity;
	/* Borrowed only during an opaque verification call. This indexes data,
	 * not proof truth, and does not extend borrowed input lifetimes. */
	struct ir_result_index *active_index;
	/* Volatile structural analysis of this graph's immutable nodes. This stores
	 * no proof validity and is invalidated when a proof program is registered. */
	struct ir_exportability *exportability;
};
struct ir_verification;
int ir_verifier_init(struct ir_verifier *, struct ir_language *);
/* Reject destruction while a verification borrows this registry. */
int ir_verifier_destroy(struct ir_verifier *);
const struct ir_term *ir_verifier_register(struct ir_verifier *, const char *name,
	const void *owner, size_t arity, size_t premise_count, void *state,
	int (*conclude)(void *, struct ir_verifier *, const struct ir_term *const *,
		const struct ir_sequent *, struct ir_conclusion *));
/* Programs produce IR_DATA certificate/module data, not logical conclusions.
 * The operation is an already registered inert vocabulary reference. */
const struct ir_term *ir_verifier_program(struct ir_verifier *, const struct ir_term *operation,
	size_t arity, size_t premise_count, void *state,
	int (*conclude)(void *, struct ir_verifier *, const struct ir_term *const *, const struct ir_sequent *, struct ir_conclusion *));
/* 1 independent evidence, 0 contains a certificate program, -1 resource fault.
 * This is an export boundary, not a substitute for fresh proof checking.
 * Reuses structural results for graph-owned nodes within this verifier's
 * lifetime. Foreign nodes are borrowed only during the call. */
int ir_verifier_exportable(const struct ir_verifier *, const struct ir_term *);
/* Register a local checking computation, not an additional proof constructor.
 * State outlives all computations; registration is frozen while handles exist. */
int ir_verifier_compute(struct ir_verifier *, struct ir_rule);
/* Compose identical local computations once; conflicting owner bindings fail. */
int ir_verifier_extend(struct ir_verifier *, size_t count, const struct ir_rule *);
/* Descriptive constructors/views; no proof is accepted by these functions. */
const struct ir_term *ir_proof(struct ir_verifier *, const struct ir_term *operation,
	size_t count, const struct ir_term *const *arguments);
/* Find a proposed dependency through registered logical premise edges only.
 * Each shared node is visited once; raw parameters and programs are excluded.
 * A require visits its returned premise before its guard; both remain
 * searchable. Lookup never validates or discards a guard.
 * The selector returns 1 match, 0 continue, -1 resource fault. Arguments are
 * borrowed for that call. Return 1 found, 0 absent, -1 fault. No checking or
 * conclusion is performed: a consumer must freshly check the original producer
 * and the selected dependency in the required context. */
int ir_proof_find(const struct ir_verifier *, const struct ir_term *certificate,
	int (*select)(void *, const struct ir_proof_rule *, const struct ir_term *const *),
	void *state, const struct ir_term **match);
const struct ir_term *ir_sequent_term(struct ir_verifier *, const struct ir_sequent *);
int ir_sequent_view(const struct ir_verifier *, const struct ir_term *, struct ir_sequent *);
const struct ir_term *ir_context_extend(struct ir_verifier *, const struct ir_term *context,
	const struct ir_term *type, const struct ir_object *binder);
int ir_context_view(const struct ir_verifier *, const struct ir_term *, const struct ir_term **parent,
	const struct ir_term **type, const struct ir_object **binder);
int ir_same_context(const struct ir_sequent *, const struct ir_sequent *);
int ir_value_judgement(const struct ir_sequent *);
struct ir_rule ir_verifier_rule(struct ir_verifier *);
/* An opaque handle starts only from a certificate, never from supplied results
 * or residual continuations. Registry/graph inputs outlive the handle. */
struct ir_verification *ir_verification_start(struct ir_verifier *, const struct ir_term *certificate);
void ir_verification_destroy(struct ir_verification *);
enum ir_compute_status ir_verification_advance(struct ir_verification *, uint64_t budget);
/* Probe the common next step without committing a contraction. Terminal
 * status is retained; callers must account for the observation effort. */
enum ir_compute_status ir_verification_observe(struct ir_verification *);
uint64_t ir_verification_steps(const struct ir_verification *);
const struct ir_term *ir_verification_residual(const struct ir_verification *);
const struct ir_term *ir_verification_failure(const struct ir_verification *);
/* Only this accessor admits the conclusion of a completed fresh computation. */
int ir_verification_result(const struct ir_verification *, struct ir_sequent *);

#endif
