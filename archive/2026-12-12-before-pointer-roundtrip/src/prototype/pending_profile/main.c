#define _POSIX_C_SOURCE 200809L
#include "elaborator.h"
#include "compile.h"
#include "artifact.h"
#include "store.h"

#include <inttypes.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

struct measure { uint64_t count; double seconds; };
static struct measure alpha, substitute, proof_find, codomain, schemas;
static struct ir_table schema_requests;
static uint64_t schema_repeated;
static size_t schema_epoch;
static int measuring;

static double now(void)
{
	struct timespec value;
	if (clock_gettime(CLOCK_MONOTONIC, &value)) abort();
	return (double)value.tv_sec + (double)value.tv_nsec / 1000000000.0;
}

int __real_ir_alpha_equal(const struct ir_term *, const struct ir_term *);
int __wrap_ir_alpha_equal(const struct ir_term *left, const struct ir_term *right)
{
	double start = measuring ? now() : 0;
	int result = __real_ir_alpha_equal(left, right);
	if (measuring) { ++alpha.count; alpha.seconds += now() - start; }
	return result;
}

int __real_ir_alpha_equal_many(size_t, const struct ir_term *const *, const struct ir_term *const *);
int __wrap_ir_alpha_equal_many(size_t count, const struct ir_term *const *left, const struct ir_term *const *right)
{
	double start = measuring ? now() : 0;
	int result = __real_ir_alpha_equal_many(count, left, right);
	if (measuring) { ++alpha.count; alpha.seconds += now() - start; }
	return result;
}

const struct ir_term *__real_ir_substitute(struct ir_graph *, const struct ir_term *, size_t, const struct ir_binding *);
const struct ir_term *__wrap_ir_substitute(struct ir_graph *graph, const struct ir_term *term,
	size_t count, const struct ir_binding *bindings)
{
	double start = measuring ? now() : 0;
	const struct ir_term *result = __real_ir_substitute(graph, term, count, bindings);
	if (measuring) { ++substitute.count; substitute.seconds += now() - start; }
	return result;
}

int __real_ir_proof_find(const struct ir_verifier *, const struct ir_term *,
	int (*)(void *, const struct ir_proof_rule *, const struct ir_term *const *), void *, const struct ir_term **);
int __wrap_ir_proof_find(const struct ir_verifier *v, const struct ir_term *term,
	int (*select)(void *, const struct ir_proof_rule *, const struct ir_term *const *), void *state,
	const struct ir_term **result)
{
	double start = measuring ? now() : 0;
	int status = __real_ir_proof_find(v, term, select, state, result);
	if (measuring) { ++proof_find.count; proof_find.seconds += now() - start; }
	return status;
}

int __real_ir_elaboration_pi_codomain(struct ir_elaboration *, struct ir_pi_verifier *,
	const struct ir_term *, const struct ir_object *, const struct ir_term **);
int __wrap_ir_elaboration_pi_codomain(struct ir_elaboration *source, struct ir_pi_verifier *pi,
	const struct ir_term *expected, const struct ir_object *binder, const struct ir_term **result)
{
	double start = measuring ? now() : 0;
	int status = __real_ir_elaboration_pi_codomain(source, pi, expected, binder, result);
	if (measuring) { ++codomain.count; codomain.seconds += now() - start; }
	return status;
}

const struct ir_term *__real_ir_elaboration_datatype_schemas_request(struct ir_elaboration_datatype *,
	const struct ir_term *, const struct ir_term *, const struct ir_term *);
const struct ir_term *__wrap_ir_elaboration_datatype_schemas_request(struct ir_elaboration_datatype *owner,
	const struct ir_term *context, const struct ir_term *environment, const struct ir_term *family)
{
	double start = measuring ? now() : 0;
	if (measuring) {
		size_t epoch = ir_graph_epoch(owner->source->inferred->verifier->language->graph);
		if (epoch != schema_epoch) { ir_table_clear(&schema_requests); schema_epoch = epoch; }
		/* Exact triples within one graph epoch; no query result is reused. */
		_Static_assert(sizeof(size_t) >= sizeof(uintptr_t), "diagnostic pointer key must fit");
		size_t scope = (size_t)(uintptr_t)environment;
		struct ir_entry *old = ir_table_find(&schema_requests, context, family, scope);
		if (old && old->first) ++schema_repeated;
		else if (!ir_table_put(&schema_requests, context, family, scope, context)) abort();
	}
	const struct ir_term *result = __real_ir_elaboration_datatype_schemas_request(owner, context, environment, family);
	if (measuring) { ++schemas.count; schemas.seconds += now() - start; }
	return result;
}

struct operation {
	const struct ir_term *head, *native;
	size_t arity;
	uint64_t calls, outcomes[6];
	double seconds;
};
struct profile {
	struct ir_language *language;
	struct ir_verifier *verifier;
	const struct ir_term *native;
	struct operation operations[256];
	size_t count;
	struct ir_table seen;
	uint64_t repeated, calls;
	const struct ir_term *last_rewrite, *last_failure, *last_native;
};
struct forwarding { struct ir_rule rule; struct profile *profile; };

static const struct ir_term *head_of(const struct ir_term *term, size_t *arity)
{
	*arity = 0;
	while (term->kind == IR_APPLICATION) { ++*arity; term = term->as.application.function; }
	return term;
}

static const char *name_of(struct ir_language *language, const struct ir_term *term)
{
	size_t ignored;
	term = head_of(term, &ignored);
	if (term->kind == IR_LAMBDA) return "lambda";
	if (term->as.reference->kind == IR_BINDER) return "binder";
	const char *name = ir_language_name(language, term->as.reference);
	return name ? name : "unnamed semantic reference";
}

static int forward(void *state, struct ir_graph *graph, const struct ir_term *term, struct ir_reduction *out)
{
	struct forwarding *f = state; struct profile *p = f->profile;
	double start = now();
	int result = f->rule.reduce ? f->rule.reduce(f->rule.state, graph, term, out) : -1;
	double seconds = now() - start;
	size_t arity; const struct ir_term *head = head_of(term, &arity), *native = NULL;
	if (head == p->verifier->rule && arity == 3) p->last_native = term;
	if (head == p->native && arity) {
		const struct ir_term *cursor = term;
		for (size_t i = 1; i < arity; ++i) cursor = cursor->as.application.function;
		native = cursor->as.application.argument;
	}
	size_t slot = 0;
	while (slot < p->count && (p->operations[slot].head != head || p->operations[slot].native != native || p->operations[slot].arity != arity)) ++slot;
	if (slot == p->count && slot < sizeof(p->operations) / sizeof(*p->operations)) {
		p->operations[slot] = (struct operation){.head = head, .native = native, .arity = arity}; ++p->count;
	}
	if (slot < p->count) {
		struct operation *operation = &p->operations[slot];
		++operation->calls; operation->seconds += seconds;
		if (result >= -2 && result <= 3) ++operation->outcomes[result + 2];
	}
	++p->calls;
	struct ir_entry *seen = ir_table_find(&p->seen, term, NULL, 0);
	if (seen && seen->first) ++p->repeated;
	else if (!ir_table_put(&p->seen, term, NULL, 0, term)) abort();
	if (seconds > 0.02) fprintf(stderr, "slow owner=%s native=%s seconds=%.6f action=%d\n",
		name_of(p->language, head), native ? name_of(p->language, native) : "none", seconds, result);
	if (result == 1) p->last_rewrite = term;
	if (result == -1) {
		p->last_failure = term;
		fprintf(stderr, "rejected owner=%s native=%s arity=%zu\n",
			name_of(p->language, head), native ? name_of(p->language, native) : "none", arity);
	}
	return result;
}

static void measure_json(const char *name, struct measure value)
{
	printf("\"%s\":{\"calls\":%" PRIu64 ",\"seconds\":%.6f}", name, value.count, value.seconds);
}

int main(int argc, char **argv)
{
	uint64_t budget;
	if ((argc != 3 && argc != 4) || !ir_u64_parse(argv[2], strlen(argv[2]), &budget)) return 1;
	struct ir_runtime runtime = {0}; struct ir_elaborator elaborator = {0}; struct ir_compiler compiler = {0};
	struct ir_artifact input = {0}; struct forwarding *forwarding = NULL;
	struct ir_rule *rules = NULL; struct profile profile = {0}; int status = 1;
	if (!ir_runtime_init(&runtime) || !ir_elaborator_init(&elaborator, &runtime) ||
		!ir_compiler_init(&compiler, &elaborator.core, &runtime.scalars, 0, NULL) ||
		!ir_compiler_profile(&compiler, &runtime.checkpoints)) goto done;
	ir_artifact_init(&input, &runtime.pi);
	struct ir_diagnostic diagnostic = {0}; double loading = now();
	if (!ir_artifact_load(&input, argv[1], 0, NULL, &diagnostic)) {
		fprintf(stderr, "load: %s\n", diagnostic.message ? diagnostic.message : "failure"); goto done;
	}
	loading = now() - loading;
	struct ir_module *module = ir_artifact_root(&input); struct ir_checkpoint_view view;
	if (!module || module->count != 1 || !ir_checkpoint_view(&runtime.checkpoints, module->statements[0].term, &view)) goto done;
	profile.language = &runtime.language;
	profile.verifier = &runtime.verifier;
	profile.native = elaborator.core.native;
	size_t count = runtime.verifier.computation_count;
	forwarding = calloc(count, sizeof(*forwarding)); rules = calloc(count, sizeof(*rules));
	if (!forwarding || !rules) goto done;
	for (size_t i = 0; i < count; ++i) {
		forwarding[i] = (struct forwarding){runtime.verifier.computations[i], &profile};
		rules[i] = (struct ir_rule){forwarding[i].rule.owner, &forwarding[i], forward};
	}
	fprintf(stderr, "DIAGNOSTIC ONLY: unvalidated residual; no artifact or proof publication. Loaded in %.3fs; graph=%zu; prefix=%" PRIu64 "\n",
		loading, ir_graph_term_count(runtime.graph), view.prefix);
	/* Follow only the known native-program wrapper and compilation row lists.
	 * This is a descriptive view, not a search through term/proof bodies. */
	const struct ir_term *cursor = view.residual, *head, *fields[6];
	while (ir_spine(cursor, 5, &head, fields) && head == runtime.verifier.commit) cursor = fields[4];
	const char *stage = name_of(&runtime.language, cursor), *pending_name = NULL, *pending_work = NULL;
	size_t admitted = 0;
	if ((ir_spine(cursor, 5, &head, fields) && head == compiler.synth) ||
		(ir_spine(cursor, 6, &head, fields) && head == compiler.admit)) {
		pending_work = name_of(&runtime.language, fields[4]);
		const struct ir_term *queue = fields[1], *rows = fields[3], *entry[2], *statement[6];
		if (ir_spine(queue, 2, &head, entry) && head == compiler.entry &&
			ir_spine(entry[0], 6, &head, statement) && head == compiler.statement)
			pending_name = ir_label_view(statement[1], IR_LABEL_COMPILE);
		while (ir_spine(rows, 2, &head, entry) && head == compiler.entry) { ++admitted; rows = entry[1]; }
	}
	fprintf(stderr, "stage=%s pending=%s work=%s admitted_rows=%zu\n", stage,
		pending_name ? pending_name : "none", pending_work ? pending_work : "none", admitted);
	const struct ir_term *residual = view.residual; uint64_t steps = 0; int action = 1;
	double start = now(); measuring = 1;
	while (steps < budget && action == 1) {
		const struct ir_term *next = NULL;
		action = ir_compute_step(runtime.graph, rules, count, residual, IR_WEAK_HEAD, &next);
		if (action == 1) { residual = next; ++steps; }
		if (steps < 4 || !(steps % 1000)) fprintf(stderr, "step=%" PRIu64 " action=%d last=%s elapsed=%.3f graph=%zu\n",
			steps, action, profile.last_rewrite ? name_of(profile.language, profile.last_rewrite) : "none",
			now() - start, ir_graph_term_count(runtime.graph));
	}
	measuring = 0;
	/* Count the actual demanded native job list, never an inactive source
	 * alternative or certificate body. This is progress within one batch only. */
	uint64_t native_remaining = 0;
	int native_work_valid = profile.last_native != NULL;
	const struct ir_term *native_fields[3], *native_work = NULL, *native_certificate = NULL;
	if (native_work_valid && ir_spine(profile.last_native, 3, &head, native_fields)) native_work = native_fields[0];
	while (native_work && native_work != runtime.verifier.empty_work) {
		const struct ir_term *job[2];
		if (!ir_spine(native_work, 2, &head, job) || head != runtime.verifier.pending) { native_work_valid = 0; break; }
		if (!native_remaining) native_certificate = job[0];
		++native_remaining; native_work = job[1];
	}
	if (profile.last_native) fprintf(stderr, "native_work_valid=%d native_work_remaining=%" PRIu64 " current_certificate=%s\n",
		native_work_valid, native_remaining, native_certificate ? name_of(profile.language, native_certificate) : "none");
	printf("{\"scope\":\"unvalidated diagnostic only; no published evidence\",\"initial_stage\":\"%s\",\"pending_statement\":\"%s\",\"pending_work\":\"%s\",\"admitted_rows\":%zu,\"steps\":%" PRIu64 ",\"action\":%d,\"seconds\":%.6f,\"graph_terms\":%zu,\"owner_calls\":%" PRIu64 ",\"repeated_operands\":%" PRIu64 ",\"measures\":{",
		stage, pending_name ? pending_name : "", pending_work ? pending_work : "", admitted,
		steps, action, now() - start, ir_graph_term_count(runtime.graph), profile.calls, profile.repeated);
	measure_json("alpha_comparisons", alpha); printf(","); measure_json("substitution", substitute); printf(",");
	measure_json("proof_find", proof_find); printf(","); measure_json("pi_codomain", codomain);
	printf(","); measure_json("external_schema_requests", schemas);
	printf("},\"external_schema_repeated_exact_requests\":%" PRIu64 ",\"native_work_valid\":%s,\"native_work_remaining\":%" PRIu64 ",\"operations\":[",
		schema_repeated, native_work_valid ? "true" : "false", native_remaining);
	for (size_t i = 0; i < profile.count; ++i) {
		struct operation *operation = &profile.operations[i];
		printf("%s{\"name\":\"%s\",\"native\":\"%s\",\"arity\":%zu,\"calls\":%" PRIu64 ",\"seconds\":%.6f,\"outcomes\":[",
			i ? "," : "", name_of(profile.language, operation->head), operation->native ? name_of(profile.language, operation->native) : "none",
			operation->arity, operation->calls, operation->seconds);
		for (size_t j = 0; j < 6; ++j) printf("%s%" PRIu64, j ? "," : "", operation->outcomes[j]);
		printf("]}");
	}
	printf("]}\n"); status = 0;
	if (argc == 4) {
		/* Export descriptive terms only, never an admitted claim or checkpoint.
		 * This cannot be resumed as compilation without ordinary validation. */
		struct ir_module output; ir_module_init(&output, &runtime.pi);
		if (!ir_module_emit(&output, NULL, IR_DEFINITION, "residual", residual, NULL) ||
			(profile.last_failure && !ir_module_emit(&output, NULL, IR_DEFINITION, "failure", profile.last_failure, NULL)) ||
			!ir_artifact_save(argv[3], &output, &diagnostic)) status = 1;
		ir_module_destroy(&output);
	}
done:
	free(schema_requests.entries); free(profile.seen.entries); free(rules); free(forwarding);
	ir_artifact_destroy(&input); ir_elaborator_destroy(&elaborator); ir_runtime_destroy(&runtime); return status;
}
