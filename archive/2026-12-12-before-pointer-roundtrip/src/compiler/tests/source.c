#include "compile.h"
#include "elaboration_pi.h"
#include "elaboration_cbpv.h"
#include "hott_verify.h"
#include "memory.h"
#include "declaration.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

struct fixture {
	struct ir_graph *graph;
	struct ir_language language;
	struct ir_pi pi;
	struct ir_cbpv cbpv;
	struct ir_verifier verifier;
	struct ir_conversion conversion;
	struct ir_pi_verifier pi_rules;
	struct ir_cbpv_verifier cbpv_rules;
	struct ir_inferred inferred;
	struct ir_elaboration source;
	struct ir_scalars scalars;
	struct ir_compiler compiler;
	struct ir_checkpoints checkpoints;
	struct ir_elaboration_pi source_pi;
	struct ir_elaboration_cbpv source_cbpv;
	struct ir_rule rules[7];
};

static void init(struct fixture *f, int with_source)
{
	*f = (struct fixture){.graph = ir_graph_create()}; assert(f->graph);
	ir_language_init(&f->language, f->graph);
	assert(ir_declarations_init(&f->language));
	assert(ir_pi_init(&f->pi, &f->language) && ir_cbpv_init(&f->cbpv, &f->language));
	assert(ir_verifier_init(&f->verifier, &f->language));
	assert(ir_conversion_init(&f->conversion, &f->verifier, 2,
		(const struct ir_rule []){ir_pi_rule(&f->pi), ir_cbpv_rule(&f->cbpv)}));
	assert(ir_pi_verifier_init(&f->pi_rules, &f->verifier, &f->pi, &f->conversion));
	assert(ir_cbpv_verifier_init(&f->cbpv_rules, &f->verifier, &f->cbpv, &f->pi, &f->conversion));
	assert(ir_inferred_init(&f->inferred, &f->verifier));
	if (!with_source) return;
	assert(ir_elaboration_init(&f->source, &f->inferred, &f->conversion));
	assert(ir_elaboration_cbpv_init(&f->source_cbpv, &f->source, &f->cbpv_rules, &f->pi_rules));
	assert(ir_elaboration_pi_init(&f->source_pi, &f->source, &f->pi_rules, &f->cbpv_rules));
	f->rules[0] = ir_elaboration_rule(&f->source); f->rules[1] = ir_elaboration_pi_rule(&f->source_pi);
	f->rules[2] = ir_elaboration_cbpv_rule(&f->source_cbpv); f->rules[3] = ir_verifier_rule(&f->verifier);
	f->rules[4] = ir_pi_rule(&f->pi); f->rules[5] = ir_cbpv_rule(&f->cbpv); f->rules[6] = ir_conversion_rule(&f->conversion);
	assert(ir_scalars_init(&f->scalars, &f->language));
	assert(ir_compiler_init(&f->compiler, &f->source, &f->scalars, 7, f->rules));
	assert(ir_checkpoints_init(&f->checkpoints, &f->verifier, &f->scalars, f->compiler.policy, 1));
	assert(ir_compiler_profile(&f->compiler, &f->checkpoints));
}

static void destroy(struct fixture *f)
{
	ir_elaboration_destroy(&f->source); assert(ir_conversion_destroy(&f->conversion)); assert(ir_verifier_destroy(&f->verifier));
	ir_language_destroy(&f->language); ir_graph_destroy(f->graph);
}

static void read_source(struct ir_module *module, const char *text)
{
	struct ir_diagnostic diagnostic;
	assert(ir_module_read(module, text, strlen(text), 0, NULL, &diagnostic));
}

static size_t source_vocabulary_fault(size_t after)
{
	struct fixture f; init(&f, 1);
	struct ir_module module; ir_module_init(&module, &f.pi);
	read_source(&module, "prior:=@;");
	const struct ir_source_token *tokens = module.source.tokens;
	const struct ir_term *prior = ir_module_export(&module, "prior", 5);
	const char *program = "id:=\\A:@=>\\x:A=>x;";
	struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	struct ir_diagnostic d;
	int parsed = ir_module_read(&module, program, strlen(program), 0, NULL, &d);
	int failed = ir_memory_end(&memory);
	if (after == SIZE_MAX) assert(parsed && !failed);
	else {
		assert(!parsed && failed && d.message);
		assert(module.source.tokens == tokens && ir_module_export(&module, "prior", 5) == prior);
		assert(ir_module_read(&module, program, strlen(program), 0, NULL, &d));
	}
	assert(ir_module_source_check(&module, &d));
	ir_module_destroy(&module); destroy(&f); return memory.attempts;
}

static void compile(struct fixture *f, struct ir_module *input, struct ir_module *output, int valid)
{
	struct ir_diagnostic diagnostic;
	int result = ir_compile_module(&f->compiler, input, output, &diagnostic);
	if (result != valid) fprintf(stderr, "source compile expected %d, got %d: %s\n", valid, result, diagnostic.message ? diagnostic.message : "none");
	assert(result == valid);
	if (!valid) assert(diagnostic.message);
}

static struct ir_sequent admit(struct fixture *f, const struct ir_term *descriptor)
{
	const struct ir_term *certificate = ir_inferred_claim(&f->inferred, descriptor); assert(certificate);
	struct ir_verification *verification = ir_verification_start(&f->verifier, certificate); assert(verification);
	struct ir_sequent result;
	assert(ir_verification_advance(verification, UINT64_MAX) == IR_COMPUTE_DONE && ir_verification_result(verification, &result));
	ir_verification_destroy(verification); return result;
}

static void admit_module(struct fixture *f, const struct ir_module *module)
{
	assert(module->artifact);
	for (size_t i = 0; i < module->count; ++i) {
		const struct ir_statement *statement = &module->statements[i];
		const struct ir_term *obligation = ir_inferred_obligation(&f->inferred, statement);
		struct ir_verification *verification = ir_verification_start(&f->verifier, obligation);
		assert(verification && ir_verification_advance(verification, UINT64_MAX) == IR_COMPUTE_DONE);
		ir_verification_destroy(verification);
		struct ir_sequent sequent = admit(f, statement->term);
		const struct ir_term *classifier = statement->type ? statement->type : sequent.classifier;
		int associated = 0;
		for (size_t j = 0; j < module->count; ++j) {
			const struct ir_statement *assurance = &module->statements[j];
			if (assurance->kind == IR_ASSURANCE && assurance->term == statement->term && assurance->type == classifier) ++associated;
		}
		assert(associated == 1);
	}
}

static size_t expectations(const struct ir_module *module)
{
	size_t count = 0;
	for (size_t i = 0; i < module->count; ++i) count += module->statements[i].kind == IR_EXPECTATION;
	return count;
}

static char *save(const struct ir_module *module)
{
	FILE *file = tmpfile(); struct ir_diagnostic diagnostic;
	assert(file);
	int written = ir_module_write(file, module, &diagnostic);
	if (!written) fprintf(stderr, "source save: %s\n", diagnostic.message ? diagnostic.message : "none");
	assert(written);
	long size = ftell(file); assert(size > 0 && !fseek(file, 0, SEEK_SET));
	char *text = malloc((size_t)size + 1); assert(text && fread(text, 1, (size_t)size, file) == (size_t)size);
	text[size] = 0; assert(!fclose(file)); return text;
}

/* Test-only syntax and classifier owners are deliberately different. Their
 * local rule describes a callable constant selecting U0 from the U0 argument;
 * it is an extension probe, not an additional A Program type former. */
static int selected_premise(void *state, const struct ir_proof_rule *rule, const struct ir_term *const *arguments)
{
	for (size_t i = 0; i < rule->premise_count; ++i) if (arguments[i] == state) return 1;
	return 0;
}

static int depends_on(struct fixture *f, const struct ir_term *descriptor, const struct ir_term *certificate)
{
	const struct ir_term *proof, *found;
	assert(ir_inferred_view(&f->inferred, descriptor, &proof, NULL));
	int status = ir_proof_find(&f->verifier, proof, selected_premise, (void *)certificate, &found);
	assert(status >= 0); return status;
}

static const struct ir_term *infer_source(struct fixture *f, const struct ir_term *environment, const struct ir_term *term)
{
	const struct ir_term *request = ir_elaboration_request(&f->source, f->verifier.proof_empty_context, environment, term);
	struct ir_compute work;
	ir_compute_init(&work, f->graph, f->rules, 7, request, IR_WEAK_HEAD);
	assert(ir_compute_advance(&work, 1000000) == IR_COMPUTE_DONE);
	admit(f, work.term); return work.term;
}

static void test_source_binding_identity(void)
{
	struct fixture f; init(&f, 1);
	struct ir_module source; ir_module_init(&source, &f.pi);
	read_source(&source, "a:=\\x:#U0=>x;b:=\\y:#U0=>y;");
	const struct ir_term *a = ir_module_export(&source, "a", 1), *b = ir_module_export(&source, "b", 1);
	assert(a != b && ir_alpha_equal(a, b) == 1);
	const struct ir_term *first = infer_source(&f, f.source.empty, a), *first_proof, *second_proof;
	assert(ir_inferred_view(&f.inferred, first, &first_proof, NULL));
	const struct ir_term *environment = ir_elaboration_binding(&f.source, f.source.empty, a, first);
	const struct ir_term *second = infer_source(&f, environment, b);
	assert(ir_inferred_view(&f.inferred, second, &second_proof, NULL) && !depends_on(&f, second, first_proof));
	environment = ir_elaboration_binding(&f.source, environment, b, second);
	const struct ir_term *selected = infer_source(&f, environment, a);
	assert(depends_on(&f, selected, first_proof) && !depends_on(&f, selected, second_proof));
	selected = infer_source(&f, environment, b);
	assert(depends_on(&f, selected, second_proof) && !depends_on(&f, selected, first_proof));
	ir_module_destroy(&source); destroy(&f);
}

/* Follow the actual typed lambda/application spine in this fixture. Named
 * boundaries stop the walk before their implementations; code equality is
 * deliberately irrelevant to the selected construction. */
static const struct ir_term *selected_origin(struct fixture *f, const struct ir_term *descriptor)
{
	for (size_t steps = 0; steps < 32; ++steps) {
		const struct ir_term *origin, *operation, *head, *arguments[3];
		if (ir_inferred_binding_view(&f->inferred, descriptor, &origin, NULL)) return origin;
		assert(ir_inferred_derivation_view(&f->inferred, descriptor, &operation) == 1);
		while (ir_spine(operation, 1, &head, arguments) && head == f->conversion.proof_normalize) operation = arguments[0];
		if (ir_spine(operation, 3, &head, arguments) && head == f->pi_rules.lambda) descriptor = arguments[1];
		else if (ir_spine(operation, 2, &head, arguments) &&
			(head == f->pi_rules.application || head == f->verifier.proof_weaken || head == f->conversion.proof_convert)) descriptor = arguments[0];
		else if (ir_spine(operation, 1, &head, arguments) &&
			(head == f->cbpv_rules.force || head == f->cbpv_rules.thunk || head == f->cbpv_rules.extract || head == f->cbpv_rules.return_)) descriptor = arguments[0];
		else assert(0);
	}
	assert(0); return NULL;
}

static void test_retained_alpha_assurance(void)
{
	struct fixture f; init(&f, 1);
	struct ir_module source, native, output, again;
	ir_module_init(&source, &f.pi); ir_module_init(&native, &f.pi);
	ir_module_init(&output, &f.pi); ir_module_init(&again, &f.pi); native.artifact = 1;
	read_source(&source, "id:=\\x:#U0=>x;");
	const struct ir_term *inferred = infer_source(&f, f.source.empty, ir_module_export(&source, "id", 2));
	struct ir_sequent sequent = admit(&f, inferred);
	const struct ir_term *certificate, *domain, *tail, *actual = sequent.classifier;
	const struct ir_object *binder;
	assert(ir_inferred_view(&f.inferred, inferred, &certificate, NULL) && ir_pi_view(&f.pi, actual, &domain, &binder, &tail));
	const struct ir_object *other = ir_object_create(f.graph, IR_BINDER, NULL, NULL);
	sequent.classifier = ir_pi_type(&f.pi, domain, other, tail);
	assert(sequent.classifier && sequent.classifier != actual && ir_alpha_equal(sequent.classifier, actual) == 1);
	const struct ir_term *descriptor = ir_inferred_term(&f.inferred, certificate, &sequent);
	assert(descriptor && ir_module_emit(&native, NULL, IR_DEFINITION, "id", descriptor, NULL) &&
		ir_module_emit(&native, NULL, IR_ASSURANCE, NULL, descriptor, actual));
	char *before = save(&native);
	compile(&f, &native, &output, 1); assert(output.count == native.count);
	char *after = save(&output); assert(!strcmp(before, after)); free(after);
	compile(&f, &output, &again, 1); after = save(&again); assert(!strcmp(before, after)); free(after);
	struct ir_diagnostic diagnostic;
	const struct ir_term *task = ir_compile_request(&f.compiler, &native, &diagnostic); assert(task);
	struct ir_verification *verification = ir_verification_start(&f.verifier, task); assert(verification);
	struct ir_sequent publication;
	assert(ir_verification_advance(verification, UINT64_MAX) == IR_COMPUTE_DONE &&
		ir_verification_result(verification, &publication));
	ir_verification_destroy(verification);
	struct ir_memory_scope memory; ir_memory_begin(&memory, SIZE_MAX);
	assert(ir_compile_output(&f.compiler, &publication, &native.source, &output, &diagnostic));
	assert(!ir_memory_end(&memory)); size_t faults = memory.attempts;
	for (size_t i = 0; i < faults; ++i) {
		ir_memory_begin(&memory, i);
		assert(!ir_compile_output(&f.compiler, &publication, &native.source, &output, &diagnostic));
		assert(ir_memory_end(&memory)); after = save(&output); assert(!strcmp(before, after)); free(after);
		assert(ir_compile_output(&f.compiler, &publication, &native.source, &output, &diagnostic));
	}
	printf("source retained assurance: %zu publication allocation faults preserve exact rows and retry\n", faults);
	/* An assurance-shaped row supplies no authority to suppress checking. */
	native.statements[1].type = ir_universe(&f.pi, "0");
	compile(&f, &native, &output, 0); after = save(&output); assert(!strcmp(before, after));
	free(before); free(after);
	ir_module_destroy(&again); ir_module_destroy(&output); ir_module_destroy(&native); ir_module_destroy(&source); destroy(&f);
}

static void test_typed_derivation(void)
{
	struct fixture f; init(&f, 1);
	struct ir_module source; ir_module_init(&source, &f.pi);
	read_source(&source, "a:=\\x:#U0=>x;b:=\\y:#U0=>y;left:=\\x:#U0=>a x;right:=\\x:#U0=>b x;");
	const struct ir_term *a = ir_module_export(&source, "a", 1), *b = ir_module_export(&source, "b", 1);
	const struct ir_term *first_origin = ir_declaration(&f.language), *second_origin = ir_declaration(&f.language);
	const struct ir_term *first = ir_inferred_binding(&f.inferred, infer_source(&f, f.source.empty, a), first_origin);
	const struct ir_term *environment = ir_elaboration_binding(&f.source, f.source.empty, a, first);
	const struct ir_term *second = ir_inferred_binding(&f.inferred, infer_source(&f, environment, b), second_origin);
	environment = ir_elaboration_binding(&f.source, environment, b, second);
	const struct ir_term *left = infer_source(&f, environment, ir_module_export(&source, "left", 4));
	const struct ir_term *right = infer_source(&f, environment, ir_module_export(&source, "right", 5));
	assert(selected_origin(&f, left) == first_origin && selected_origin(&f, right) == second_origin);
	const struct ir_term *left_typed, *right_typed, *left_proof;
	assert(ir_inferred_derivation_view(&f.inferred, left, &left_typed) == 1 &&
		ir_inferred_derivation_view(&f.inferred, right, &right_typed) == 1 && left_typed != right_typed);
	struct ir_sequent proposed;
	assert(ir_inferred_view(&f.inferred, left, &left_proof, &proposed));
	const struct ir_term *mismatched = ir_inferred_detailed(&f.inferred, left_proof, &proposed,
		ir_inferred_derivation(&f.inferred, right_typed));
	const struct ir_term *unchanged = f.source.empty;
	assert(ir_inferred_derivation_view(&f.inferred, mismatched, &unchanged) == 0 && unchanged == f.source.empty);
	assert(ir_inferred_claim(&f.inferred, mismatched) == ir_inferred_claim(&f.inferred, left));
	struct ir_memory_scope memory; ir_memory_begin(&memory, SIZE_MAX);
	assert(ir_inferred_derivation_view(&f.inferred, left, &unchanged) == 1);
	assert(!ir_memory_end(&memory)); size_t faults = memory.attempts;
	for (size_t i = 0; i < faults; ++i) {
		unchanged = f.source.empty; ir_memory_begin(&memory, i);
		assert(ir_inferred_derivation_view(&f.inferred, left, &unchanged) == -1);
		assert(ir_memory_end(&memory) && unchanged == f.source.empty);
		assert(ir_inferred_derivation_view(&f.inferred, left, &unchanged) == 1 && unchanged == left_typed);
	}
	struct ir_sequent left_sequent = admit(&f, left), right_sequent = admit(&f, right);
	assert(ir_alpha_equal(left_sequent.subject, right_sequent.subject) == 1);
	struct ir_module native; ir_module_init(&native, &f.pi); native.artifact = 1;
	assert(ir_module_emit(&native, NULL, IR_DEFINITION, "first", first, NULL) &&
		ir_module_emit(&native, NULL, IR_DEFINITION, "second", second, NULL) &&
		ir_module_emit(&native, NULL, IR_DEFINITION, "left", left, NULL) &&
		ir_module_emit(&native, NULL, IR_DEFINITION, "right", right, NULL));
	char *text = save(&native);
	struct fixture receiver; init(&receiver, 0);
	struct ir_module loaded; ir_module_init(&loaded, &receiver.pi);
	struct ir_diagnostic diagnostic;
	assert(ir_module_read(&loaded, text, strlen(text), 0, NULL, &diagnostic)); free(text);
	for (size_t i = 0; i < loaded.count; ++i) admit(&receiver, loaded.statements[i].term);
	const struct ir_term *loaded_first, *loaded_second;
	assert(ir_inferred_binding_view(&receiver.inferred, ir_module_export(&loaded, "first", 5), &loaded_first, NULL) &&
		ir_inferred_binding_view(&receiver.inferred, ir_module_export(&loaded, "second", 6), &loaded_second, NULL));
	assert(loaded_first != loaded_second && selected_origin(&receiver, ir_module_export(&loaded, "left", 4)) == loaded_first &&
		selected_origin(&receiver, ir_module_export(&loaded, "right", 5)) == loaded_second);
	const struct ir_term *certificate; assert(ir_inferred_view(&f.inferred, left, &certificate, NULL));
	left_sequent.kind = IR_VALUE;
	const struct ir_term *forged = ir_inferred_detailed(&f.inferred, certificate, &left_sequent, first);
	struct ir_verification *check = ir_verification_start(&f.verifier, ir_inferred_claim(&f.inferred, forged)); assert(check);
	assert(ir_verification_advance(check, 1000000) == IR_COMPUTE_ERROR); ir_verification_destroy(check);
	ir_module_destroy(&loaded); destroy(&receiver); ir_module_destroy(&native); ir_module_destroy(&source); destroy(&f);
}

static const char probe_syntax_owner, probe_classifier_owner, probe_control_owner;
struct probe {
	struct fixture *fixture;
	struct ir_hott_verifier *hott;
	int action_calls;
	int fault;
	const struct ir_term *type, *type_formation;
	const struct ir_term *function, *classifier, *forged, *formation, *application, *pending, *waiting, *blocked;
};

static int probe_conclude(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	struct ir_sequent *result = &conclusion->sequent;
	(void)arguments;
	struct probe *probe = state;
	if (premises[0].kind != IR_CONTEXT) return 0;
	*result = (struct ir_sequent){IR_VALUE, premises[0].subject, probe->function, probe->classifier};
	(void)verifier; return 1;
}

static int probe_type_conclude(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)verifier; (void)arguments;
	struct probe *probe = state;
	if (premises[0].kind != IR_CONTEXT) return 0;
	conclusion->sequent = (struct ir_sequent){IR_VALUE_TYPE, premises[0].subject, probe->type, ir_universe(&probe->fixture->pi, "0")}; return 1;
}

static int probe_action(void *state, struct ir_elaboration *source, const struct ir_elaboration_input *input,
	const struct ir_term *operand, const struct ir_term *type, const struct ir_term *boundary, const struct ir_term **result)
{
	struct probe *probe = state;
	if (probe->fault == 3) return -2;
	if (input->term != probe->type) return 0;
	assert(type == operand && boundary == source->empty);
	const struct ir_term *certificate;
	assert(ir_inferred_view(source->inferred, operand, &certificate, NULL));
	++probe->action_calls;
	*result = ir_elaboration_prove(source, ir_proof(source->inferred->verifier, probe->hott->diagonal, 1, &certificate)); return *result ? 1 : -1;
}

static int probe_apply_conclude(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	struct ir_sequent *result = &conclusion->sequent;
	(void)verifier; (void)arguments;
	struct probe *probe = state;
	if (premises[0].kind != IR_VALUE || premises[0].subject != probe->function || premises[0].classifier != probe->classifier ||
		premises[1].kind != IR_VALUE_TYPE || premises[1].subject != ir_universe(&probe->fixture->pi, "0") ||
		premises[1].classifier != ir_universe(&probe->fixture->pi, "1") || !ir_same_context(&premises[0], &premises[1])) return 0;
	*result = premises[1]; result->kind = IR_VALUE; return 1;
}

static int probe_synthesize(void *state, struct ir_elaboration *source, const struct ir_elaboration_input *input, const struct ir_term **result)
{
	struct probe *probe = state;
	if (probe->fault == 1) return -2;
	const struct ir_term *context;
	struct ir_sequent sequent;
	if (!ir_inferred_view(source->inferred, input->context, &context, &sequent)) return -1;
	struct ir_verifier *verifier = source->inferred->verifier;
	if (input->term == probe->function) {
		*result = ir_elaboration_prove(source, ir_proof(verifier, probe->formation, 1, &context)); return 1;
	}
	if (input->term == probe->type) {
		*result = ir_elaboration_prove(source, ir_proof(verifier, probe->type_formation, 1, &context)); return *result ? 1 : -1;
	}
	if (input->term == probe->waiting) { *result = probe->blocked; return 1; }
	if (input->term == probe->forged) {
		const struct ir_term *u0 = ir_universe(&probe->fixture->pi, "0");
		const struct ir_term *proof = ir_proof(verifier, probe->fixture->pi_rules.universe, 2, (const struct ir_term *[]){context, u0});
		*result = ir_inferred_term(source->inferred, proof, &(struct ir_sequent){IR_VALUE_TYPE, sequent.subject, u0, u0}); return 1;
	}
	return 0;
}

static int probe_eliminate(void *state, struct ir_elaboration *source, const struct ir_elaboration_input *input,
	const struct ir_term *function, const struct ir_term **result)
{
	struct probe *probe = state;
	if (probe->fault == 2) return -2;
	*result = ir_elaboration_apply(source, probe->pending, 2, (const struct ir_term *[]){function,
		ir_elaboration_context(source, input->context, input->environment, input->term)}); return *result ? 1 : -1;
}

static int probe_adapt(void *state, struct ir_elaboration *source, const struct ir_term *operation,
	const struct ir_term *input, const struct ir_term **output)
{
	(void)source; (void)operation; (void)input; (void)output;
	return ((struct probe *)state)->fault == 4 ? -2 : 0;
}

static int probe_reduce(void *state, struct ir_graph *graph, const struct ir_term *term, struct ir_reduction *result)
{
	(void)graph;
	struct probe *probe = state;
	struct ir_elaboration *source = &probe->fixture->source;
	const struct ir_term *head, *arguments[2], *function, *argument;
	if (term == probe->blocked) return 3;
	if (!ir_spine(term, 2, &head, arguments) || head != probe->pending) return 0;
	if (!ir_inferred_view(source->inferred, arguments[1], &argument, NULL)) { result->argument = 1; return 2; }
	if (!ir_inferred_view(source->inferred, arguments[0], &function, NULL)) return -1;
	result->term = ir_elaboration_prove(source, ir_proof(source->inferred->verifier, probe->application, 2,
		(const struct ir_term *[]){function, argument})); return result->term ? 1 : -1;
}

static void test_local_owner(void)
{
	struct fixture fixture; init(&fixture, 1); struct fixture *f = &fixture;
	struct probe probe = {.fixture = f};
	struct ir_hott hott;
	struct ir_hott_verifier hott_rules;
	assert(ir_hott_init(&hott, &f->language));
	assert(ir_hott_verifier_init(&hott_rules, &f->verifier, &hott, &f->pi, &f->cbpv_rules, &f->conversion));
	probe.hott = &hott_rules;
	probe.type = ir_elaboration_intrinsic(&f->source, "probe_type_v1", &probe_classifier_owner);
	probe.type_formation = ir_verifier_register(&f->verifier, "proof_probe_type_v1", &probe_classifier_owner, 1, 1, &probe, probe_type_conclude);
	assert(probe.type && probe.type_formation);
	probe.function = ir_elaboration_intrinsic(&f->source, "probe_function_v1", &probe_syntax_owner);
	probe.forged = ir_elaboration_intrinsic(&f->source, "probe_forged_v1", &probe_syntax_owner);
	probe.classifier = ir_elaboration_intrinsic(&f->source, "probe_classifier_v1", &probe_classifier_owner);
	probe.pending = ir_elaboration_intrinsic(&f->source, "probe_pending_v1", &probe_control_owner);
	probe.waiting = ir_elaboration_intrinsic(&f->source, "probe_waiting_v1", &probe_syntax_owner);
	probe.blocked = ir_elaboration_intrinsic(&f->source, "probe_blocked_v1", &probe_control_owner);
	probe.formation = ir_verifier_register(&f->verifier, "proof_probe_function_v1", &probe_syntax_owner, 1, 1, &probe, probe_conclude);
	probe.application = ir_verifier_register(&f->verifier, "proof_probe_application_v1", &probe_classifier_owner, 2, 2, &probe, probe_apply_conclude);
	assert(probe.function && probe.forged && probe.classifier && probe.pending && probe.waiting && probe.blocked && probe.formation && probe.application);
	assert(ir_elaboration_owner(&f->source, (struct ir_elaboration_owner){.owner = &probe_syntax_owner, .state = &probe, .synthesize = probe_synthesize}));
	assert(ir_elaboration_owner(&f->source, (struct ir_elaboration_owner){.owner = &probe_classifier_owner, .state = &probe, .synthesize = probe_synthesize, .apply = probe_eliminate, .action = probe_action, .adapt = probe_adapt}));
	struct ir_rule rules[8]; memcpy(rules, f->rules, sizeof(f->rules)); rules[7] = (struct ir_rule){&probe_control_owner, &probe, probe_reduce};
	assert(ir_verifier_compute(&f->verifier, rules[7]));
	const struct ir_term *context = ir_elaboration_prove(&f->source, f->verifier.proof_empty_context);
	const struct ir_term *operand = ir_elaboration_context(&f->source, context, f->source.empty, probe.type);
	struct ir_compute action;
	ir_compute_init(&action, f->graph, rules, 8, ir_elaboration_action(&f->source, context, f->source.empty, operand, f->source.empty), IR_WEAK_HEAD);
	assert(ir_compute_advance(&action, 1000) == IR_COMPUTE_DONE && probe.action_calls == 1);
	struct ir_sequent acted = admit(f, action.term);
	assert(acted.kind == IR_LOCAL && acted.subject == ir_hott_act(&hott, probe.type));
	struct ir_module input, output; ir_module_init(&input, &f->pi); ir_module_init(&output, &f->pi);
	struct ir_diagnostic diagnostic;
	read_source(&input, "main := #probe_function_v1 @; main :: #U1;");
	assert(ir_compile_module(&f->compiler, &input, &output, &diagnostic));
	struct ir_sequent result = admit(f, ir_module_export(&output, "main", 4));
	assert(result.kind == IR_VALUE && result.subject == ir_universe(&f->pi, "0"));
	const struct ir_term *prior = ir_module_export(&output, "main", 4);
	const char *forged_programs[] = {
		"main := #probe_forged_v1;",
		"main := #RETURN #probe_forged_v1;",
		"main := #THUNK (#RETURN #probe_forged_v1);",
		"main := \\x:#probe_forged_v1 => x;"
	};
	for (size_t i = 0; i < sizeof(forged_programs)/sizeof(*forged_programs); ++i) {
		read_source(&input, forged_programs[i]);
		assert(!ir_compile_module(&f->compiler, &input, &output, &diagnostic));
		assert(diagnostic.message && !strcmp(diagnostic.message, "source compilation/check rejected"));
		assert(ir_module_export(&output, "main", 4) == prior);
	}
	char *before = save(&output);
	read_source(&input, "main := #probe_waiting_v1; main :: #U1;");
	assert(!ir_compile_module(&f->compiler, &input, &output, &diagnostic));
	char *after = save(&output);
	assert(!strcmp(before, after)); free(before); free(after);
	read_source(&input, "main := #probe_function_v1 #U1;");
	assert(!ir_compile_module(&f->compiler, &input, &output, &diagnostic));
	const struct ir_term *proof = ir_proof(&f->verifier, probe.formation, 1, &f->verifier.proof_empty_context);
	const struct ir_term *function = ir_inferred_term(&f->inferred, proof,
		&(struct ir_sequent){IR_VALUE, f->verifier.empty_context, probe.function, probe.classifier});
	proof = ir_proof(&f->verifier, probe.type_formation, 1, &f->verifier.proof_empty_context);
	const struct ir_term *type = ir_inferred_term(&f->inferred, proof,
		&(struct ir_sequent){IR_VALUE_TYPE, f->verifier.empty_context, probe.type, ir_universe(&f->pi, "0")});
	const struct ir_term *requests[] = {
		ir_elaboration_request(&f->source, f->verifier.proof_empty_context, f->source.empty, probe.function),
		ir_elaboration_apply(&f->source, f->source.callee, 4, (const struct ir_term *[]){context, f->source.empty, ir_universe(&f->pi, "0"), function}),
		ir_elaboration_apply(&f->source, f->source.action_ready, 5, (const struct ir_term *[]){context, f->source.empty, type, f->source.empty, type}),
		ir_elaboration_apply(&f->source, f->source.as_type, 1, &function)
	};
	for (int i = 0; i < 4; ++i) {
		probe.fault = i + 1;
		struct ir_compute work; ir_compute_init(&work, f->graph, rules, 8, requests[i], IR_WEAK_HEAD);
		assert(ir_compute_advance(&work, 1000) == IR_COMPUTE_FAULT);
	}
	ir_module_destroy(&input); ir_module_destroy(&output); ir_hott_destroy(&hott); destroy(f);
}

static const char generated_key_owner;

static int key_encode(void *state, const struct ir_object *object, char **output)
{
	(void)state;
	if (!object->payload || (strcmp(object->payload, "v1") && strcmp(object->payload, "v2"))) return 0;
	*output = ir_malloc(3); if (!*output) return 0;
	memcpy(*output, object->payload, 3); return 1;
}

static int key_decode(void *state, struct ir_graph *graph, const char *literal, size_t length, const void **output)
{
	(void)state;
	if (length != 2 || literal[0] != 'v' || (literal[1] != '1' && literal[1] != '2')) return 0;
	char *stored = ir_graph_allocate(graph, 3); if (!stored) return 0;
	memcpy(stored, literal, 2); stored[2] = 0; *output = stored; return 1;
}

static void key_codec(struct fixture *f)
{
	assert(ir_language_codec(&f->language, (struct ir_codec){"source_key_v1", &generated_key_owner, IR_BINDER, NULL, key_encode, key_decode}));
}

static void test_owned_source_resume(void)
{
	struct fixture f; init(&f, 1); key_codec(&f);
	struct ir_module input, output, workspace;
	ir_module_init(&input, &f.pi); ir_module_init(&output, &f.pi); ir_module_init(&workspace, &f.pi); workspace.artifact = 1;
	const struct ir_object *key = ir_object_create(f.graph, IR_BINDER, &generated_key_owner, "v1");
	const struct ir_term *term = ir_typed_lambda(&f.pi, ir_universe(&f.pi, "1"), key, ir_reference(f.graph, key));
	assert(ir_module_emit(&input, NULL, IR_DEFINITION, "main", term, NULL));
	assert(ir_compile_module(&f.compiler, &input, &output, NULL));
	char *whole = save(&output);
	const struct ir_term *certificate = ir_compile_request(&f.compiler, &input, NULL);
	const struct ir_term *initial = ir_checkpoint_new(&f.checkpoints, certificate); assert(initial);
	struct ir_resume *resume = ir_resume_start(&f.checkpoints, initial); assert(resume);
	assert(ir_resume_advance(resume, 10000, 17) == IR_RESUME_PENDING);
	assert(!ir_elaboration_owner(&f.source, (struct ir_elaboration_owner){.owner = &generated_key_owner, .synthesize = probe_synthesize}));
	const struct ir_term *saved = ir_resume_snapshot(resume); assert(saved);
	assert(ir_module_emit(&workspace, NULL, IR_DEFINITION, "compilation", saved, NULL));
	char *text = save(&workspace);
	assert(strstr(text, "source_key_v1") && strstr(text, "fresh_object_v1"));
	ir_resume_destroy(resume);
	ir_module_destroy(&workspace); ir_module_destroy(&output); ir_module_destroy(&input); destroy(&f);

	/* Both the input and generated key payloads decode into separate storage.
	 * Replay uses codec meaning only for the declared creation event; original
	 * and generated identities must remain distinct. */
	init(&f, 1); key_codec(&f); ir_module_init(&workspace, &f.pi); ir_module_init(&output, &f.pi);
	char *bad = ir_malloc(strlen(text) + 1); assert(bad); strcpy(bad, text);
	char *payload = strstr(bad, "#source_key_v1 v1;"); assert(payload);
	payload[strlen("#source_key_v1 v")] = '2';
	assert(ir_module_read(&workspace, bad, strlen(bad), 0, NULL, NULL)); free(bad);
	resume = ir_resume_start(&f.checkpoints, ir_module_export(&workspace, "compilation", 11)); assert(resume);
	assert(ir_resume_advance(resume, 10000, 10000) == IR_RESUME_REJECTED && !ir_resume_result(resume, NULL));
	ir_resume_destroy(resume);
	assert(ir_module_read(&workspace, text, strlen(text), 0, NULL, NULL)); free(text);
	saved = ir_module_export(&workspace, "compilation", 11); assert(saved);
	resume = ir_resume_start(&f.checkpoints, saved); assert(resume);
	assert(ir_resume_advance(resume, 10000, 10000) == IR_RESUME_SUCCEEDED);
	struct ir_sequent sequent; assert(ir_resume_result(resume, &sequent));
	assert(ir_compile_output(&f.compiler, &sequent, NULL, &output, NULL));
	char *split = save(&output); assert(!strcmp(whole, split)); free(whole); free(split);
	admit_module(&f, &output); ir_resume_destroy(resume);
	ir_module_destroy(&workspace); ir_module_destroy(&output); destroy(&f);
}

int main(int argc, char **argv)
{
	test_source_binding_identity();
	test_typed_derivation();
	test_retained_alpha_assurance();
	assert(argc == 4);
	size_t vocabulary_faults = source_vocabulary_fault(SIZE_MAX);
	for (size_t i = 0; i < vocabulary_faults; ++i) source_vocabulary_fault(i);
	struct fixture f; init(&f, 1);
	struct ir_module input, output, provider, consumer;
	ir_module_init(&input, &f.pi); ir_module_init(&output, &f.pi);
	ir_module_init(&provider, &f.pi); ir_module_init(&consumer, &f.pi);
	struct ir_diagnostic diagnostic;
	for (int i = 1; i < argc; ++i) {
		assert(ir_module_load(&input, argv[i], 0, NULL, &diagnostic));
		compile(&f, &input, &output, 1);
		assert(expectations(&output) == expectations(&input));
		admit_module(&f, &output);
		struct ir_sequent main = admit(&f, ir_module_export(&output, "main", 4));
		assert(main.kind == IR_COMPUTATION && main.context == f.verifier.empty_context);
	}
	char *saved = save(&output);
	read_source(&input, "main := (\\A:#U1 => A) @; main :: #U1;");
	compile(&f, &input, &output, 1);
	struct ir_sequent main = admit(&f, ir_module_export(&output, "main", 4));
	struct ir_compute work;
	struct ir_rule runtime[] = {ir_pi_rule(&f.pi), ir_cbpv_rule(&f.cbpv)};
	ir_compute_init(&work, f.graph, runtime, 2, main.subject, IR_NORMAL_FORM);
	assert(ir_compute_advance(&work, 20) == IR_COMPUTE_DONE);
	const struct ir_term *parts[1];
	assert(ir_cbpv_view(&f.cbpv, IR_CBPV_RETURN, work.term, parts) && parts[0] == ir_universe(&f.pi, "0"));
	const struct ir_term *prior = ir_module_export(&output, "main", 4);
	const char *invalid[] = {
		"main := @; main :: @;", "main := @ @;", "main := (\\A:@ => A) @;",
		"main := \\x:@ => x; main :: @;",
		"main := \\u:(#U (#F #UNSPECIFIED #empty_effects @)) => #EXTRACT (#FORCE u);"
	};
	for (size_t i = 0; i < sizeof(invalid)/sizeof(*invalid); ++i) {
		read_source(&input, invalid[i]); compile(&f, &input, &output, 0);
		assert(ir_module_export(&output, "main", 4) == prior);
	}
	read_source(&input, "main := \\u:(#U (#F #TOTAL #empty_effects @)) => #EXTRACT (#FORCE u);");
	compile(&f, &input, &output, 1);
	read_source(&input, "Id := \\A:@ => A; f := \\F:(@->@) => Id; main := Id; alias := Id;");
	compile(&f, &input, &output, 1);
	assert(admit(&f, ir_module_export(&output, "main", 4)).subject == admit(&f, ir_module_export(&output, "alias", 5)).subject);
	read_source(&provider, "good := \\A:@ => A; bad := @; bad :: @;");
	const struct ir_module *imports[] = {&provider}; const char *source = "#import good; main := good;";
	assert(ir_module_read(&consumer, source, strlen(source), 1, imports, &diagnostic));
	compile(&f, &consumer, &output, 0);
	read_source(&provider, "good := \\A:@ => A;");
	assert(ir_module_read(&consumer, source, strlen(source), 1, imports, &diagnostic));
	compile(&f, &consumer, &output, 1);
	assert(output.statements[0].kind == IR_REQUIRED && !expectations(&output));
	admit_module(&f, &output);
	test_local_owner();
	test_owned_source_resume();
	ir_module_destroy(&input); ir_module_destroy(&output); ir_module_destroy(&provider); ir_module_destroy(&consumer); destroy(&f);

	/* Native admission needs no source-adapter registration or source inputs. */
	init(&f, 0); ir_module_init(&input, &f.pi);
	assert(ir_module_read(&input, saved, strlen(saved), 0, NULL, &diagnostic));
	admit_module(&f, &input);
	char *resaved = save(&input); assert(!strcmp(saved, resaved)); free(saved); free(resaved);
	ir_module_destroy(&input); destroy(&f);
	puts("source: existing universe/function/dependent seeds, independent ::, CBPV boundaries, shared expectation/assurance evidence, imports and source-free native admission passed");
	return 0;
}
