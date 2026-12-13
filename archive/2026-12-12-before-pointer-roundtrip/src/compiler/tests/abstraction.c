#include "elaborator.h"
#include "module.h"
#include "memory.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct fixture {
	struct ir_runtime r;
	struct ir_elaborator e;
	const struct ir_term *opaque, *opaque_type, *blocked_type, *blocked;
};
static const char type_owner, proof_owner, block_owner;

static const struct ir_term *p1(struct fixture *f, const struct ir_term *op, const struct ir_term *a)
{ return ir_proof(&f->r.verifier, op, 1, &a); }
static const struct ir_term *p2(struct fixture *f, const struct ir_term *op, const struct ir_term *a, const struct ir_term *b)
{ return ir_proof(&f->r.verifier, op, 2, (const struct ir_term *[]){a, b}); }
static const struct ir_term *p3(struct fixture *f, const struct ir_term *op, const struct ir_term *a, const struct ir_term *b, const struct ir_term *c)
{ return ir_proof(&f->r.verifier, op, 3, (const struct ir_term *[]){a, b, c}); }
static const struct ir_term *key(struct fixture *f)
{ return ir_reference(f->r.graph, ir_object_create(f->r.graph, IR_BINDER, NULL, NULL)); }
static const struct ir_term *universe(struct fixture *f, const struct ir_term *context, const char *digits)
{ return p2(f, f->r.pi_rules.universe, context, ir_universe(&f->r.pi, digits)); }

static int opaque_type(void *state, struct ir_verifier *v, const struct ir_term *const *a,
	const struct ir_sequent *p, struct ir_conclusion *c)
{
	(void)v; (void)a; struct fixture *f = state;
	if (p[0].kind != IR_CONTEXT) return 0;
	c->sequent = (struct ir_sequent){IR_VALUE_TYPE, p[0].subject, f->opaque, ir_universe(&f->r.pi, "0")};
	return 1;
}
static int blocked_type(void *state, struct ir_verifier *v, const struct ir_term *const *a,
	const struct ir_sequent *p, struct ir_conclusion *c)
{
	(void)v; (void)a;
	if (p[0].kind != IR_CONTEXT) return 0;
	c->computation = ((struct fixture *)state)->blocked; return 2;
}
static int block(void *state, struct ir_graph *g, const struct ir_term *t, struct ir_reduction *out)
{ (void)g; (void)out; return t == ((struct fixture *)state)->blocked ? 3 : 0; }

static void init(struct fixture *f, int custom)
{
	*f = (struct fixture){0}; assert(ir_runtime_init(&f->r));
	if (custom) {
		f->opaque = ir_language_intrinsic(&f->r.language, "test_opaque_type", &type_owner);
		f->blocked = ir_language_intrinsic(&f->r.language, "test_blocked_type", &block_owner);
		f->opaque_type = ir_verifier_register(&f->r.verifier, "test_opaque_type_proof", &proof_owner, 1, 1, f, opaque_type);
		f->blocked_type = ir_verifier_register(&f->r.verifier, "test_blocked_type_proof", &proof_owner, 1, 1, f, blocked_type);
		assert(f->opaque && f->blocked && f->opaque_type && f->blocked_type);
		assert(ir_verifier_compute(&f->r.verifier, (struct ir_rule){&block_owner, f, block}));
	}
	assert(ir_elaborator_init(&f->e, &f->r));
}
static void destroy(struct fixture *f)
{ ir_elaborator_destroy(&f->e); assert(ir_runtime_destroy(&f->r)); }

static struct ir_sequent check(struct fixture *f, const struct ir_term *proof, int valid)
{
	struct ir_verification *work = ir_verification_start(&f->r.verifier, proof); assert(work);
	enum ir_compute_status status = ir_verification_advance(work, 1000000);
	struct ir_sequent result = {0}; assert(status == (valid ? IR_COMPUTE_DONE : IR_COMPUTE_ERROR));
	assert(ir_verification_result(work, &result) == valid); ir_verification_destroy(work); return result;
}
static const struct ir_term *descriptor(struct fixture *f, const struct ir_term *proof)
{ struct ir_sequent s = check(f, proof, 1); return ir_inferred_term(&f->r.inferred, proof, &s); }

static char *save(struct fixture *f, const struct ir_term *term, size_t *length)
{
	struct ir_module module; ir_module_init(&module, &f->r.pi); module.artifact = 1;
	assert(ir_module_emit(&module, NULL, IR_DEFINITION, "work", term, NULL));
	struct ir_diagnostic diagnostic; FILE *stream = tmpfile();
	assert(stream && ir_module_write(stream, &module, &diagnostic));
	long size = ftell(stream); assert(size > 0); *length = (size_t)size;
	char *text = malloc(*length); assert(text);
	assert(!fseek(stream, 0, SEEK_SET) && fread(text, 1, *length, stream) == *length);
	assert(!fclose(stream)); ir_module_destroy(&module); return text;
}

static size_t trial(int custom, size_t after, const char *output)
{
	struct fixture f; init(&f, custom);
	struct ir_runtime *r = &f.r;
	const struct ir_term *empty = r->verifier.proof_empty_context, *x = key(&f);
	const struct ir_term *domain;
	if (custom) domain = p1(&f, f.opaque_type, empty);
	else {
		/* A TYPE whose subject remains EXTRACT of a reducible application. */
		const struct ir_term *y = key(&f);
		const struct ir_term *gy = p3(&f, r->verifier.proof_context_extend, empty, universe(&f, empty, "1"), y);
		const struct ir_term *body = p1(&f, r->cbpv_rules.return_, universe(&f, gy, "0"));
		const struct ir_term *lambda = p3(&f, r->pi_rules.lambda, universe(&f, empty, "1"), body, y);
		const struct ir_term *call = p2(&f, r->pi_rules.application, lambda, universe(&f, empty, "0"));
		domain = p1(&f, r->pi_rules.value_type, p1(&f, r->cbpv_rules.extract, call));
	}
	struct ir_sequent domain_type = check(&f, domain, 1);
	const struct ir_term *context = p3(&f, r->verifier.proof_context_extend, empty, domain, x);
	const struct ir_term *body = p1(&f, r->cbpv_rules.return_, universe(&f, context, "0"));
	const struct ir_term *type = p3(&f, r->cbpv_rules.f, universe(&f, context, "1"), r->cbpv.total, r->cbpv.empty_effects);
	/* The same binder occurs in a different, valid context. Its candidate
	 * domain must fail Lambda's exact context check before the real domain. */
	const struct ir_term *other = p3(&f, r->verifier.proof_context_extend, empty, universe(&f, empty, "1"), x);
	body = p2(&f, r->verifier.proof_require, other, body);
	const struct ir_term *body_desc = descriptor(&f, body), *type_desc = descriptor(&f, type);
	const struct ir_term *term_key = key(&f), *type_key = key(&f);
	const struct ir_term *continuation = ir_elaboration_native(&f.e.core, r->verifier.proof_require, 2,
		(const struct ir_term *[]){type_key, term_key});
	continuation = ir_lambda(r->graph, type_key->as.reference, continuation);
	continuation = ir_lambda(r->graph, term_key->as.reference, continuation);
	const struct ir_term *request = ir_elaboration_abstract_computation(&f.e.core, body_desc, type_desc, continuation);
	assert(request);
	struct ir_compute work;
	ir_compute_init(&work, r->graph, r->verifier.computations, r->verifier.computation_count, request, IR_WEAK_HEAD);
	struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	enum ir_compute_status status = ir_compute_advance(&work, 1000000);
	int failed = ir_memory_end(&memory); size_t attempts = memory.attempts;
	if (after != SIZE_MAX) {
		assert(failed && status == IR_COMPUTE_FAULT); destroy(&f); return attempts;
	}
	if (status != IR_COMPUTE_DONE) fprintf(stderr, "abstraction status=%d steps=%llu\n", status, (unsigned long long)work.steps);
	assert(!failed && status == IR_COMPUTE_DONE);
	const struct ir_term *proof = ir_inferred_claim(&r->inferred, work.term); assert(proof);
	struct ir_sequent closed = check(&f, proof, 1);
	assert(closed.kind == IR_COMPUTATION && closed.context == r->verifier.empty_context);
	const struct ir_term *expected = ir_typed_lambda(&r->pi, domain_type.subject, x->as.reference, check(&f, body, 1).subject);
	assert(ir_alpha_equal(closed.subject, expected) == 1);
	if (custom) {
		const struct ir_term *blocked_domain = p1(&f, f.blocked_type, empty);
		const struct ir_term *blocked_context = p3(&f, r->verifier.proof_context_extend, empty, blocked_domain, x);
		const struct ir_term *blocked_body = p2(&f, r->verifier.proof_require, blocked_context, body);
		struct ir_sequent displayed = check(&f, body, 1);
		const struct ir_term *untrusted = ir_inferred_term(&r->inferred, blocked_body, &displayed);
		const struct ir_term *blocked_request = ir_elaboration_abstract_computation(&f.e.core, untrusted, type_desc, continuation);
		struct ir_compute blocked_work;
		ir_compute_init(&blocked_work, r->graph, r->verifier.computations, r->verifier.computation_count, blocked_request, IR_WEAK_HEAD);
		/* Conditional construction may finish before its producer is admitted.
		 * The full native certificate must still retain that blocked guard. */
		enum ir_compute_status planned = ir_compute_advance(&blocked_work, 1000000);
		if (planned == IR_COMPUTE_DONE) {
			const struct ir_term *claim = ir_inferred_claim(&r->inferred, blocked_work.term);
			struct ir_verification *native = ir_verification_start(&r->verifier, claim); assert(native);
			enum ir_compute_status checked = ir_verification_advance(native, 1000000);
			assert(checked == IR_COMPUTE_BLOCKED && !ir_verification_result(native, NULL));
			ir_verification_destroy(native);
		} else assert(planned == IR_COMPUTE_BLOCKED);
		/* Force a single candidate whose domain itself is blocked. Unlike an
		 * inert guarded body, this domain must be checked before abstraction. */
		const struct ir_term *guarded_domain = p2(&f, r->verifier.proof_require, blocked_domain, domain);
		const struct ir_term *guarded_context = p3(&f, r->verifier.proof_context_extend, empty, guarded_domain, x);
		const struct ir_term *held_body = p1(&f, r->cbpv_rules.return_, universe(&f, guarded_context, "0"));
		const struct ir_term *held = ir_inferred_term(&r->inferred, held_body, &displayed);
		blocked_request = ir_elaboration_abstract_computation(&f.e.core, held, type_desc, continuation);
		ir_compute_init(&blocked_work, r->graph, r->verifier.computations, r->verifier.computation_count, blocked_request, IR_WEAK_HEAD);
		assert(ir_compute_advance(&blocked_work, 1000000) == IR_COMPUTE_BLOCKED);
	} else {
		size_t whole_length; char *whole = save(&f, work.term, &whole_length);
		for (size_t cut = 0; cut < 3; ++cut) {
			uint64_t fuel = cut == 0 ? 17 : cut == 1 ? work.steps / 2 : work.steps - 1;
			struct ir_compute partial;
			ir_compute_init(&partial, r->graph, r->verifier.computations, r->verifier.computation_count, request, IR_WEAK_HEAD);
			assert(ir_compute_advance(&partial, fuel) == IR_COMPUTE_PENDING);
			size_t length; char *text = save(&f, partial.term, &length);
			struct fixture fresh; init(&fresh, 0);
			struct ir_module module; ir_module_init(&module, &fresh.r.pi); struct ir_diagnostic diagnostic;
			assert(ir_module_read(&module, text, length, 0, NULL, &diagnostic)); free(text);
			struct ir_compute resumed;
			ir_compute_init(&resumed, fresh.r.graph, fresh.r.verifier.computations, fresh.r.verifier.computation_count,
				ir_module_export(&module, "work", 4), IR_WEAK_HEAD);
			assert(ir_compute_advance(&resumed, work.steps - fuel) == IR_COMPUTE_PENDING);
			assert(resumed.steps == work.steps - fuel);
			/* Raw compute observes the terminal form on the next call without
			 * consuming another contraction. Check that observation separately. */
			assert(ir_compute_advance(&resumed, 0) == IR_COMPUTE_PENDING);
			assert(ir_compute_advance(&resumed, 1) == IR_COMPUTE_DONE);
			assert(resumed.steps == work.steps - fuel);
			check(&fresh, ir_inferred_claim(&fresh.r.inferred, resumed.term), 1);
			text = save(&fresh, resumed.term, &length);
			assert(length == whole_length && !memcmp(text, whole, length)); free(text);
			ir_module_destroy(&module); destroy(&fresh);
		}
		if (output) {
			FILE *stream = fopen(output, "wb"); assert(stream && fwrite(whole, 1, whole_length, stream) == whole_length && !fclose(stream));
		}
		free(whole);
	}
	destroy(&f); return attempts;
}

int main(int argc, char **argv)
{
	assert(argc <= 2);
	if (argc == 2) { trial(0, SIZE_MAX, argv[1]); return 0; }
	trial(1, SIZE_MAX, NULL);
	size_t count = trial(0, SIZE_MAX, NULL);
	for (size_t i = 0; i < count; ++i) trial(0, i, NULL);
	printf("abstraction: opaque/exact domains, ambiguous proof candidates, blocked propagation, fresh source-free replay and %zu allocation faults passed\n", count);
	return 0;
}
