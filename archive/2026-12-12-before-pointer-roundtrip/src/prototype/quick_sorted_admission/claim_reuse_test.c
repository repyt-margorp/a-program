#include "runtime.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static const struct ir_term *expected, *actual;
static size_t comparisons;

int __real_ir_alpha_equal(const struct ir_term *, const struct ir_term *);
int __wrap_ir_alpha_equal(const struct ir_term *left, const struct ir_term *right)
{
	if (left == expected && right == actual) ++comparisons;
	return __real_ir_alpha_equal(left, right);
}

static int infer(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)premises;
	conclusion->sequent = (struct ir_sequent){IR_VALUE, verifier->empty_context, arguments[0], state};
	return 1;
}

static const struct ir_term *claim(struct ir_verifier *verifier, const struct ir_term *proof,
	const struct ir_term *subject, const struct ir_term *classifier)
{
	return ir_proof(verifier, verifier->proof_claim, 5, (const struct ir_term *[]){proof,
		verifier->sorts[IR_VALUE], verifier->empty_context, subject, classifier});
}

static size_t check(struct ir_runtime *runtime, const struct ir_term *proof, int collect, int valid)
{
	struct ir_verification *verification = ir_verification_start(&runtime->verifier, proof);
	assert(verification);
	comparisons = 0;
	enum ir_compute_status status = IR_COMPUTE_PENDING;
	while (status == IR_COMPUTE_PENDING) {
		status = ir_verification_advance(verification, 1);
		if (collect && comparisons) {
			assert(ir_graph_collect(runtime->graph, 0, NULL));
			collect = 0;
		}
	}
	assert(status == (valid ? IR_COMPUTE_DONE : IR_COMPUTE_ERROR));
	assert(ir_verification_result(verification, NULL) == valid);
	ir_verification_destroy(verification);
	return comparisons;
}

int main(int argc, char **argv)
{
	assert(argc == 2 && (!strcmp(argv[1], "1") || !strcmp(argv[1], "2")));
	size_t repeated = (size_t)(argv[1][0] - '0');
	static const char owner;
	struct ir_runtime runtime;
	assert(ir_runtime_init(&runtime));
	struct ir_graph *graph = runtime.graph;
	struct ir_verifier *verifier = &runtime.verifier;
	const struct ir_term *classifier = ir_universe(&runtime.pi, "0");
	const struct ir_term *rule = ir_verifier_register(verifier, "claim_reuse_test_v1", &owner,
		1, 0, (void *)classifier, infer);
	const struct ir_object *x = ir_object_create(graph, IR_BINDER, NULL, NULL);
	const struct ir_object *y = ir_object_create(graph, IR_BINDER, NULL, NULL);
	actual = ir_lambda(graph, x, ir_reference(graph, x));
	expected = ir_lambda(graph, y, ir_reference(graph, y));
	const struct ir_term *leaf = ir_proof(verifier, rule, 1, &actual);
	const struct ir_term *first = claim(verifier, leaf, expected, classifier);
	const struct ir_term *both = claim(verifier, first, expected, classifier);
	assert(check(&runtime, both, 0, 1) == repeated);
	assert(check(&runtime, both, 0, 1) == repeated);
	assert(check(&runtime, both, 1, 1) == 2);
	const struct ir_term *different = ir_lambda(graph, y, ir_reference(graph, x));
	assert(check(&runtime, claim(verifier, both, different, classifier), 0, 0) == repeated);
	const struct ir_object *first_origin = ir_object_create(graph, IR_SEMANTIC, &owner, NULL);
	const struct ir_object *second_origin = ir_object_create(graph, IR_SEMANTIC, &owner, NULL);
	actual = ir_lambda(graph, x, ir_reference(graph, first_origin));
	expected = ir_lambda(graph, y, ir_reference(graph, first_origin));
	leaf = ir_proof(verifier, rule, 1, &actual);
	first = claim(verifier, leaf, expected, classifier);
	both = claim(verifier, first, expected, classifier);
	different = ir_lambda(graph, y, ir_reference(graph, second_origin));
	assert(check(&runtime, claim(verifier, both, different, classifier), 0, 0) == repeated);
	assert(ir_runtime_destroy(&runtime));
	printf("claim reuse: %zu comparisons, fresh handles, collection, free binders and nominal identity passed\n", repeated);
	return 0;
}
