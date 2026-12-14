#include "synthesis_source.h"
#include "computation.h"
#include "derivation.h"
#include "effect_inference.h"

/* These projections expose descriptive Core for pending derivations, so effect
 * equations can close before the ordinary checking rules issue Evidence. */
struct derivation_structure_work {
	/* A handler's cursor is live until the result is published. */
	union {
		const struct pg_term *term;
		size_t next_clause;
	} output;
	struct pg_synthesis_structure left, right;
	struct pg_comparison comparison;
	union {
		struct {
			const struct pg_object *binder;
			struct pg_substitution *substitution;
		} function;
		struct pg_synthesis_structure clause;
	} as;
};

static void derivation_structure_step(struct pg_synthesis *, struct pg_synthesis_job *);

static struct derivation_structure_work *derivation_structure_work(const struct pg_synthesis_job *job)
{
	return pg_synthesis_work_state(job, pg_synthesis_work_role(job));
}

static void derivation_structure_destroy(struct pg_synthesis_job *job)
{
	pg_comparison_destroy(&derivation_structure_work(job)->comparison);
}

static void derivation_structure_completed(struct pg_synthesis *synthesis, struct pg_synthesis_job *job, int first)
{
	(void)synthesis;
	(void)first;
	derivation_structure_destroy(job);
}

static const struct pg_term *derivation_structure_result(const struct pg_synthesis_job *job)
{
	return derivation_structure_work(job)->output.term;
}

#define STRUCTURE_JOB(name) static const struct pg_synthesis_work_class name[1] = {{ \
	.pending = {&pg_synthesis_pending_ops}, .size = sizeof(struct derivation_structure_work), \
	.advance = derivation_structure_step, .destroy = derivation_structure_destroy, \
	.completed = derivation_structure_completed, .structure = derivation_structure_result}}
STRUCTURE_JOB(TERM_STRUCTURE_JOB);
STRUCTURE_JOB(CLASSIFIER_STRUCTURE_JOB);
#undef STRUCTURE_JOB

const struct pg_term *pg_synthesis_published_term(const struct pg_synthesis *synthesis,
	struct pg_synthesis_job *producer, const struct pg_synthesis_work_class *source_structure)
{
	struct pg_pending *pending = pg_synthesis_pending(producer);
	if (!pg_synthesis_input_owned(synthesis, (struct pg_synthesis_input){.pending = pending})) return NULL;
	const struct pg_synthesis_work_class *role = pg_synthesis_plain_derivation(producer)
		? TERM_STRUCTURE_JOB : source_structure;
	const void *key[] = {NULL, pending};
	struct pg_synthesis_job *snapshot = pg_synthesis_work_find(synthesis, role, 2, key, NULL);
	if (snapshot) return pg_synthesis_type_structure_result((struct pg_synthesis_structure){.pending = snapshot});
	const struct pg_evidence *proof = pg_synthesis_result(producer);
	const struct pg_occurrence *subject = proof ? pg_evidence_subject(proof) : NULL;
	return subject ? subject->core : NULL;
}

int pg_synthesis_type_structure_rule(enum pg_evidence_rule rule)
{
	switch (rule) {
	case PG_PI_FORM: case PG_PI_DOMAIN: case PG_PI_CODOMAIN: case PG_PI_CONSTANT_CODOMAIN:
	case PG_RETURN_TYPE_FORM: case PG_THUNK_TYPE_FORM: case PG_RETURN_CONTENT:
	case PG_UNIVERSE_FORM: case PG_HOST_TYPE_FORM: case PG_TYPE_FROM_VALUE:
		return 1;
	default: return 0;
	}
}

int pg_synthesis_derivation_structure_input(struct pg_synthesis *synthesis,
	struct pg_synthesis_input dependency, const struct pg_derivation_input *input,
	int classifier, struct pg_synthesis_structure *result)
{
	if (!input) return 0;
	switch (input->rule) {
	case PG_LAMBDA_INTRO:
		if (!classifier) break;
		*result = pg_synthesis_type_structure_input(synthesis,
			pg_synthesis_rule_input(synthesis, pg_pending_job(dependency.pending), 0));
		return 1;
	case PG_EFFECT_SUBSUMPTION: {
		struct pg_synthesis_input operand = pg_synthesis_rule_input(synthesis,
			pg_pending_job(dependency.pending), classifier ? 1 : 0);
		*result = classifier ? pg_synthesis_type_structure_input(synthesis, operand)
			: pg_synthesis_term_structure_input(synthesis, operand);
		return 1;
	}
	case PG_HANDLER_ELIM:
		if (!classifier) break;
		*result = pg_synthesis_type_structure_input(synthesis,
			pg_synthesis_rule_input(synthesis, pg_pending_job(dependency.pending), 2));
		return 1;
	case PG_APP_ELIM: case PG_RETURN_INTRO: case PG_THUNK_INTRO: case PG_FORCE_ELIM:
	case PG_FOLD_ELIM: case PG_REQUEST_INTRO:
		break;
	case PG_PI_FORM: case PG_PI_DOMAIN: case PG_PI_CODOMAIN: case PG_PI_CONSTANT_CODOMAIN:
	case PG_RETURN_TYPE_FORM: case PG_THUNK_TYPE_FORM: case PG_RETURN_CONTENT:
		if (classifier) return 0;
		break;
	default: return 0;
	}
	*result = pg_synthesis_structure_input(synthesis, dependency,
		classifier ? CLASSIFIER_STRUCTURE_JOB : TERM_STRUCTURE_JOB, classifier, 0);
	return 1;
}

static void lambda_structure_step(struct pg_synthesis *synthesis, struct pg_synthesis_job *job,
	struct pg_synthesis_job *producer)
{
	struct derivation_structure_work *local = derivation_structure_work(job);
	if (!local->as.function.binder) {
		struct pg_synthesis_input pi = pg_synthesis_rule_input(synthesis, producer, 0);
		if (!pi.checked && !pi.pending) goto unsupported;
		while (!pg_synthesis_input_result(pi)) {
			struct pg_synthesis_job *prepared;
			if (pg_synthesis_await_preparation(synthesis, job, pg_pending_job(pi.pending), &prepared)) return;
			if (!prepared) break;
			pi = (struct pg_synthesis_input){.pending = pg_synthesis_pending(prepared)};
		}
		const struct pg_evidence *proof = pg_synthesis_input_result(pi);
		if (proof) {
			const struct pg_term *domain, *codomain;
			if (!pg_evidence_subject(proof) || !pg_pi_view(pg_evidence_subject(proof)->core,
				&domain, &local->as.function.binder, &codomain)) goto unsupported;
		} else if (pg_synthesis_plain_derivation(pg_pending_job(pi.pending)) &&
			pg_synthesis_plain_derivation(pg_pending_job(pi.pending))->rule == PG_PI_FORM) {
			pi = pg_synthesis_rule_input(synthesis, pg_pending_job(pi.pending), 0);
			local->as.function.binder = pg_synthesis_input_context_binder(pi);
		}
		if (!local->as.function.binder) {
			if (pg_synthesis_await_input(synthesis, job, pi)) return;
			goto unsupported;
		}
	}
	if (!pg_synthesis_structure_valid(local->left)) local->left = pg_synthesis_term_structure_input(synthesis, pg_synthesis_rule_input(synthesis, producer, 1));
	if (!pg_synthesis_structure_valid(local->left)) goto unsupported;
	if (pg_synthesis_await_structure(synthesis, job, local->left)) return;
	local->output.term = pg_lambda(synthesis->typing->graph, local->as.function.binder, pg_synthesis_type_structure_result(local->left));
	pg_synthesis_finish(synthesis, job, local->output.term ? PG_SYNTHESIS_DONE : PG_SYNTHESIS_ERROR);
	return;
unsupported:
	pg_synthesis_finish(synthesis, job, PG_SYNTHESIS_UNSUPPORTED);
}

static void pi_application_structure_step(struct pg_synthesis *synthesis,
	struct pg_synthesis_job *job, const struct pg_term *type, struct pg_synthesis_input argument)
{
	struct derivation_structure_work *local = derivation_structure_work(job);
	if (!local->as.function.substitution) {
		const struct pg_term *domain, *codomain;
		const struct pg_object *binder;
		if (!pg_pi_view(type, &domain, &binder, &codomain)) { pg_synthesis_finish(synthesis, job, PG_SYNTHESIS_UNSUPPORTED); return; }
		if (!pg_synthesis_structure_valid(local->right)) {
			/* A constant codomain does not wait for argument conversion.
			 * Once the argument is requested, dependence is already known. */
			enum pg_comparison_status scan = pg_synthesis_independence(synthesis, job, &local->comparison, codomain, binder);
			if (scan == PG_COMPARISON_PENDING || scan == PG_COMPARISON_ERROR) return;
			if (scan == PG_COMPARISON_EQUAL) {
				local->output.term = codomain;
				pg_synthesis_finish(synthesis, job, PG_SYNTHESIS_DONE);
				return;
			}
			local->right = pg_synthesis_term_structure_input(synthesis, argument);
		}
		if (!pg_synthesis_structure_valid(local->right)) { pg_synthesis_finish(synthesis, job, PG_SYNTHESIS_UNSUPPORTED); return; }
		if (pg_synthesis_await_structure(synthesis, job, local->right)) return;
		struct pg_binding_value image = {binder, pg_synthesis_type_structure_result(local->right)};
		local->as.function.substitution = pg_substitution_request(&synthesis->typing->substitutions, codomain, 1, (struct pg_binding_inputs){.owner = &image});
		if (!local->as.function.substitution) { pg_synthesis_finish(synthesis, job, PG_SYNTHESIS_ERROR); return; }
	}
	enum pg_substitution_status status = pg_substitution_advance(local->as.function.substitution, 1);
	if (status == PG_SUBSTITUTION_PENDING) { pg_synthesis_enqueue(synthesis, job); return; }
	local->output.term = pg_substitution_result(local->as.function.substitution);
	pg_synthesis_finish(synthesis, job, status == PG_SUBSTITUTION_DONE ? PG_SYNTHESIS_DONE : PG_SYNTHESIS_ERROR);
}

static void function_structure_step(struct pg_synthesis *synthesis, struct pg_synthesis_job *job,
	struct pg_synthesis_job *producer, const struct pg_derivation_input *input, int classifier)
{
	struct derivation_structure_work *local = derivation_structure_work(job);
	struct pg_synthesis_input first = pg_synthesis_rule_input(synthesis, producer, 0);
	if (!first.checked && !first.pending) goto unsupported;
	if (input->rule == PG_LAMBDA_INTRO && !classifier) {
		lambda_structure_step(synthesis, job, producer); return;
	}
	if (input->rule == PG_PI_FORM) {
		local->as.function.binder = pg_synthesis_input_context_binder(first);
		if (!local->as.function.binder) {
			if (pg_synthesis_await_input(synthesis, job, first)) return;
			goto unsupported;
		}
		if (!pg_synthesis_structure_valid(local->left)) local->left = pg_synthesis_declared_type(synthesis, first, local->as.function.binder);
	} else if (!pg_synthesis_structure_valid(local->left)) {
		if (input->rule == PG_APP_ELIM) {
			local->left = classifier ? pg_synthesis_classifier_structure_input(synthesis, first)
				: pg_synthesis_term_structure_input(synthesis, first);
			if (!classifier) local->right = pg_synthesis_term_structure_input(synthesis,
				pg_synthesis_rule_input(synthesis, producer, 1));
		} else local->left = pg_synthesis_type_structure_input(synthesis, first);
	}
	if (!pg_synthesis_structure_valid(local->left)) goto unsupported;
	if (pg_synthesis_await_structure(synthesis, job, local->left)) return;
	const struct pg_term *left = pg_synthesis_type_structure_result(local->left);
	const struct pg_term *domain, *codomain;
	const struct pg_object *binder;
	switch (input->rule) {
	case PG_PI_FORM: case PG_APP_ELIM:
		if (classifier) {
			pi_application_structure_step(synthesis, job, left, pg_synthesis_rule_input(synthesis, producer, 1));
			return;
		}
		if (input->rule == PG_PI_FORM && !pg_synthesis_structure_valid(local->right)) local->right = pg_synthesis_type_structure_input(synthesis,
			pg_synthesis_rule_input(synthesis, producer, 1));
		if (!pg_synthesis_structure_valid(local->right)) goto unsupported;
		if (pg_synthesis_await_structure(synthesis, job, local->right)) return;
		const struct pg_term *right = pg_synthesis_type_structure_result(local->right);
		local->output.term = input->rule == PG_PI_FORM ? pg_pi(synthesis->typing->graph, left, local->as.function.binder, right)
			: pg_application(synthesis->typing->graph, left, right);
		break;
	case PG_PI_DOMAIN:
		if (!pg_pi_view(left, &local->output.term, &binder, &codomain)) goto unsupported;
		break;
	case PG_PI_CONSTANT_CODOMAIN: {
		if (!pg_pi_view(left, &domain, &binder, &local->output.term)) goto unsupported;
		enum pg_comparison_status scan = pg_synthesis_independence(synthesis, job, &local->comparison, local->output.term, binder);
		if (scan == PG_COMPARISON_PENDING || scan == PG_COMPARISON_ERROR) return;
		if (scan != PG_COMPARISON_EQUAL) goto unsupported;
		break;
	}
	case PG_PI_CODOMAIN:
		pi_application_structure_step(synthesis, job, left, pg_synthesis_rule_input(synthesis, producer, 1));
		return;
	default: goto unsupported;
	}
	pg_synthesis_finish(synthesis, job, local->output.term ? PG_SYNTHESIS_DONE : PG_SYNTHESIS_ERROR);
	return;
unsupported:
	pg_synthesis_finish(synthesis, job, PG_SYNTHESIS_UNSUPPORTED);
}

struct compound_inputs {
	struct pg_synthesis *synthesis;
	struct pg_synthesis_job *producer;
	const struct pg_handler_signature *signature;
};

static struct pg_operation_clause compound_clause(const void *owner, size_t i)
{
	const struct compound_inputs *inputs = owner;
	struct pg_synthesis_structure body = pg_synthesis_term_structure_input(inputs->synthesis,
		pg_synthesis_rule_input(inputs->synthesis, inputs->producer, 5 + 3 * i));
	return (struct pg_operation_clause){pg_handler_signature_label(inputs->signature, i),
		pg_synthesis_type_structure_result(body)};
}

static void compound_structure_step(struct pg_synthesis *synthesis, struct pg_synthesis_job *job,
	struct pg_synthesis_job *producer, const struct pg_derivation_input *input)
{
	struct derivation_structure_work *local = derivation_structure_work(job);
	int handling = input->rule == PG_HANDLER_ELIM;
	size_t count = handling ? pg_handler_signature_count(input->parameters.handler) : 0;
	if (handling && (!count || count > (SIZE_MAX - 3) / 3 || input->count != 3 + 3 * count)) {
		pg_synthesis_finish(synthesis, job, PG_SYNTHESIS_UNSUPPORTED); return;
	}
	if (!pg_synthesis_structure_valid(local->left)) {
		size_t offset = input->rule == PG_REQUEST_INTRO ? 2 : 0;
		local->left = pg_synthesis_term_structure_input(synthesis, pg_synthesis_rule_input(synthesis, producer, offset));
		local->right = pg_synthesis_term_structure_input(synthesis, pg_synthesis_rule_input(synthesis, producer, offset + 1));
	}
	struct pg_synthesis_structure parts[] = {local->left, local->right};
	for (size_t i = 0; i < 2; ++i) {
		if (!pg_synthesis_structure_valid(parts[i])) { pg_synthesis_finish(synthesis, job, handling ? PG_SYNTHESIS_ERROR : PG_SYNTHESIS_UNSUPPORTED); return; }
		if (pg_synthesis_await_structure(synthesis, job, parts[i])) return;
	}
	if (local->output.next_clause < count) {
		if (!pg_synthesis_structure_valid(local->as.clause)) local->as.clause = pg_synthesis_term_structure_input(synthesis,
			pg_synthesis_rule_input(synthesis, producer, 5 + 3 * local->output.next_clause));
		if (pg_synthesis_await_structure(synthesis, job, local->as.clause)) return;
		++local->output.next_clause;
		local->as.clause = (struct pg_synthesis_structure){0};
		pg_synthesis_enqueue(synthesis, job);
		return;
	}
	const struct pg_term *left = pg_synthesis_type_structure_result(local->left);
	const struct pg_term *right = pg_synthesis_type_structure_result(local->right);
	if (input->rule == PG_REQUEST_INTRO)
		local->output.term = pg_computation_request(synthesis->typing->graph, input->parameters.operation_label, left, right);
	else {
		const struct compound_inputs inputs = {synthesis, producer, input->parameters.handler};
		local->output.term = pg_computation_fold_inputs(synthesis->typing->graph, left, right, count, &inputs, compound_clause);
	}
	pg_synthesis_finish(synthesis, job, local->output.term ? PG_SYNTHESIS_DONE
		: handling ? PG_SYNTHESIS_UNSUPPORTED : PG_SYNTHESIS_ERROR);
}

/* Zero leaves a nonconstant/non-F continuation to its ordinary producer.
 * The same budgeted scan serves both Fold and Request classifier queries. */
static int continuation_structure_step(struct pg_synthesis *synthesis, struct pg_synthesis_job *job,
	const struct pg_term *type, enum pg_totality totality, const struct pg_term *row)
{
	struct derivation_structure_work *local = derivation_structure_work(job);
	const struct pg_term *domain, *codomain, *following, *result;
	const struct pg_object *binder;
	if (!pg_pi_view(type, &domain, &binder, &codomain)) return 0;
	enum pg_comparison_status scan = pg_synthesis_independence(synthesis, job, &local->comparison, codomain, binder);
	if (scan == PG_COMPARISON_PENDING || scan == PG_COMPARISON_ERROR) return 1;
	if (scan != PG_COMPARISON_EQUAL) return 0;
	enum pg_totality next_totality;
	if (!pg_computation_type_spine_view(codomain, &next_totality, &following, &result)) return 0;
	if (next_totality < totality) totality = next_totality;
	local->output.term = pg_computation_type_spine(synthesis->typing->graph, totality,
		pg_effect_join_term(synthesis->typing->graph, row, following), result);
	if (!local->output.term) return 0;
	pg_synthesis_finish(synthesis, job, PG_SYNTHESIS_DONE);
	return 1;
}

static void computation_structure_step(struct pg_synthesis *synthesis, struct pg_synthesis_job *job,
	struct pg_synthesis_job *producer, const struct pg_derivation_input *input, int classifier)
{
	struct derivation_structure_work *local = derivation_structure_work(job);
	if (!classifier) switch (input->rule) {
	case PG_FOLD_ELIM: case PG_REQUEST_INTRO: case PG_HANDLER_ELIM:
		compound_structure_step(synthesis, job, producer, input); return;
	default: break;
	}
	if (!pg_synthesis_structure_valid(local->left)) {
		size_t ordinal = 0;
		int type = pg_synthesis_type_structure_rule(input->rule);
		if (classifier) switch (input->rule) {
		case PG_REQUEST_INTRO: ordinal = 3; break;
		default: break;
		}
		struct pg_synthesis_input premise = pg_synthesis_rule_input(synthesis, producer, ordinal);
		local->left = type ? pg_synthesis_type_structure_input(synthesis, premise)
			: classifier ? pg_synthesis_classifier_structure_input(synthesis, premise)
			: pg_synthesis_term_structure_input(synthesis, premise);
	}
	if (!pg_synthesis_structure_valid(local->left)) goto unsupported;
	if (pg_synthesis_await_structure(synthesis, job, local->left)) return;
	const struct pg_term *left = pg_synthesis_type_structure_result(local->left);
	const struct pg_term *row, *value;
	enum pg_totality totality;
	if (classifier) switch (input->rule) {
	case PG_REQUEST_INTRO: {
		const struct pg_object *label = input->parameters.operation_label;
		if (!label) goto accepted;
		const struct pg_effect_row *effects = pg_effect_row(synthesis->typing->graph, 1, &label);
		if (!continuation_structure_step(synthesis, job, left,
			PG_TOTALITY_TOTAL, pg_effect_reference(synthesis->typing->graph, effects))) goto accepted;
		return;
	}
	case PG_FOLD_ELIM:
		if (!pg_synthesis_structure_valid(local->right)) local->right = pg_synthesis_classifier_structure_input(synthesis,
			pg_synthesis_rule_input(synthesis, producer, 1));
		if (pg_synthesis_await_structure(synthesis, job, local->right)) return;
		if (!pg_computation_type_spine_view(left, &totality, &row, &value)) goto accepted;
		if (!continuation_structure_step(synthesis, job, pg_synthesis_type_structure_result(local->right), totality, row)) goto accepted;
		return;
	case PG_FORCE_ELIM:
		if (!pg_thunk_type_view(left, &local->output.term)) goto unsupported;
		break;
	case PG_THUNK_INTRO: local->output.term = pg_thunk_type(synthesis->typing->graph, left); break;
	case PG_RETURN_INTRO:
		local->output.term = pg_computation_type(synthesis->typing->graph, input->parameters.totality,
			pg_effect_row(synthesis->typing->graph, 0, NULL), left); break;
	default: goto unsupported;
	} else switch (input->rule) {
	case PG_RETURN_TYPE_FORM:
		if (producer->inputs[1]) {
			const struct pg_effect_inference *effects = producer->inputs[1];
			row = pg_reference(synthesis->typing->graph,
				pg_effect_equation_parameter(effects, producer->inputs[2]));
		} else row = pg_effect_reference(synthesis->typing->graph, input->parameters.effects);
		if (!row) goto unsupported;
		local->output.term = pg_computation_type_spine(synthesis->typing->graph, input->parameters.totality, row, left);
		break;
	case PG_THUNK_TYPE_FORM: local->output.term = pg_thunk_type(synthesis->typing->graph, left); break;
	case PG_RETURN_CONTENT:
		if (!pg_computation_type_spine_view(left, &totality, &row, &local->output.term)) goto unsupported;
		break;
	case PG_RETURN_INTRO: local->output.term = pg_application(synthesis->typing->graph, pg_reference(synthesis->typing->graph, &pg_return_operation), left); break;
	case PG_THUNK_INTRO: local->output.term = pg_application(synthesis->typing->graph, pg_reference(synthesis->typing->graph, &pg_thunk_operation), left); break;
	case PG_FORCE_ELIM: local->output.term = pg_application(synthesis->typing->graph, pg_reference(synthesis->typing->graph, &pg_force_operation), left); break;
	default: goto unsupported;
	}
	pg_synthesis_finish(synthesis, job, local->output.term ? PG_SYNTHESIS_DONE : PG_SYNTHESIS_ERROR);
	return;
accepted:
	if (producer->status == PG_SYNTHESIS_PENDING) { pg_synthesis_subscribe(synthesis, job, producer, 0); return; }
	pg_synthesis_finish(synthesis, job, producer->status == PG_SYNTHESIS_DONE ? PG_SYNTHESIS_UNSUPPORTED : producer->status);
	return;
unsupported:
	pg_synthesis_finish(synthesis, job, PG_SYNTHESIS_UNSUPPORTED);
}

static void derivation_structure_step(struct pg_synthesis *synthesis, struct pg_synthesis_job *job)
{
	struct pg_synthesis_input dependency = pg_synthesis_work_dependency(job, 0);
	int classifier = pg_synthesis_work_role(job) == CLASSIFIER_STRUCTURE_JOB;
	const struct pg_evidence *proof = pg_synthesis_input_result(dependency);
	if (proof) {
		const struct pg_occurrence *subject = pg_evidence_subject(proof);
		const struct pg_term *term = !subject ? NULL : classifier ? subject->classifier : subject->core;
		derivation_structure_work(job)->output.term = term;
		pg_synthesis_finish(synthesis, job, term ? PG_SYNTHESIS_DONE : PG_SYNTHESIS_UNSUPPORTED);
		return;
	}
	struct pg_synthesis_job *producer = pg_pending_job(dependency.pending);
	const struct pg_derivation_input *input = pg_synthesis_plain_derivation(producer);
	if (!input) {
		pg_synthesis_finish(synthesis, job, PG_SYNTHESIS_UNSUPPORTED);
		return;
	}
	switch (input->rule) {
	case PG_LAMBDA_INTRO: case PG_APP_ELIM: case PG_PI_FORM: case PG_PI_DOMAIN:
	case PG_PI_CODOMAIN: case PG_PI_CONSTANT_CODOMAIN:
		function_structure_step(synthesis, job, producer, input, classifier);
		break;
	default:
		computation_structure_step(synthesis, job, producer, input, classifier);
		break;
	}
}
