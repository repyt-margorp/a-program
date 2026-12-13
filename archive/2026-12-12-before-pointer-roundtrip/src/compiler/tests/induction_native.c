#include "elaborator.h"
#include "declaration.h"
#include "memory.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

struct family { const struct ir_term *schemas, *type, *family, *value_type, *seal; };
static const char source_result_owner, source_program_owner;
static const char wait_owner, wait_proof_owner;
struct source_program { struct ir_runtime *runtime; struct ir_elaborator *elaborator; const struct ir_term *finish; };

static int block(void *state, struct ir_graph *graph, const struct ir_term *term, struct ir_reduction *out)
{
	(void)graph; (void)out;
	return term == state ? 3 : 0;
}

static int waiting(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)verifier; (void)arguments; (void)premises;
	conclusion->computation = state; return 2;
}

static int source_program_begin(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)premises;
	struct source_program *program = state;
	struct ir_elaboration *source = &program->elaborator->core;
	const struct ir_term *request = ir_elaboration_request(source, verifier->proof_empty_context, source->empty, arguments[0]);
	conclusion->computation = request ? ir_elaboration_apply(source, program->finish, 1, &request) : NULL;
	return conclusion->computation ? 2 : -1;
}

static int source_program_finish(void *state, struct ir_graph *graph, const struct ir_term *term, struct ir_reduction *out)
{
	(void)graph;
	struct source_program *program = state;
	struct ir_runtime *r = program->runtime;
	const struct ir_term *head, *argument;
	if (!ir_spine(term, 1, &head, &argument) || head != program->finish) return 0;
	if (!ir_inferred_view(&r->inferred, argument, NULL, NULL)) { out->argument = 0; return 2; }
	out->term = ir_sequent_term(&r->verifier, &(struct ir_sequent){IR_DATA, r->verifier.empty_context, argument, program->finish});
	return out->term ? 1 : -1;
}

static const struct ir_term *p(struct ir_runtime *r, const struct ir_term *operation, size_t count,
	const struct ir_term *const *arguments)
{
	return ir_proof(&r->verifier, operation, count, arguments);
}
static const struct ir_term *p1(struct ir_runtime *r, const struct ir_term *operation, const struct ir_term *a)
{
	return p(r, operation, 1, &a);
}
static const struct ir_term *p2(struct ir_runtime *r, const struct ir_term *operation, const struct ir_term *a, const struct ir_term *b)
{
	return p(r, operation, 2, (const struct ir_term *[]){a, b});
}
static const struct ir_term *binder(struct ir_runtime *r)
{
	return ir_reference(r->graph, ir_object_create(r->graph, IR_BINDER, NULL, NULL));
}
static const struct ir_term *f(struct ir_runtime *r, const struct ir_term *type, int total)
{
	return ir_cbpv_apply(&r->cbpv, IR_CBPV_F, 3, (const struct ir_term *[]){
		total ? r->cbpv.total : r->cbpv.unspecified, r->cbpv.empty_effects, type});
}
static struct ir_sequent check(struct ir_runtime *r, const struct ir_term *proof, int valid)
{
	assert(proof);
	struct ir_verification *v = ir_verification_start(&r->verifier, proof); assert(v);
	enum ir_compute_status status = ir_verification_advance(v, 1000000);
	if (status != (valid ? IR_COMPUTE_DONE : IR_COMPUTE_ERROR)) fprintf(stderr, "native induction expected %d, got %d\n", valid, status);
	assert(status == (valid ? IR_COMPUTE_DONE : IR_COMPUTE_ERROR));
	struct ir_sequent result = {0}; assert(ir_verification_result(v, &result) == valid);
	ir_verification_destroy(v); return result;
}
static const struct ir_term *planned(struct ir_runtime *r, const struct ir_term *request)
{
	assert(request);
	struct ir_compute work;
	ir_compute_init(&work, r->graph, r->verifier.computations, r->verifier.computation_count, request, IR_WEAK_HEAD);
	assert(ir_compute_advance(&work, 1000000) == IR_COMPUTE_DONE);
	const struct ir_term *proof = ir_inferred_claim(&r->inferred, work.term); assert(proof);
	assert(ir_verifier_exportable(&r->verifier, proof) == 1); check(r, proof, 1); return proof;
}
static const struct ir_term *infer(struct ir_runtime *r, struct ir_elaborator *e,
	const struct ir_term *context, const struct ir_term *term)
{
	return planned(r, ir_elaboration_request(&e->core, context, e->core.empty, term));
}

static void instance_producers(struct ir_runtime *r, struct ir_elaborator *e,
	const struct ir_term *frame, const struct ir_term *fiber, const struct ir_term *value)
{
	const struct ir_term *wait = ir_language_intrinsic(&r->language, "test_instance_wait_v1", &wait_owner);
	assert(wait && ir_verifier_compute(&r->verifier, (struct ir_rule){&wait_owner, (void *)wait, block}));
	const struct ir_term *blocked = ir_verifier_register(&r->verifier, "test_instance_wait_proof_v1",
		&wait_proof_owner, 0, 0, (void *)wait, waiting);
	assert(blocked);
	const struct ir_term *original[] = {frame, fiber, value};
	struct ir_sequent sequents[3];
	for (size_t i = 0; i < 3; ++i) sequents[i] = check(r, original[i], 1);
	for (size_t selected = 0; selected < 3; ++selected) for (int mode = 0; mode < 2; ++mode) {
		const struct ir_term *arguments[3];
		for (size_t i = 0; i < 3; ++i) {
			const struct ir_term *producer = original[i];
			if (i == selected) producer = p2(r, r->verifier.proof_require,
				mode ? blocked : ir_universe(&r->pi, "0"), producer);
			arguments[i] = ir_inferred_term(&r->inferred, producer, &sequents[i]);
			assert(arguments[i]);
		}
		const struct ir_term *request = ir_elaboration_native(&e->core, r->induction_rules.instance_type, 3, arguments);
		assert(request);
		struct ir_compute work;
		ir_compute_init(&work, r->graph, r->verifier.computations, r->verifier.computation_count, request, IR_WEAK_HEAD);
		assert(ir_compute_advance(&work, 10000) == IR_COMPUTE_DONE);
		const struct ir_term *claim = ir_inferred_claim(&r->inferred, work.term); assert(claim);
		struct ir_verification *verification = ir_verification_start(&r->verifier, claim); assert(verification);
		assert(ir_verification_advance(verification, 10000) == (mode ? IR_COMPUTE_BLOCKED : IR_COMPUTE_ERROR));
		ir_verification_destroy(verification);
	}
}
static const struct ir_term *reconstruct(struct ir_runtime *r, struct ir_elaborator *e,
	const struct ir_term *context, const struct ir_term *proof)
{
	struct ir_sequent original = check(r, proof, 1);
	const struct ir_term *rebuilt = infer(r, e, context, original.subject);
	struct ir_sequent result = check(r, rebuilt, 1);
	assert(result.kind == original.kind && ir_alpha_equal(result.context, original.context) == 1 &&
		ir_alpha_equal(result.classifier, original.classifier) == 1 && ir_alpha_equal(result.subject, original.subject) == 1);
	return rebuilt;
}
static void reject_source(struct ir_runtime *r, struct ir_elaborator *e,
	const struct ir_term *context, const struct ir_term *term)
{
	const struct ir_term *request = ir_elaboration_request(&e->core, context, e->core.empty, term); assert(request);
	struct ir_compute work;
	ir_compute_init(&work, r->graph, r->verifier.computations, r->verifier.computation_count, request, IR_WEAK_HEAD);
	assert(ir_compute_advance(&work, 1000000) == IR_COMPUTE_ERROR);
}
static struct family define(struct ir_runtime *r, struct ir_elaborator *e,
	const struct ir_term *bound, const struct ir_term *rows)
{
	const struct ir_term *g = r->verifier.proof_empty_context;
	struct family d = {.seal = ir_declaration(&r->language)};
	const struct ir_term *family = ir_datatype_family(&r->datatypes, d.seal, bound, r->datatypes.indices_empty, rows);
	d.schemas = planned(r, ir_elaboration_datatype_schemas_request(&e->data,
		ir_elaboration_prove(&e->core, g), e->core.empty, family));
	d.type = p2(r, r->data_rules.type, d.schemas, d.seal);
	d.value_type = check(r, d.type, 1).subject;
	assert(ir_datatype_type_view(&r->datatypes, d.value_type, &d.family, NULL)); return d;
}
static struct family nat(struct ir_runtime *r, struct ir_elaborator *e, const struct ir_term *zero, const struct ir_term *succ)
{
	const struct ir_term *self = binder(r), *n = binder(r);
	const struct ir_term *rz = ir_datatype_schema(&r->datatypes, zero, self->as.reference, f(r, self, 1));
	const struct ir_term *rs = ir_datatype_schema(&r->datatypes, succ, self->as.reference,
		ir_pi_type(&r->pi, self, n->as.reference, f(r, self, 1)));
	return define(r, e, ir_universe(&r->pi, "0"), ir_datatype_schemas_push(&r->datatypes, rz,
		ir_datatype_schemas_push(&r->datatypes, rs, r->datatypes.schemas_empty)));
}
static const struct ir_term *value(struct ir_runtime *r, struct family d, const struct ir_term *label,
	const struct ir_term *child)
{
	const struct ir_term *arguments = child ? ir_datatype_arguments_push(&r->datatypes, child, r->datatypes.arguments_empty) : r->datatypes.arguments_empty;
	return ir_datatype_value(&r->datatypes, d.family, label, arguments);
}
static const struct ir_term *frame(struct ir_runtime *r, struct ir_elaborator *e, struct family d,
	const struct ir_term *g, const struct ir_term *z, const struct ir_term *motive)
{
	const struct ir_term *gz = p(r, r->verifier.proof_context_extend, 3, (const struct ir_term *[]){g, d.type, z});
	const struct ir_term *m = infer(r, e, gz, motive);
	const struct ir_term *result = p(r, r->induction_rules.motive, 4, (const struct ir_term *[]){d.schemas, m, d.seal, z});
	check(r, result, 1); return result;
}
static const struct ir_term *branch(struct ir_runtime *r, struct ir_elaborator *e,
	const struct ir_term *g, const struct ir_term *frame, const struct ir_term *label, const struct ir_term *body)
{
	struct ir_sequent m = check(r, frame, 1); const struct ir_term *family, *motive;
	assert(ir_datatype_motive_view(&r->induction_rules, &m, &family, &motive, NULL));
	const struct ir_term *type = ir_datatype_branch_type(&r->data_compute, family, label, motive); assert(type);
	const struct ir_term *result = p(r, r->induction_rules.branch, 4,
		(const struct ir_term *[]){frame, infer(r, e, g, type), infer(r, e, g, body), label});
	check(r, result, 1); return result;
}
static const struct ir_term *induct(struct ir_runtime *r, const struct ir_term *frame,
	const struct ir_term *branches, const struct ir_term *scrutinee, const struct ir_term *type)
{
	return p(r, r->induction_rules.uniform_induction, 4, (const struct ir_term *[]){frame, branches, scrutinee, type});
}

static const struct ir_term *reflexive_branch(struct ir_runtime *r, struct ir_elaborator *e,
	struct family d, const struct ir_term *frame, const struct ir_term *label, int recursive)
{
	const struct ir_term *g = r->verifier.proof_empty_context, *motive, *family;
	struct ir_sequent m = check(r, frame, 1);
	assert(ir_datatype_motive_view(&r->induction_rules, &m, &family, &motive, NULL));
	const struct ir_term *type = ir_datatype_branch_type(&r->data_compute, family, label, motive); assert(type);
	const struct ir_term *type_proof = infer(r, e, g, type), *context = g, *cursor = type;
	const struct ir_term *domain, *domains[2], *keys[2]; const struct ir_object *key;
	size_t count = 0;
	while (ir_pi_view(&r->pi, cursor, &domain, &key, &cursor)) {
		assert(count < 2);
		domains[count] = infer(r, e, context, domain); keys[count] = ir_reference(r->graph, key);
		context = p(r, r->verifier.proof_context_extend, 3, (const struct ir_term *[]){context, domains[count], keys[count]});
		++count;
	}
	assert(count == (recursive ? 2u : 0u));
	const struct ir_term *node = value(r, d, label, recursive ? keys[0] : NULL);
	const struct ir_term *proof = p2(r, r->hott_rules.reflexivity, infer(r, e, context, d.value_type), infer(r, e, context, node));
	proof = p1(r, r->cbpv_rules.return_, proof);
	while (count) { --count; proof = p(r, r->pi_rules.lambda, 3, (const struct ir_term *[]){domains[count], proof, keys[count]}); }
	check(r, proof, 1);
	proof = p(r, r->induction_rules.branch, 4, (const struct ir_term *[]){frame, type_proof, proof, label});
	check(r, proof, 1); return proof;
}

static size_t reconstruction_allocations(size_t after)
{
	struct ir_runtime r; struct ir_elaborator e; assert(ir_runtime_init(&r) && ir_elaborator_init(&e, &r));
	const struct ir_term *self = binder(&r), *n = binder(&r), *ih = binder(&r), *z = binder(&r);
	const struct ir_term *zero = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "zero", 4);
	const struct ir_term *succ = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "succ", 4);
	const struct ir_term *rz = ir_datatype_schema(&r.datatypes, zero, self->as.reference, f(&r, self, 1));
	const struct ir_term *rs = ir_datatype_schema(&r.datatypes, succ, self->as.reference,
		ir_pi_type(&r.pi, self, n->as.reference, f(&r, self, 1)));
	const struct ir_term *schemas = ir_datatype_schemas_push(&r.datatypes, rz,
		ir_datatype_schemas_push(&r.datatypes, rs, r.datatypes.schemas_empty));
	const struct ir_term *family = ir_datatype_family(&r.datatypes, ir_declaration(&r.language),
		ir_universe(&r.pi, "0"), r.datatypes.indices_empty, schemas);
	const struct ir_term *type = ir_datatype_type(&r.datatypes, family, r.datatypes.indices_empty);
	const struct ir_term *v0 = ir_datatype_value(&r.datatypes, family, zero, r.datatypes.arguments_empty);
	const struct ir_term *v1 = ir_datatype_value(&r.datatypes, family, succ,
		ir_datatype_arguments_push(&r.datatypes, v0, r.datatypes.arguments_empty));
	const struct ir_term *motive = ir_lambda(r.graph, z->as.reference, f(&r, type, 1));
	const struct ir_term *ih_type = ir_cbpv_apply(&r.cbpv, IR_CBPV_U, 1, (const struct ir_term *[]){f(&r, type, 1)});
	const struct ir_term *ret0 = ir_cbpv_apply(&r.cbpv, IR_CBPV_RETURN, 1, &v0);
	const struct ir_term *retn = ir_cbpv_apply(&r.cbpv, IR_CBPV_RETURN, 1, &n);
	const struct ir_term *step = ir_typed_lambda(&r.pi, type, n->as.reference,
		ir_typed_lambda(&r.pi, ih_type, ih->as.reference, retn));
	const struct ir_term *b0 = ir_elaboration_apply(&e.core, r.datatypes.branch, 2, (const struct ir_term *[]){zero, ret0});
	const struct ir_term *b1 = ir_elaboration_apply(&e.core, r.datatypes.branch, 2, (const struct ir_term *[]){succ, step});
	const struct ir_term *tail = ir_elaboration_apply(&e.core, r.datatypes.branches_push, 2,
		(const struct ir_term *[]){b0, r.datatypes.branches_empty});
	const struct ir_term *branches = ir_elaboration_apply(&e.core, r.datatypes.branches_push, 2,
		(const struct ir_term *[]){b1, tail});
	const struct ir_term *input = ir_datatype_induction(&r.datatypes, family, motive, branches, v1); assert(input);
	struct source_program program = {.runtime = &r, .elaborator = &e,
		.finish = ir_language_intrinsic(&r.language, "test_source_result_v1", &source_result_owner)};
	assert(program.finish && ir_verifier_compute(&r.verifier, (struct ir_rule){&source_result_owner, &program, source_program_finish}));
	const struct ir_term *op = ir_language_intrinsic(&r.language, "test_source_program_v1", &source_program_owner);
	assert(op && ir_verifier_program(&r.verifier, op, 1, 0, &program, source_program_begin));
	const struct ir_term *certificate = p1(&r, op, input); assert(certificate);
	struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	enum ir_compute_status status = IR_COMPUTE_FAULT;
	const struct ir_term *result = NULL;
	struct ir_verification *verification = ir_verification_start(&r.verifier, certificate);
	if (verification) {
		status = ir_verification_advance(verification, 1000000);
		if (status == IR_COMPUTE_DONE) {
			struct ir_sequent data;
			assert(ir_verification_result(verification, &data) && data.kind == IR_DATA); result = data.subject;
		}
	}
	int failed = ir_memory_end(&memory);
	ir_verification_destroy(verification);
	if (after == SIZE_MAX) {
		assert(!failed && status == IR_COMPUTE_DONE);
		const struct ir_term *certificate = ir_inferred_claim(&r.inferred, result); assert(certificate);
		assert(check(&r, certificate, 1).kind == IR_COMPUTATION);
	} else assert(failed && status == IR_COMPUTE_FAULT);
	size_t count = memory.attempts;
	ir_elaborator_destroy(&e); assert(ir_runtime_destroy(&r)); return count;
}

int main(int argc, char **argv)
{
	if (argc == 4 && !strcmp(argv[1], "--fault-range")) {
		uint64_t begin, end;
		if (!ir_u64_parse(argv[2], strlen(argv[2]), &begin) || !ir_u64_parse(argv[3], strlen(argv[3]), &end)) return 2;
		size_t count = reconstruction_allocations(SIZE_MAX);
		if (begin >= end || end > count) return 2;
		for (size_t i = (size_t)begin; i < end; ++i) reconstruction_allocations(i);
		printf("induction-native-range: %llu %llu of %zu checked\n", (unsigned long long)begin, (unsigned long long)end, count);
		return 0;
	}
	int cases_only = argc == 2 && !strcmp(argv[1], "--cases-only");
	if (argc != 1 && !cases_only) return 2;
	struct ir_runtime r; struct ir_elaborator e; assert(ir_runtime_init(&r) && ir_elaborator_init(&e, &r));
	const struct ir_term *g = r.verifier.proof_empty_context;
	const struct ir_term *zero = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "zero", 4);
	const struct ir_term *succ = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "succ", 4);
	struct family d = nat(&r, &e, zero, succ), other = nat(&r, &e, zero, succ);
	const struct ir_term *v0 = value(&r, d, zero, NULL), *v1 = value(&r, d, succ, v0), *v2 = value(&r, d, succ, v1);
	const struct ir_term *z = binder(&r), *m = frame(&r, &e, d, g, z, f(&r, d.value_type, 1));
	const struct ir_term *ret0 = ir_cbpv_apply(&r.cbpv, IR_CBPV_RETURN, 1, &v0);
	const struct ir_term *b0 = branch(&r, &e, g, m, zero, ret0);
	const struct ir_term *n = binder(&r), *ih = binder(&r);
	const struct ir_term *ih_type = ir_cbpv_apply(&r.cbpv, IR_CBPV_U, 1, (const struct ir_term *[]){f(&r, d.value_type, 1)});
	const struct ir_term *forced = ir_cbpv_apply(&r.cbpv, IR_CBPV_FORCE, 1, &ih);
	const struct ir_term *extracted = ir_cbpv_apply(&r.cbpv, IR_CBPV_EXTRACT, 1, &forced);
	const struct ir_term *body = ir_application(r.graph, ir_datatype_constructor(&r.datatypes, d.family, succ), extracted);
	body = ir_typed_lambda(&r.pi, d.value_type, n->as.reference, ir_typed_lambda(&r.pi, ih_type, ih->as.reference, body));
	const struct ir_term *b1 = branch(&r, &e, g, m, succ, body);
	const struct ir_term *empty = p1(&r, r.induction_rules.empty, m);
	const struct ir_term *partial = p2(&r, r.induction_rules.push, b0, empty);
	const struct ir_term *branches = p2(&r, r.induction_rules.push, b1, partial);
	check(&r, branches, 1);
	const struct ir_term *pv = infer(&r, &e, g, v2), *pr = infer(&r, &e, g, f(&r, d.value_type, 1));
	const struct ir_term *formed = p(&r, r.induction_rules.instance_type, 3,
		(const struct ir_term *[]){m, d.type, pv});
	struct ir_sequent instance = check(&r, formed, 1), ordinary = check(&r, pr, 1);
	assert(instance.kind == IR_COMPUTATION_TYPE && instance.classifier == ordinary.classifier &&
		ir_alpha_equal(instance.subject, ordinary.subject) == 1);
	check(&r, p(&r, r.induction_rules.instance_type, 3,
		(const struct ir_term *[]){m, other.type, pv}), 0);
	check(&r, p(&r, r.induction_rules.instance_type, 3,
		(const struct ir_term *[]){m, d.type, infer(&r, &e, g, value(&r, other, zero, NULL))}), 0);
	check(&r, p(&r, r.induction_rules.instance_type, 3,
		(const struct ir_term *[]){m, pr, pv}), 0);
	check(&r, p(&r, r.induction_rules.instance_type, 3,
		(const struct ir_term *[]){pr, d.type, pv}), 0);
	instance_producers(&r, &e, m, d.type, pv);
	check(&r, p(&r, r.induction_rules.motive, 4, (const struct ir_term *[]){d.schemas, pr, d.seal, z}), 0);
	check(&r, p(&r, r.induction_rules.motive, 4, (const struct ir_term *[]){d.schemas, d.type, d.seal, z}), 0);
	check(&r, p(&r, r.induction_rules.motive, 4, (const struct ir_term *[]){d.schemas, pr, d.seal, d.seal}), 0);
	const struct ir_term *result = induct(&r, m, branches, pv, pr);
	struct ir_sequent checked = check(&r, result, 1); assert(checked.kind == IR_COMPUTATION);
	reconstruct(&r, &e, g, result);
	const struct ir_term *head, *raw[4]; assert(ir_spine(checked.subject, 4, &head, raw));
	reject_source(&r, &e, g, ir_datatype_induction(&r.datatypes, raw[0], raw[1], r.datatypes.branches_empty, raw[3]));
	reject_source(&r, &e, g, ir_datatype_induction(&r.datatypes, raw[0], raw[1], raw[2], value(&r, other, zero, NULL)));
	/* The shared producer quotes a VALUE_TYPE motive as F TOTAL empty,
	 * exactly as source Match does. Native motive rules still require CF. */
	const struct ir_term *value_motive = infer(&r, &e, g, ir_datatype_induction(&r.datatypes,
		raw[0], ir_lambda(r.graph, z->as.reference, d.value_type), raw[2], raw[3]));
	struct ir_sequent value_motive_result = check(&r, value_motive, 1);
	assert(value_motive_result.kind == checked.kind &&
		ir_alpha_equal(value_motive_result.classifier, checked.classifier) == 1);
	struct ir_sequent reduced = check(&r, p1(&r, r.conversion.proof_reduce, result), 1);
	const struct ir_term *returned;
	assert(ir_cbpv_view(&r.cbpv, IR_CBPV_RETURN, reduced.subject, &returned) && ir_alpha_equal(returned, v2) == 1);
	check(&r, induct(&r, m, empty, pv, pr), 0); check(&r, induct(&r, m, partial, pv, pr), 0);
	check(&r, p2(&r, r.induction_rules.push, b0, partial), 0);
	check(&r, induct(&r, m, branches, infer(&r, &e, g, value(&r, other, zero, NULL)), pr), 0);
	check(&r, induct(&r, m, branches, infer(&r, &e, g, ret0), pr), 0);
	check(&r, induct(&r, m, branches, pv, d.type), 0);
	check(&r, induct(&r, m, branches, pv, infer(&r, &e, g, f(&r, other.value_type, 1))), 0);
	check(&r, p(&r, r.induction_rules.branch, 4, (const struct ir_term *[]){m, d.type, pv, zero}), 0);
	check(&r, p(&r, r.induction_rules.branch, 4, (const struct ir_term *[]){m, pr, infer(&r, &e, g, ret0), succ}), 0);
	check(&r, p(&r, r.induction_rules.branch, 4, (const struct ir_term *[]){m, pr, infer(&r, &e, g, ret0),
		ir_label(&r.scalars, IR_LABEL_COMPILE, "zero", 4)}), 0);
	const struct ir_term *pm = frame(&r, &e, d, g, z, f(&r, d.value_type, 0));
	check(&r, p2(&r, r.induction_rules.push, b0, p1(&r, r.induction_rules.empty, pm)), 0);
	check(&r, induct(&r, pm, branches, pv, pr), 0);
	/* The ignored IH is not forced even when its recursive argument is neutral. */
	body = ir_typed_lambda(&r.pi, d.value_type, n->as.reference, ir_typed_lambda(&r.pi, ih_type, ih->as.reference, ret0));
	const struct ir_term *ignore = branch(&r, &e, g, m, succ, body);
	const struct ir_term *lazy = p2(&r, r.induction_rules.push, ignore, partial);
	const struct ir_term *neutral = binder(&r);
	const struct ir_term *gn = p(&r, r.verifier.proof_context_extend, 3, (const struct ir_term *[]){g, d.type, neutral});
	const struct ir_term *mn = p2(&r, r.verifier.proof_weaken, m, gn), *bn = p2(&r, r.verifier.proof_weaken, lazy, gn);
	const struct ir_term *rn = p2(&r, r.verifier.proof_weaken, pr, gn);
	const struct ir_term *node = value(&r, d, succ, neutral);
	result = induct(&r, mn, bn, infer(&r, &e, gn, node), rn);
	reduced = check(&r, p1(&r, r.conversion.proof_head, result), 1);
	assert(ir_cbpv_view(&r.cbpv, IR_CBPV_RETURN, reduced.subject, &returned) && ir_alpha_equal(returned, v0) == 1);
	result = induct(&r, mn, bn, infer(&r, &e, gn, neutral), rn);
	checked = check(&r, result, 1);
	/* The motive's formal key may shadow an ambient key; its scrutinee stays free. */
	const struct ir_term *shadow = ir_datatype_induction(&r.datatypes, d.family,
		ir_lambda(r.graph, neutral->as.reference, f(&r, d.value_type, 1)), check(&r, bn, 1).subject, neutral);
	struct ir_sequent shadowed = check(&r, infer(&r, &e, gn, shadow), 1);
	assert(ir_spine(shadowed.subject, 4, &head, raw) && raw[3] == neutral && ir_free_occurs(shadowed.subject, neutral->as.reference) == 1);
	struct ir_compute work;
	ir_compute_init(&work, r.graph, r.conversion.rules, r.conversion.rule_count, checked.subject, IR_WEAK_HEAD);
	assert(ir_compute_advance(&work, 100000) == IR_COMPUTE_BLOCKED);
	reduced = check(&r, p1(&r, r.conversion.proof_reduce, result), 1);
	assert(reduced.kind == IR_COMPUTATION && ir_alpha_equal(reduced.classifier, checked.classifier) == 1);
	check(&r, ir_sequent_term(&r.verifier, &checked), 0);
	/* A genuinely dependent motive is checked at each constructed scrutinee. */
	const struct ir_term *equal = ir_hott_instance(&r.hott, r.hott.equal, z, z);
	const struct ir_term *dependent = frame(&r, &e, d, g, z, f(&r, equal, 1));
	const struct ir_term *db0 = reflexive_branch(&r, &e, d, dependent, zero, 0);
	const struct ir_term *db1 = reflexive_branch(&r, &e, d, dependent, succ, 1);
	const struct ir_term *dbs = p2(&r, r.induction_rules.push, db1,
		p2(&r, r.induction_rules.push, db0, p1(&r, r.induction_rules.empty, dependent)));
	struct ir_sequent df = check(&r, dependent, 1); const struct ir_term *dm;
	assert(ir_datatype_motive_view(&r.induction_rules, &df, NULL, &dm, NULL));
	const struct ir_term *dependent_type = ir_substitute(r.graph, dm->as.lambda.body, 1,
		&(struct ir_binding){dm->as.lambda.binder, v2});
	result = induct(&r, dependent, dbs, pv, infer(&r, &e, g, dependent_type));
	reconstruct(&r, &e, g, result);
	check(&r, result, 1); reduced = check(&r, p1(&r, r.conversion.proof_head, result), 1);
	assert(ir_cbpv_view(&r.cbpv, IR_CBPV_RETURN, reduced.subject, &returned));
	check(&r, induct(&r, dependent, dbs, pv, pr), 0);
	check(&r, induct(&r, m, dbs, pv, pr), 0);
	/* Induction may return a computation-Pi; its bound is no value witness. */
	const struct ir_term *y = binder(&r), *fy = f(&r, d.value_type, 1);
	const struct ir_term *function_type = ir_pi_type(&r.pi, d.value_type, y->as.reference, fy);
	const struct ir_term *mf = frame(&r, &e, d, g, z, function_type);
	const struct ir_term *ry = ir_cbpv_apply(&r.cbpv, IR_CBPV_RETURN, 1, &y);
	const struct ir_term *identity = ir_typed_lambda(&r.pi, d.value_type, y->as.reference, ry);
	const struct ir_term *fb0 = branch(&r, &e, g, mf, zero, identity);
	const struct ir_term *function_ih = ir_cbpv_apply(&r.cbpv, IR_CBPV_U, 1, &function_type);
	body = ir_typed_lambda(&r.pi, d.value_type, n->as.reference, ir_typed_lambda(&r.pi, function_ih, ih->as.reference, forced));
	const struct ir_term *fb1 = branch(&r, &e, g, mf, succ, body);
	const struct ir_term *fbs = p2(&r, r.induction_rules.push, fb1,
		p2(&r, r.induction_rules.push, fb0, p1(&r, r.induction_rules.empty, mf)));
	result = induct(&r, mf, fbs, pv, infer(&r, &e, g, function_type));
	reconstruct(&r, &e, g, result);
	checked = check(&r, result, 1); assert(checked.kind == IR_COMPUTATION);
	check(&r, p1(&r, r.pi_rules.type_value, result), 0);
	const struct ir_term *application = p2(&r, r.pi_rules.application, result, infer(&r, &e, g, v0));
	reduced = check(&r, p1(&r, r.conversion.proof_reduce, application), 1);
	assert(ir_cbpv_view(&r.cbpv, IR_CBPV_RETURN, reduced.subject, &returned) && ir_alpha_equal(returned, v0) == 1);
	/* A partial ambient computation keeps its quality through recursion and IHs. */
	const struct ir_term *q = binder(&r), *partial_type = f(&r, d.value_type, 0);
	const struct ir_term *quoted = ir_cbpv_apply(&r.cbpv, IR_CBPV_U, 1, &partial_type);
	const struct ir_term *gq = p(&r, r.verifier.proof_context_extend, 3,
		(const struct ir_term *[]){g, infer(&r, &e, g, quoted), q});
	struct family dq = d;
	dq.schemas = p2(&r, r.verifier.proof_weaken, d.schemas, gq);
	dq.type = p2(&r, r.verifier.proof_weaken, d.type, gq);
	const struct ir_term *mq = frame(&r, &e, dq, gq, z, partial_type);
	const struct ir_term *fq = ir_cbpv_apply(&r.cbpv, IR_CBPV_FORCE, 1, &q);
	const struct ir_term *qb0 = branch(&r, &e, gq, mq, zero, fq);
	body = ir_typed_lambda(&r.pi, d.value_type, n->as.reference, ir_typed_lambda(&r.pi, quoted, ih->as.reference, forced));
	const struct ir_term *qb1 = branch(&r, &e, gq, mq, succ, body);
	const struct ir_term *qbs = p2(&r, r.induction_rules.push, qb1,
		p2(&r, r.induction_rules.push, qb0, p1(&r, r.induction_rules.empty, mq)));
	const struct ir_term *qv = infer(&r, &e, gq, v2), *qr = infer(&r, &e, gq, partial_type);
	result = induct(&r, mq, qbs, qv, qr); check(&r, result, 1);
	reconstruct(&r, &e, gq, result);
	reduced = check(&r, p1(&r, r.conversion.proof_reduce, result), 1);
	assert(reduced.kind == IR_COMPUTATION && ir_alpha_equal(reduced.subject, fq) == 1 && ir_alpha_equal(reduced.classifier, partial_type) == 1);
	check(&r, induct(&r, mq, qbs, qv, infer(&r, &e, gq, f(&r, d.value_type, 1))), 0);
	/* A dependent record branch returns its first field, with no recursive IH. */
	const struct ir_term *a = binder(&r), *x = binder(&r), *self = binder(&r);
	const struct ir_term *pack = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "pack", 4), *u0 = ir_universe(&r.pi, "0");
	body = ir_pi_type(&r.pi, u0, a->as.reference, ir_pi_type(&r.pi, a, x->as.reference, f(&r, self, 1)));
	const struct ir_term *row = ir_datatype_schema(&r.datatypes, pack, self->as.reference, body);
	struct family pd = define(&r, &e, ir_universe(&r.pi, "1"), ir_datatype_schemas_push(&r.datatypes, row, r.datatypes.schemas_empty));
	const struct ir_term *pf = frame(&r, &e, pd, g, z, f(&r, u0, 1));
	const struct ir_term *ra = ir_cbpv_apply(&r.cbpv, IR_CBPV_RETURN, 1, &a);
	body = ir_typed_lambda(&r.pi, u0, a->as.reference, ir_typed_lambda(&r.pi, a, x->as.reference, ra));
	const struct ir_term *pb = branch(&r, &e, g, pf, pack, body);
	const struct ir_term *pbs = p2(&r, r.induction_rules.push, pb, p1(&r, r.induction_rules.empty, pf));
	const struct ir_term *arguments = ir_datatype_arguments_push(&r.datatypes, d.value_type,
		ir_datatype_arguments_push(&r.datatypes, v0, r.datatypes.arguments_empty));
	const struct ir_term *packed = ir_datatype_value(&r.datatypes, pd.family, pack, arguments);
	result = induct(&r, pf, pbs, infer(&r, &e, g, packed), infer(&r, &e, g, f(&r, u0, 1)));
	reconstruct(&r, &e, g, result);
	reduced = check(&r, p1(&r, r.conversion.proof_reduce, result), 1);
	assert(ir_cbpv_view(&r.cbpv, IR_CBPV_RETURN, reduced.subject, &returned) && ir_alpha_equal(returned, d.value_type) == 1);
	/* The two explicit maps between independent two-point declarations differ. */
	const struct ir_term *one = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "one", 3);
	const struct ir_term *rz = ir_datatype_schema(&r.datatypes, zero, self->as.reference, f(&r, self, 1));
	const struct ir_term *ro = ir_datatype_schema(&r.datatypes, one, self->as.reference, f(&r, self, 1));
	const struct ir_term *bool_rows = ir_datatype_schemas_push(&r.datatypes, rz,
		ir_datatype_schemas_push(&r.datatypes, ro, r.datatypes.schemas_empty));
	struct family t1 = define(&r, &e, u0, bool_rows), t2 = define(&r, &e, u0, bool_rows);
	assert(ir_alpha_equal(t1.value_type, t2.value_type) == 0);
	const struct ir_term *tf = frame(&r, &e, t1, g, z, f(&r, t2.value_type, 1));
	const struct ir_term *target_zero = value(&r, t2, zero, NULL), *target_one = value(&r, t2, one, NULL);
	const struct ir_term *targets[] = {target_zero, target_one};
	const struct ir_term *tp = infer(&r, &e, g, value(&r, t1, zero, NULL));
	const struct ir_term *tr = infer(&r, &e, g, f(&r, t2.value_type, 1));
	for (size_t swap = 0; swap < 2; ++swap) {
		const struct ir_term *rzero = ir_cbpv_apply(&r.cbpv, IR_CBPV_RETURN, 1, &targets[swap]);
		const struct ir_term *rone = ir_cbpv_apply(&r.cbpv, IR_CBPV_RETURN, 1, &targets[1 - swap]);
		const struct ir_term *tz = branch(&r, &e, g, tf, zero, rzero), *to = branch(&r, &e, g, tf, one, rone);
		const struct ir_term *tb = p2(&r, r.induction_rules.push, tz,
			p2(&r, r.induction_rules.push, to, p1(&r, r.induction_rules.empty, tf)));
		result = induct(&r, tf, tb, tp, tr);
		reconstruct(&r, &e, g, result);
		reduced = check(&r, p1(&r, r.conversion.proof_reduce, result), 1);
		assert(ir_cbpv_view(&r.cbpv, IR_CBPV_RETURN, reduced.subject, &returned) && ir_alpha_equal(returned, targets[swap]) == 1);
		check(&r, induct(&r, tf, tb, infer(&r, &e, g, target_zero), tr), 0);
	}
	ir_elaborator_destroy(&e); assert(ir_runtime_destroy(&r));
	size_t count = reconstruction_allocations(SIZE_MAX); assert(count);
	if (cases_only) { printf("induction-native-cases: checked; allocations=%zu\n", count); return 0; }
	for (size_t i = 0; i < count; ++i) reconstruction_allocations(i);
	printf("induction-native: shared/native dependent motives, fields/Pi/partial quality, exact coverage, nominal choices, shadowing, lazy IHs, neutral preservation and %zu reconstruction allocation faults passed\n", count);
	return 0;
}
