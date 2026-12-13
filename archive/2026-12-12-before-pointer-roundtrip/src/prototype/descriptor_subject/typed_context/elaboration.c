#include "elaboration.h"
#include "stage_symbols.h"
#include "store.h"
#include "memory.h"

#include <stdlib.h>


const struct ir_term *ir_elaboration_apply(struct ir_elaboration *source, const struct ir_term *operation,
	size_t count, const struct ir_term *const *arguments)
{
	for (size_t i = 0; operation && i < count; ++i)
		operation = ir_application(source->inferred->verifier->language->graph, operation, arguments[i]);
	return operation;
}

const struct ir_term *ir_elaboration_intrinsic(struct ir_elaboration *source, const char *name, const void *owner)
{
	return ir_language_intrinsic(source->inferred->verifier->language, name, owner);
}

int ir_elaboration_init(struct ir_elaboration *source, struct ir_inferred *inferred, struct ir_conversion *conversion)
{
	*source = (struct ir_elaboration){.inferred = inferred, .conversion = conversion};
	if (!conversion || conversion->verifier != inferred->verifier) return 0;
	source->infer = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_INFER);
	source->context = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_CONTEXT);
	source->direct = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_DIRECT);
	source->prove = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_CERTIFICATE);
	source->finish = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_FINISH);
	source->native = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_NATIVE_RULE);
	source->rule_result = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_RULE_RESULT);
	source->normalized = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_NORMALIZED);
	source->attempt = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_ATTEMPT);
	source->empty = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_EMPTY);
	source->binding = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_BINDING);
	source->application = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_APPLICATION);
	source->callee = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_CALLEE);
	source->action = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_ACTION);
	source->action_ready = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_ACTION_READY);
	source->result_hint = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_RESULT_HINT);
	source->result_known = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_RESULT_KNOWN);
	source->result_callee = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_RESULT_CALLEE);
	source->check = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_CHECK);
	source->definition_check = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_DEFINITION_CHECK);
	return source->infer && source->context && source->direct && source->prove && source->finish && source->native && source->rule_result && source->normalized && source->empty && source->binding && source->attempt && source->application && source->callee && source->action && source->action_ready && source->result_hint && source->result_known && source->result_callee && source->check && source->definition_check;
}

void ir_elaboration_destroy(struct ir_elaboration *source) { free(source->owners); *source = (struct ir_elaboration){0}; }

int ir_elaboration_owner(struct ir_elaboration *source, struct ir_elaboration_owner owner)
{
	if (source->inferred->verifier->active) return 0;
	if ((owner.check_first && !owner.check) ||
		(!owner.owner && (owner.synthesize || owner.apply || owner.adapt || owner.hint || owner.hint_apply || owner.check || owner.check_first)) ||
		(!owner.synthesize && !owner.apply && !owner.adapt && !owner.action && !owner.application_action && !owner.hint && !owner.hint_apply && !owner.check)) return 0;
	for (size_t i = 0; i < source->owner_count; ++i) if (source->owners[i].owner == owner.owner) return 0;
	if (!ir_reserve((void **)&source->owners, &source->owner_capacity, source->owner_count + 1, sizeof(*source->owners))) return 0;
	source->owners[source->owner_count++] = owner; return 1;
}

static const struct ir_elaboration_owner *owner_for(struct ir_elaboration *source, const struct ir_term *term)
{
	while (term->kind == IR_APPLICATION) term = term->as.application.function;
	if (term->kind == IR_REFERENCE)
		for (size_t i = 0; i < source->owner_count; ++i)
			if (source->owners[i].owner == term->as.reference->owner) return &source->owners[i];
	return NULL;
}

int ir_elaboration_check_first(struct ir_elaboration *source, const struct ir_term *term)
{
	for (;;) {
		const struct ir_elaboration_owner *owner = owner_for(source, term);
		if (!owner || !owner->check_first) return 0;
		const struct ir_term *child = NULL;
		int status = owner->check_first(owner->state, source, term, &child);
		if (status != 2) return status;
		if (!child || child == term) return -1;
		term = child;
	}
}

const struct ir_term *ir_elaboration_result_hint(struct ir_elaboration *source,
	const struct ir_term *context, const struct ir_term *environment, const struct ir_term *term)
{
	return ir_elaboration_apply(source, source->result_hint, 3,
		(const struct ir_term *[]){context, environment, term});
}

const struct ir_term *ir_elaboration_check(struct ir_elaboration *source,
	const struct ir_term *context, const struct ir_term *environment,
	const struct ir_term *term, const struct ir_term *expected)
{
	return ir_elaboration_apply(source, source->check, 4,
		(const struct ir_term *[]){context, environment, term, expected});
}

static const struct ir_term *checked_candidate(struct ir_elaboration *source,
	const struct ir_term *candidate, const struct ir_term *expected, enum ir_judgement kind)
{
	const struct ir_term *adapt = kind == IR_VALUE_TYPE ? source->as_value : source->as_computation;
	candidate = candidate ? ir_elaboration_apply(source, adapt, 1, &candidate) : NULL;
	return candidate ? ir_elaboration_native(source, source->conversion->proof_convert, 2,
		(const struct ir_term *[]){candidate, expected}) : NULL;
}

static int check_reduce(struct ir_elaboration *source, const struct ir_term *term, struct ir_reduction *out)
{
	const struct ir_term *head, *a[4];
	if (!ir_spine(term, 4, &head, a) || head != source->check) return 0;
	struct ir_sequent context, expected;
	if (!ir_inferred_view(source->inferred, a[0], NULL, &context)) { out->argument = 0; return 2; }
	if (!ir_inferred_view(source->inferred, a[3], NULL, &expected)) { out->argument = 3; return 2; }
	if (context.kind != IR_CONTEXT || ir_alpha_equal(context.subject, expected.context) != 1 ||
		(expected.kind != IR_VALUE_TYPE && expected.kind != IR_COMPUTATION_TYPE)) return -1;
	const struct ir_term *adapt = expected.kind == IR_VALUE_TYPE ? source->as_value : source->as_computation;
	const struct ir_elaboration_owner *owner = owner_for(source, a[2]);
	const struct ir_term *candidate = NULL;
	int status = owner && owner->check ? owner->check(owner->state, source,
		&(struct ir_elaboration_input){a[0], a[1], a[2]}, a[3], &candidate) : 0;
	if (status < 0) return status;
	if (status) {
		candidate = checked_candidate(source, candidate, a[3], expected.kind);
		if (!candidate) return -2;
		if (status == 3) { out->term = candidate; return 1; }
	}
	const struct ir_term *actual = ir_elaboration_context(source, a[0], a[1], a[2]);
	actual = actual ? ir_elaboration_apply(source, adapt, 1, &actual) : NULL;
	const struct ir_term *primary = actual ? ir_elaboration_native(source, source->conversion->proof_convert, 2,
		(const struct ir_term *[]){actual, a[3]}) : NULL;
	out->term = status ? (primary ? ir_elaboration_apply(source, source->attempt, 2,
		(const struct ir_term *[]){status == 2 ? candidate : primary, status == 2 ? primary : candidate}) : NULL) : primary;
	return out->term ? 1 : -2;
}

static int result_hint_reduce(struct ir_elaboration *source, const struct ir_term *term, struct ir_reduction *out)
{
	const struct ir_term *head, *a[4];
	struct ir_sequent checked;
	if (ir_spine(term, 3, &head, a) && head == source->result_hint) {
		struct ir_elaboration_input input = {a[0], a[1], a[2]};
		const struct ir_elaboration_owner *owner = owner_for(source, a[2]);
		const struct ir_term *fallback = NULL;
		int status = owner && owner->hint ? owner->hint(owner->state, source, &input, &fallback) : 0;
		if (status < 0) return status;
		int principal = status == 2;
		if (status && !fallback) return -2;
		if (!status && a[2]->kind == IR_APPLICATION) {
			const struct ir_term *callee = ir_elaboration_result_hint(source, a[0], a[1], a[2]->as.application.function);
			fallback = callee ? ir_elaboration_apply(source, source->result_callee, 4,
				(const struct ir_term *[]){a[0], a[1], a[2]->as.application.argument, callee}) : NULL;
			if (!fallback) return -2;
			principal = 1;
		}
		const struct ir_term *actual = ir_elaboration_context(source, a[0], a[1], a[2]);
		actual = actual ? ir_elaboration_apply(source, source->as_computation, 1, &actual) : NULL;
		actual = actual ? ir_elaboration_apply(source, source->result_known, 3,
			(const struct ir_term *[]){a[0], a[1], actual}) : NULL;
		out->term = actual && fallback ? ir_elaboration_apply(source, source->attempt, 2,
			(const struct ir_term *[]){principal ? fallback : actual, principal ? actual : fallback}) : actual;
		return out->term ? 1 : -2;
	}
	if (ir_spine(term, 3, &head, a) && head == source->result_known) {
		if (!ir_inferred_view(source->inferred, a[2], NULL, &checked)) { out->argument = 2; return 2; }
		if (checked.kind != IR_COMPUTATION) return -1;
		const struct ir_term *type = ir_elaboration_context(source, a[0], a[1], checked.classifier);
		out->term = type ? ir_elaboration_apply(source, source->as_type, 1, &type) : NULL;
		return out->term ? 1 : -2;
	}
	if (ir_spine(term, 4, &head, a) && head == source->result_callee) {
		if (!ir_inferred_view(source->inferred, a[3], NULL, &checked)) { out->argument = 3; return 2; }
		if (checked.kind != IR_COMPUTATION_TYPE) return -1;
		const struct ir_elaboration_owner *owner = owner_for(source, checked.subject);
		if (!owner || !owner->hint_apply) return -1;
		int result = owner->hint_apply(owner->state, source,
			&(struct ir_elaboration_input){a[0], a[1], a[2]}, a[3], &out->term);
		return result == 1 && !out->term ? -2 : result ? result : -1;
	}
	return 0;
}

int ir_elaboration_adapt(struct ir_elaboration *source, const struct ir_term *operation, const struct ir_term *descriptor, const struct ir_term **output)
{
	struct ir_sequent sequent;
	if (!ir_inferred_view(source->inferred, descriptor, NULL, &sequent)) return -1;
	const struct ir_elaboration_owner *owner = owner_for(source, sequent.classifier);
	return owner && owner->adapt ? owner->adapt(owner->state, source, operation, descriptor, output) : -1;
}

const struct ir_term *ir_elaboration_request(struct ir_elaboration *source, const struct ir_term *context_certificate,
	const struct ir_term *environment, const struct ir_term *term)
{
	return ir_elaboration_apply(source, source->infer, 3, (const struct ir_term *[]){context_certificate, environment, term});
}

const struct ir_term *ir_elaboration_context(struct ir_elaboration *source, const struct ir_term *context,
	const struct ir_term *environment, const struct ir_term *term)
{
	return ir_elaboration_apply(source, source->context, 3, (const struct ir_term *[]){context, environment, term});
}

const struct ir_term *ir_elaboration_prove(struct ir_elaboration *source, const struct ir_term *certificate)
{
	certificate = ir_proof(source->inferred->verifier, source->conversion->proof_normalize, 1, &certificate);
	return ir_elaboration_prove_exact(source, certificate);
}

const struct ir_term *ir_elaboration_prove_exact(struct ir_elaboration *source, const struct ir_term *certificate)
{
	return certificate ? ir_elaboration_apply(source, source->prove, 1, &certificate) : NULL;
}

const struct ir_term *ir_elaboration_normalized_context(struct ir_elaboration *source, const struct ir_term *context,
	const struct ir_term *environment, const struct ir_term *description)
{
	/* Expose source computation before typing. Typed descriptors embedded in
	 * imported source remain intact; owners normalize their checked results. */
	const struct ir_term *task = ir_conversion_head_request(source->conversion, description);
	return task ? ir_elaboration_apply(source, source->normalized, 3,
		(const struct ir_term *[]){context, environment, task}) : NULL;
}

const struct ir_term *ir_elaboration_binding(struct ir_elaboration *source, const struct ir_term *environment,
	const struct ir_term *term, const struct ir_term *inferred)
{
	return ir_elaboration_apply(source, source->binding, 3, (const struct ir_term *[]){environment, term, inferred});
}

static const struct ir_proof_rule *native_rule(const struct ir_elaboration *source, const struct ir_term *operation)
{
	const struct ir_verifier *verifier = source->inferred->verifier;
	for (size_t i = 0; i < verifier->rule_count; ++i)
		if (verifier->rules[i].operation == operation && verifier->rules[i].kind == IR_PROOF_RULE)
			return &verifier->rules[i];
	return NULL;
}

const struct ir_term *ir_elaboration_native(struct ir_elaboration *source, const struct ir_term *operation,
	size_t count, const struct ir_term *const *arguments)
{
	const struct ir_proof_rule *rule = native_rule(source, operation);
	if (!rule || rule->arity != count || (count && !arguments)) return NULL;
	const struct ir_term *term = ir_application(source->inferred->verifier->language->graph, source->native, operation);
	return term ? ir_elaboration_apply(source, term, count, arguments) : NULL;
}

static int native_step(struct ir_elaboration *source, const struct ir_term *term, struct ir_reduction *out)
{
	const struct ir_term *head = term, *operation = NULL;
	size_t count = 0;
	while (head->kind == IR_APPLICATION) { operation = head->as.application.argument; head = head->as.application.function; ++count; }
	if (head != source->native) return 0;
	const struct ir_proof_rule *rule = native_rule(source, operation);
	if (!rule || !count || rule->arity != count - 1) return -1;
	if (count > SIZE_MAX/sizeof(const struct ir_term *)) { ir_memory_fail(); return -2; }
	const struct ir_term **arguments = ir_malloc(count*sizeof(*arguments));
	if (!arguments) return -2;
	struct ir_sequent *premises = rule->premise_count ? ir_calloc(rule->premise_count, sizeof(*premises)) : NULL;
	if (rule->premise_count && !premises) { free(arguments); return -2; }
	if (!ir_spine(term, count, &head, arguments)) { free(premises); free(arguments); return -1; }
	for (size_t i = 0; i < rule->premise_count; ++i) {
		if (!ir_inferred_view(source->inferred, arguments[i + 1], NULL, &premises[i])) {
			out->argument = i + 1; free(premises); free(arguments); return 2;
		}
	}
	uint64_t code, calls;
	ir_elaboration_code_inputs(source, rule, &code, &calls);
	const struct ir_term *selected[64];
	for (size_t i = 0; i < rule->premise_count && i < 64; ++i)
		if (code & (UINT64_C(1) << i)) selected[i] = arguments[i + 1];
	for (size_t i = 0; i < rule->arity; ++i) {
		const struct ir_term *argument = arguments[i + 1];
		if (i < rule->premise_count) {
			argument = ir_inferred_claim(source->inferred, argument);
			if (!argument) { free(premises); free(arguments); return -2; }
		}
		arguments[i] = argument;
	}
	const struct ir_term *certificate = ir_proof(source->inferred->verifier, operation, rule->arity, arguments);
	for (size_t i = 0; i < rule->premise_count && i < 64; ++i)
		if (code & (UINT64_C(1) << i)) arguments[i] = selected[i];
	const struct ir_term *operation_data = ir_proof(source->inferred->verifier, operation, rule->arity, arguments);
	if (!certificate || !operation_data || !ir_spine(certificate, rule->arity, &head, arguments)) {
		free(premises); free(arguments); return -2;
	}
	int exportable = certificate ? ir_verifier_exportable(source->inferred->verifier, certificate) : -1;
	struct ir_conclusion conclusion = {0};
	/* This is conditional planning data. Exact claimed premises stay in the
	 * proof; publication must independently check the complete certificate. */
	int status = exportable == 1 ? rule->conclude(rule->state, source->inferred->verifier,
		arguments, premises, &conclusion) : exportable < 0 ? -1 : 0;
	free(premises); free(arguments);
	if (status <= 0) return status < 0 ? -2 : -1;
	if (status == 1 && (conclusion.sequent.kind < IR_CONTEXT || conclusion.sequent.kind >= IR_DATA)) return -1;
	const struct ir_term *result = status == 1 ? ir_sequent_term(source->inferred->verifier, &conclusion.sequent) : conclusion.computation;
	out->term = result ? ir_elaboration_apply(source, source->rule_result, 3,
		(const struct ir_term *[]){certificate, result, operation_data}) : NULL;
	return out->term ? 1 : -2;
}

int ir_elaboration_find(struct ir_elaboration *source, const struct ir_term *environment,
	int (*select)(void *, const struct ir_term *, const struct ir_term *), void *state,
	const struct ir_term **result)
{
	if (!result) return -1;
	*result = NULL;
	if (!source || !environment || !select) return -1;
	struct ir_table seen = {0}; int found = -1;
	while (environment != source->empty) {
		const struct ir_term *head, *arguments[3];
		struct ir_entry *old = ir_table_find(&seen, environment, NULL, 0);
		if ((old && old->first) || !ir_spine(environment, 3, &head, arguments) || head != source->binding ||
			!ir_table_put(&seen, environment, NULL, 0, environment)) goto done;
		int same = select(state, arguments[1], arguments[2]);
		if (same < 0) goto done;
		if (same) { *result = arguments[2]; found = 1; goto done; }
		environment = arguments[0];
	}
	found = 0;
done:
	free(seen.entries); return found;
}

static int source_key(void *state, const struct ir_term *key, const struct ir_term *descriptor)
{
	(void)descriptor;
	/* Source constructions retain exact lexical identity. Scoped alpha
	 * conversion belongs to the typed owners that explicitly request it. */
	return key == state;
}

static int lookup(struct ir_elaboration *source, const struct ir_term *environment, const struct ir_term *term, const struct ir_term **result)
{
	return ir_elaboration_find(source, environment, source_key, (void *)term, result);
}

static const struct ir_term *import(struct ir_elaboration *source, const struct ir_term *context,
	const struct ir_term *descriptor)
{
	struct ir_verifier *verifier = source->inferred->verifier;
	return ir_elaboration_native(source, verifier->proof_weaken, 2,
		(const struct ir_term *[]){descriptor, context});
}

/* A wish guides a fresh introduction, never an existing binding or a phase
 * coercion of a synthesized value. The following statement is still checked.
 * Owner statuses 2/3 introduce their syntax at the requested phase; fallback-
 * only checks (notably neutral quotation) retain ordinary synthesis. */
static int definition_check_reduce(struct ir_elaboration *source, const struct ir_term *term, struct ir_reduction *out)
{
	const struct ir_term *head, *a[4], *descriptor;
	if (!ir_spine(term, 4, &head, a) || head != source->definition_check) return 0;
	struct ir_sequent context, expected;
	if (!ir_inferred_view(source->inferred, a[0], NULL, &context)) { out->argument = 0; return 2; }
	if (context.kind != IR_CONTEXT) return -1;
	int found = lookup(source, a[1], a[2], &descriptor);
	if (found < 0) return -2;
	const struct ir_term *actual = ir_elaboration_context(source, a[0], a[1], a[2]);
	if (!actual) return -2;
	if (found || ir_inferred_view(source->inferred, a[2], NULL, NULL)) { out->term = actual; return 1; }
	if (!ir_inferred_view(source->inferred, a[3], NULL, &expected)) { out->argument = 3; return 2; }
	if ((expected.kind != IR_VALUE_TYPE && expected.kind != IR_COMPUTATION_TYPE) ||
		ir_alpha_equal(context.subject, expected.context) != 1) return -1;
	const struct ir_elaboration_owner *owner = owner_for(source, a[2]);
	const struct ir_term *candidate = NULL;
	int status = owner && owner->check ? owner->check(owner->state, source,
		&(struct ir_elaboration_input){a[0], a[1], a[2]}, a[3], &candidate) : 0;
	if (status < 0) return status;
	if (status < 2) { out->term = actual; return 1; }
	candidate = checked_candidate(source, candidate, a[3], expected.kind);
	out->term = candidate ? ir_elaboration_apply(source, source->attempt, 2,
		(const struct ir_term *[]){candidate, actual}) : NULL;
	return out->term ? 1 : -2;
}

const struct ir_term *ir_elaboration_action(struct ir_elaboration *source, const struct ir_term *context,
	const struct ir_term *environment, const struct ir_term *operand, const struct ir_term *boundary)
{
	return ir_elaboration_apply(source, source->action, 4, (const struct ir_term *[]){context, environment, operand, boundary});
}

const struct ir_term *ir_elaboration_abstract_computation(struct ir_elaboration *source,
	const struct ir_term *computation, const struct ir_term *type, const struct ir_term *continuation)
{
	return source->abstract_computation ? ir_elaboration_apply(source, source->abstract_computation, 3,
		(const struct ir_term *[]){computation, type, continuation}) : NULL;
}

const struct ir_term *ir_elaboration_apply_arguments(struct ir_elaboration *source,
	const struct ir_term *function, const struct ir_term *arguments)
{
	return source->apply_arguments ? ir_elaboration_apply(source, source->apply_arguments, 2,
		(const struct ir_term *[]){function, arguments}) : NULL;
}

const struct ir_term *ir_elaboration_apply_computation(struct ir_elaboration *source,
	const struct ir_term *function, const struct ir_term *argument)
{
	return source->apply_computation ? ir_elaboration_apply(source, source->apply_computation, 2,
		(const struct ir_term *[]){function, argument}) : NULL;
}

static int action_owner(struct ir_elaboration *source, const struct ir_elaboration_input *input,
	const struct ir_term *operand, const struct ir_term *type, const struct ir_term *boundary, const struct ir_term **result)
{
	struct ir_sequent sequent;
	if (!ir_inferred_view(source->inferred, operand, NULL, &sequent)) return -1;
	const struct ir_elaboration_input actual = {input->context, input->environment, sequent.subject};
	/* An installed canonical owner fixes Act at every checked phase. Minimal
	 * clients without that owner retain ordinary semantic-owner dispatch. */
	if (boundary == source->empty) {
		for (size_t i = 0; i < source->owner_count; ++i) {
			const struct ir_elaboration_owner *owner = &source->owners[i];
			if (!owner->owner && owner->action)
				return owner->action(owner->state, source, &actual, operand, type, boundary, result);
		}
	}
	const struct ir_elaboration_owner *candidates[2] = {owner_for(source, sequent.subject), owner_for(source, sequent.classifier)};
	for (size_t i = 0; i < 2; ++i) {
		const struct ir_elaboration_owner *owner = candidates[i];
		if (!owner || !owner->action || (i && owner == candidates[0])) continue;
		int action = owner->action(owner->state, source, &actual, operand, type, boundary, result);
		if (action) return action;
	}
	const struct ir_term *fallback = NULL;
	for (size_t i = 0; i < source->owner_count; ++i) {
		const struct ir_elaboration_owner *owner = &source->owners[i];
		if (owner->owner || !owner->action) continue;
		int status = owner->action(owner->state, source, &actual, operand, type, boundary, &fallback);
		if (status < 0) return status;
		if (status == 1 && !fallback) return -1;
	}
	if (sequent.kind == IR_COMPUTATION && sequent.subject->kind == IR_APPLICATION) {
		for (size_t i = 0; i < source->owner_count; ++i) {
			const struct ir_elaboration_owner *owner = &source->owners[i];
			if (!owner->application_action) continue;
			const struct ir_term *task = NULL;
			int status = owner->application_action(owner->state, source, &actual, operand, type, boundary, &task);
			if (status < 0) return status;
			if (status != 1) continue;
			*result = task && fallback ? ir_elaboration_apply(source, source->attempt, 2,
				(const struct ir_term *[]){task, fallback}) : task;
			return *result ? 1 : -1;
		}
	}
	*result = fallback; return fallback ? 1 : -1;
}

static int reduce(void *state, struct ir_graph *graph, const struct ir_term *term, struct ir_reduction *out)
{
	struct ir_elaboration *source = state;
	int definition = definition_check_reduce(source, term, out);
	if (definition) return definition;
	int checking = check_reduce(source, term, out);
	if (checking) return checking;
	int hint = result_hint_reduce(source, term, out);
	if (hint) return hint;
	int native = native_step(source, term, out);
	if (native) return native;
	struct ir_verifier *verifier = source->inferred->verifier;
	const struct ir_term *head, *arguments[5];
	if (ir_spine(term, 1, &head, arguments) && head == source->normalized) {
		struct ir_sequent computed;
		if (!ir_inferred_view(source->inferred, arguments[0], NULL, &computed)) { out->argument = 0; return 2; }
		out->term = computed.kind == IR_VALUE || computed.kind == IR_COMPUTATION
			? ir_elaboration_native(source, source->conversion->proof_reduce, 1, arguments) : arguments[0];
		return out->term ? 1 : -2;
	}
	if (ir_spine(term, 3, &head, arguments) && head == source->rule_result) {
		struct ir_sequent proposed;
		if (!ir_sequent_view(verifier, arguments[1], &proposed)) { out->argument = 1; return 2; }
		if (proposed.kind < IR_CONTEXT || proposed.kind >= IR_DATA) return -1;
		const struct ir_proof_rule *rule = native_rule(source, source->conversion->proof_normalize);
		if (!rule || rule->arity != 1 || rule->premise_count != 1) return -1;
		struct ir_conclusion conclusion = {0};
		int status = rule->conclude(rule->state, verifier, arguments, &proposed, &conclusion);
		if (status <= 0) return status < 0 ? -2 : -1;
		const struct ir_term *certificate = ir_proof(verifier, rule->operation, 1, arguments);
		const struct ir_term *result = status == 1 ? ir_sequent_term(verifier, &conclusion.sequent) : conclusion.computation;
		const struct ir_term *typed = ir_proof(verifier, rule->operation, 1, &arguments[2]);
		const struct ir_term *lineage = typed ? ir_inferred_derivation(source->inferred, typed) : NULL;
		out->term = certificate && result && lineage ? ir_elaboration_apply(source, source->finish, 3,
			(const struct ir_term *[]){certificate, result, lineage}) : NULL;
		return out->term ? 1 : -2;
	}
	if (ir_spine(term, 2, &head, arguments) && head == source->attempt) {
		if (ir_inferred_view(source->inferred, arguments[0], NULL, NULL)) { out->term = arguments[0]; return 1; }
		out->argument = 0; out->invalid = arguments[1]; return 2;
	}
	if (ir_spine(term, 1, &head, arguments) && head == source->prove) {
		out->term = ir_elaboration_apply(source, source->finish, 3,
			(const struct ir_term *[]){arguments[0], ir_application(graph, verifier->check, arguments[0]), source->empty});
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 3, &head, arguments) && head == source->finish) {
		struct ir_sequent sequent;
		if (!ir_sequent_view(verifier, arguments[1], &sequent)) { out->argument = 1; return 2; }
		out->term = arguments[2] == source->empty ? ir_inferred_term(source->inferred, arguments[0], &sequent) :
			ir_inferred_detailed(source->inferred, arguments[0], &sequent, arguments[2]);
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 4, &head, arguments) && head == source->action) {
		struct ir_sequent operand, context;
		if (!ir_inferred_view(source->inferred, arguments[0], NULL, &context)) { out->argument = 0; return 2; }
		if (context.kind != IR_CONTEXT) return -1;
		if (!ir_inferred_view(source->inferred, arguments[2], NULL, &operand)) { out->argument = 2; return 2; }
		if (arguments[3] != source->empty && !ir_inferred_view(source->inferred, arguments[3], NULL, NULL)) { out->argument = 3; return 2; }
		const struct ir_term *type = arguments[2];
		if (operand.kind == IR_VALUE || operand.kind == IR_COMPUTATION) {
			type = ir_elaboration_context(source, arguments[0], arguments[1], operand.classifier);
			type = ir_elaboration_apply(source, source->as_type, 1, &type);
		}
		out->term = ir_elaboration_apply(source, source->action_ready, 5,
			(const struct ir_term *[]){arguments[0], arguments[1], arguments[2], arguments[3], type});
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 5, &head, arguments) && head == source->action_ready) {
		struct ir_sequent context;
		if (!ir_inferred_view(source->inferred, arguments[0], NULL, &context)) { out->argument = 0; return 2; }
		if (context.kind != IR_CONTEXT) return -1;
		if (!ir_inferred_view(source->inferred, arguments[2], NULL, NULL)) { out->argument = 2; return 2; }
		if (arguments[3] != source->empty && !ir_inferred_view(source->inferred, arguments[3], NULL, NULL)) { out->argument = 3; return 2; }
		if (!ir_inferred_view(source->inferred, arguments[4], NULL, NULL)) { out->argument = 4; return 2; }
		int action = action_owner(source, &(struct ir_elaboration_input){arguments[0], arguments[1], arguments[2]},
			arguments[2], arguments[4], arguments[3], &out->term);
		if (action < 0) return action;
		return action == 1 && out->term ? 1 : -1;
	}
	if (ir_spine(term, 4, &head, arguments) && head == source->application) {
		const struct ir_term *primary = ir_elaboration_apply(source, source->callee, 4, (const struct ir_term *[]){arguments[0], arguments[1], arguments[3],
			ir_elaboration_context(source, arguments[0], arguments[1], arguments[2])});
		const struct ir_term *fallback = source->recover_application ? ir_elaboration_apply(source, source->recover_application, 4, arguments) : NULL;
		out->term = source->recover_application ? (primary && fallback ? ir_elaboration_apply(source, source->attempt, 2,
			(const struct ir_term *[]){primary, fallback}) : NULL) : primary;
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 4, &head, arguments) && head == source->callee) {
		struct ir_sequent function;
		if (!ir_inferred_view(source->inferred, arguments[3], NULL, &function)) { out->argument = 3; return 2; }
		const struct ir_elaboration_owner *owner = owner_for(source, function.classifier);
		if (!owner || !owner->apply) return -1;
		int result = owner->apply(owner->state, source, &(struct ir_elaboration_input){arguments[0], arguments[1], arguments[2]}, arguments[3], &out->term);
		if (result < 0) return result;
		if (result == 1 && out->term && source->recover_typed) {
			const struct ir_term *fallback = ir_elaboration_apply(source, source->recover_typed, 4, arguments);
			out->term = fallback ? ir_elaboration_apply(source, source->attempt, 2,
				(const struct ir_term *[]){out->term, fallback}) : NULL;
		}
		return result == 1 && out->term ? 1 : -1;
	}
	if (!ir_spine(term, 3, &head, arguments)) return 0;
	if (head == source->normalized) {
		const struct ir_term *description;
		if (!ir_conversion_head(source->conversion, arguments[2], &description)) { out->argument = 2; return 2; }
		const struct ir_term *computed = ir_elaboration_context(source, arguments[0], arguments[1], description);
		out->term = computed ? ir_elaboration_apply(source, source->normalized, 1, &computed) : NULL;
		return out->term ? 1 : -1;
	}
	if (head == source->infer) {
		out->term = ir_elaboration_context(source, ir_elaboration_prove(source, arguments[0]), arguments[1], arguments[2]);
		return out->term ? 1 : -1;
	}
	if (head != source->context && head != source->direct) return 0;
	int direct = head == source->direct;
	struct ir_sequent context;
	if (!ir_inferred_view(source->inferred, arguments[0], NULL, &context)) { out->argument = 0; return 2; }
	if (context.kind != IR_CONTEXT) return -1;
	const struct ir_term *input = arguments[2];
	if (input->kind == IR_REFERENCE && input->as.reference->kind == IR_BINDER) {
		out->term = ir_elaboration_native(source, verifier->proof_variable, 2,
			(const struct ir_term *[]){arguments[0], input});
		return out->term ? 1 : -1;
	}
	const struct ir_term *descriptor;
	int found = lookup(source, arguments[1], input, &descriptor);
	if (found < 0) return -1;
	if (found || ir_inferred_view(source->inferred, input, NULL, NULL)) {
		out->term = import(source, arguments[0], found ? descriptor : input); return out->term ? 1 : -1;
	}
	const struct ir_term *input_head = input;
	while (input_head->kind == IR_APPLICATION) input_head = input_head->as.application.function;
	int action = 0;
	if (input_head->kind == IR_REFERENCE && input_head->as.reference->kind == IR_SEMANTIC) {
		const struct ir_elaboration_owner *owner = owner_for(source, input);
		if (owner && owner->synthesize) action = owner->synthesize(owner->state, source, &(struct ir_elaboration_input){arguments[0], arguments[1], input}, &out->term);
	}
	if (action == 1) return out->term ? 1 : -1;
	if (action < 0) return action;
	if (action || direct || input->kind != IR_APPLICATION || !source->application) return -1;
	out->term = ir_elaboration_apply(source, source->application, 4, (const struct ir_term *[]){arguments[0], arguments[1],
		input->as.application.function, input->as.application.argument});
	return out->term ? 1 : -1;
}

struct ir_rule ir_elaboration_rule(struct ir_elaboration *source) { return (struct ir_rule){ir_stage_owner(IR_STAGE_DOMAIN_ELABORATION), source, reduce}; }
