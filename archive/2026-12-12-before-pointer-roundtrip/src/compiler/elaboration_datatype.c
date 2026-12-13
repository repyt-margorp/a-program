#include "elaboration_datatype.h"
#include "stage_symbols.h"
#include "datatype_compute.h"
#include "elaboration_induction.h"
#include "elaboration_declaration.h"
#include "elaboration_match.h"
#include "datatype_signature.h"

static int code_inputs(void *state, const struct ir_proof_rule *rule, uint64_t *code, uint64_t *calls)
{
	struct ir_elaboration_induction *induction = ((struct ir_elaboration_datatype *)state)->induction;
	if (!induction) return 0;
	struct ir_datatype_induction_verifier *rules = induction->rules;
	const struct ir_term *op = rule->operation;
	*calls = 0;
	if (op == rules->induction) *code = 10;
	else if (op == rules->uniform_induction) *code = 6;
	else if (op == rules->branch) *code = 4;
	else if (op == rules->push) *code = 3;
	else return 0;
	return 1;
}

const struct ir_term *ir_elaboration_datatype_schema_body(struct ir_elaboration_datatype *adapter,
	const struct ir_term *environment, const struct ir_term *signature, const struct ir_term *row,
	const struct ir_term **label, const struct ir_term **self)
{
	struct ir_elaboration *source = adapter->source;
	struct ir_verifier *verifier = source->inferred->verifier;
	struct ir_graph *graph = verifier->language->graph;
	const struct ir_term *body;
	const struct ir_object *original;
	struct ir_sequent sequent;
	if (!ir_inferred_view(source->inferred, signature, NULL, &sequent) ||
		!ir_datatype_signature_view(adapter->rules, &sequent, NULL) ||
		!ir_datatype_schema_view(adapter->rules->data, row, label, &original, &body)) return NULL;
	const struct ir_object *fresh = ir_object_create(graph, IR_BINDER, original->owner, original->payload);
	*self = fresh ? ir_reference(graph, fresh) : NULL;
	body = *self ? ir_substitute(graph, body, 1, &(struct ir_binding){original, *self}) : NULL;
	const struct ir_term *context = ir_elaboration_native(source, verifier->proof_context_of, 1, &signature);
	const struct ir_term *kind = ir_elaboration_native(source, adapter->rules->signature_kind, 1, &signature);
	const struct ir_term *extended = context && kind && *self ? ir_elaboration_native(source, verifier->proof_context_extend, 3,
		(const struct ir_term *[]){context, kind, *self}) : NULL;
	const struct ir_term *child = extended && body ? ir_elaboration_context(source,
		extended, environment, body) : NULL;
	return child ? ir_elaboration_apply(source, source->as_type, 1, &child) : NULL;
}

struct schema_dependency {
	struct ir_elaboration_datatype *adapter;
	const struct ir_term *code, *seal, *rows;
};

static int code_binding(void *state, const struct ir_term *key, const struct ir_term *descriptor)
{
	(void)key;
	struct schema_dependency *query = state;
	struct ir_sequent sequent;
	return ir_inferred_view(query->adapter->source->inferred, descriptor, NULL, &sequent)
		? ir_alpha_equal(query->code, sequent.subject) : 0;
}

static int schema_premise(void *state, const struct ir_proof_rule *rule, const struct ir_term *const *arguments)
{
	struct schema_dependency *query = state;
	struct ir_datatype_verifier *rules = query->adapter->rules;
	if (rule->operation != rules->type && rule->operation != rules->code) return 0;
	int same = ir_alpha_equal(arguments[1], query->seal);
	if (same == 1) query->rows = arguments[0];
	return same;
}

static int existing_schemas(struct ir_elaboration_datatype *adapter,
	const struct ir_term *context, const struct ir_term *environment, const struct ir_term *family,
	const struct ir_term **proposal)
{
	struct ir_elaboration *source = adapter->source;
	struct ir_verifier *verifier = source->inferred->verifier;
	struct ir_datatypes *data = adapter->rules->data;
	struct schema_dependency query = {.adapter = adapter};
	const struct ir_term *bound, *signature, *schemas, *descriptor = NULL, *selected, *producer;
	struct ir_sequent judgement;
	*proposal = NULL;
	/* A deferred context still has an ordinary reconstruction path. Reuse
	 * requires available metadata; inspecting it is not an admission step. */
	if (!ir_inferred_view(source->inferred, context, NULL, &judgement) || judgement.kind != IR_CONTEXT) return 0;
	if (!ir_datatype_family_view(data, family, &query.seal, &bound, &signature, &schemas)) return 0;
	query.code = ir_datatype_code(data, family, data->indices_empty);
	if (!query.code) return -1;
	int found = ir_elaboration_find(source, environment, code_binding, &query, &descriptor);
	if (found < 0) return found;
	if (found) {
		if (!ir_inferred_view(source->inferred, descriptor, &producer, NULL)) return 0;
	} else {
		/* A bound value's domain proof already carries its family schemas.
		 * Recover that explicit proof rather than reconstructing the same
		 * formation. The ordinary weakening/claim below checks scope and the
		 * complete requested rows; matching a seal alone grants no authority. */
		producer = ir_inferred_claim(source->inferred, context);
		if (!producer) return -1;
	}
	found = ir_proof_find(verifier, producer, schema_premise, &query, &selected);
	if (found != 1) return found;
	struct ir_sequent described;
	const struct ir_term *original = ir_inferred_claim_view(source->inferred, query.rows, &described) &&
		ir_datatype_schemas_type_view(adapter->rules, &described, NULL)
		? ir_inferred_term(source->inferred, query.rows, &described)
		: ir_elaboration_prove_exact(source, query.rows);
	const struct ir_term *rows = original ? ir_elaboration_native(source, verifier->proof_weaken, 2,
		(const struct ir_term *[]){original, context}) : NULL;
	const struct ir_term *class = ir_elaboration_apply(source, adapter->rules->schemas_class, 2,
		(const struct ir_term *[]){bound, signature});
	rows = rows && class ? ir_elaboration_native(source, verifier->proof_claim, 5,
		(const struct ir_term *[]){rows, verifier->sorts[IR_LOCAL], judgement.subject, schemas, class}) : NULL;
	/* The original producer remains a dependency. A proposed premise may need
	 * a substitution rather than weakening; its exact claim then fails and the
	 * common logical alternative reconstructs the requested schemas normally. */
	producer = descriptor ? descriptor : context;
	*proposal = rows ? ir_elaboration_native(source, verifier->proof_require, 2,
		(const struct ir_term *[]){producer, rows}) : NULL;
	const struct ir_term *captures;
	if (*proposal && adapter->maps && ir_datatype_captured_schemas_view(data, schemas, &captures, NULL) &&
		captures != data->captures_empty) {
		const struct ir_term *specialized = original ? ir_elaboration_apply(source, adapter->specialize, 5,
			(const struct ir_term *[]){context, environment, family, producer, original}) : NULL;
		*proposal = specialized ? ir_elaboration_apply(source, source->attempt, 2,
			(const struct ir_term *[]){specialized, *proposal}) : NULL;
	}
	return *proposal ? 1 : -1;
}

static const struct ir_term *schemas_reconstruct(struct ir_elaboration_datatype *adapter,
	const struct ir_term *context, const struct ir_term *environment, const struct ir_term *family)
{
	struct ir_elaboration *source = adapter->source;
	const struct ir_term *bound, *indices, *schemas;
	if (!ir_datatype_family_view(adapter->rules->data, family, NULL, &bound, &indices, &schemas)) return NULL;
	if (indices != adapter->rules->data->indices_empty) {
		const struct ir_term *plain = schemas;
		ir_datatype_captured_schemas_view(adapter->rules->data, schemas, NULL, &plain);
		if (ir_datatype_relation_schemas_view(adapter->rules->data, plain, NULL)) {
			indices = ir_conversion_request(source->conversion, indices);
			if (!indices) return NULL;
		}
		const struct ir_term *signature = ir_elaboration_apply(source, adapter->signature, 4,
			(const struct ir_term *[]){context, environment, indices, bound});
		return signature ? ir_elaboration_apply(source, adapter->rows_signature, 4,
			(const struct ir_term *[]){context, environment, schemas, signature}) : NULL;
	}
	const struct ir_term *formed = ir_elaboration_context(source, context, environment, bound);
	formed = ir_elaboration_apply(source, source->as_domain, 1, &formed);
	return formed ? ir_elaboration_apply(source, adapter->rows_bound, 4,
		(const struct ir_term *[]){context, environment, schemas, formed}) : NULL;
}

const struct ir_term *ir_elaboration_datatype_schemas_request(struct ir_elaboration_datatype *adapter,
	const struct ir_term *context, const struct ir_term *environment, const struct ir_term *family)
{
	const struct ir_term *fallback = schemas_reconstruct(adapter, context, environment, family), *proposal;
	if (!fallback) return NULL;
	int found = existing_schemas(adapter, context, environment, family, &proposal);
	if (found < 0) return NULL;
	return found ? ir_elaboration_apply(adapter->source, adapter->source->attempt, 2,
		(const struct ir_term *[]){proposal, fallback}) : fallback;
}

static const struct ir_term *schemas_from_signature(struct ir_elaboration_datatype *adapter,
	const struct ir_term *context, const struct ir_term *environment, const struct ir_term *schemas,
	const struct ir_term *signature)
{
	struct ir_elaboration *source = adapter->source;
	struct ir_datatypes *data = adapter->rules->data;
	const struct ir_term *captures, *nested, *original;
	if (ir_datatype_captured_schemas_view(data, schemas, &captures, &nested)) {
		if (!adapter->declaration) return NULL;
		const struct ir_term *rows = schemas_from_signature(adapter, context, environment, nested, signature);
		const struct ir_term *values = ir_elaboration_apply(source, adapter->declaration->captures, 3,
			(const struct ir_term *[]){context, environment, captures});
		return rows && values ? ir_elaboration_native(source, adapter->rules->capture, 2,
			(const struct ir_term *[]){rows, values}) : NULL;
	}
	/* A scoped recipe needs its retained source/boundary evidence. Delegate
	 * its own judgement to ordinary fact lookup/owner dispatch rather than
	 * erasing the recipe into an unrelated collection of ordinary rows. */
	if (ir_datatype_scoped_relation_schemas_view(data, schemas, NULL))
		return ir_elaboration_context(source, context, environment, schemas);
	const struct ir_term *plain = ir_datatype_schema_rows(data, schemas);
	if (!plain) return NULL;
	int relational = ir_datatype_relation_schemas_view(data, schemas, &original);
	if (relational) plain = ir_conversion_request(source->conversion, plain);
	const struct ir_term *rows = signature && plain ? ir_elaboration_apply(source, adapter->schemas, 3,
		(const struct ir_term *[]){environment, signature, plain}) : NULL;
	if (!rows || !relational) return rows;
	const struct ir_term *original_signature;
	if (!ir_datatype_family_view(data, original, NULL, NULL, &original_signature, NULL)) return NULL;
	const struct ir_term *code = ir_datatype_code(data, original, data->indices_empty);
	code = code ? ir_elaboration_context(source, context, environment, code) : NULL;
	/* A reused unindexed code may already be a checked universe VALUE.
	 * The shared adapter restores its TYPE judgement through native evidence. */
	code = code ? ir_elaboration_apply(source,
		original_signature == data->indices_empty ? source->as_domain : source->as_value, 1, &code) : NULL;
	return code ? ir_elaboration_native(source, adapter->rules->relation_schemas, 3,
		(const struct ir_term *[]){code, rows, original}) : NULL;
}

/* Computed descriptions may carry an explicit common-engine normalization
 * task. Unwrapping its result is descriptive; native premises still check all
 * domains, rows and the original code before admitting a recipe. */
static int metadata_ready(struct ir_elaboration *source, const struct ir_term *operand, const struct ir_term **term)
{
	if (ir_conversion_normal(source->conversion, operand, term)) return 1;
	const struct ir_term *head;
	if (ir_spine(operand, 1, &head, NULL) && head == source->conversion->normalize) return 0;
	*term = operand; return 1;
}

static const struct ir_term *schemas_from_bound(struct ir_elaboration_datatype *adapter,
	const struct ir_term *context, const struct ir_term *environment, const struct ir_term *schemas,
	const struct ir_term *formed)
{
	struct ir_elaboration *source = adapter->source;
	struct ir_sequent bound, gamma;
	if (!ir_inferred_view(source->inferred, formed, NULL, &bound) || bound.kind != IR_VALUE_TYPE ||
		!ir_universe_level(bound.subject, NULL) || !ir_inferred_view(source->inferred, context, NULL, &gamma) ||
		gamma.kind != IR_CONTEXT || ir_alpha_equal(gamma.subject, bound.context) != 1) return NULL;
	const struct ir_term *signature = ir_elaboration_native(source, adapter->rules->signature, 1, &formed);
	return signature ? schemas_from_signature(adapter, context, environment, schemas, signature) : NULL;
}

static int synthesize(void *state, struct ir_elaboration *source,
	const struct ir_elaboration_input *input, const struct ir_term **out)
{
	struct ir_elaboration_datatype *adapter = state;
	if (adapter->match) {
		int action = ir_elaboration_match_synthesize(adapter->match, input, out);
		if (action) return action;
	}
	if (adapter->declaration) {
		int action = ir_elaboration_declaration_synthesize(adapter->declaration, input, out);
		if (action) return action;
	}
	if (adapter->induction) {
		int action = ir_elaboration_induction_synthesize(adapter->induction, input, out);
		if (action) return action;
	}
	struct ir_datatypes *data = adapter->rules->data;
	const struct ir_term *family, *indices, *seal, *bound, *signature, *schemas, *label, *arguments;
	const struct ir_term *path_head, *path[3];
	if (adapter->actions && ir_spine(input->term, 3, &path_head, path) && path_head == data->constructor_path) {
		const struct ir_term *application = ir_datatype_constructor(data, path[0], path[1]);
		application = application ? ir_hott_act(adapter->actions->boundaries->hott->hott, application) : NULL;
		application = application ? ir_datatype_apply_arguments(data, application, path[2]) : NULL;
		const struct ir_term *task = application ? ir_elaboration_context(source, input->context, input->environment, application) : NULL;
		task = task ? ir_elaboration_apply(source, source->as_computation, 1, &task) : NULL;
		*out = task ? ir_elaboration_apply(source, adapter->path_finish, 2,
			(const struct ir_term *[]){input->term, task}) : NULL;
		return *out ? 1 : -1;
	}
	if (ir_datatype_value_view(data, input->term, &family, &label, &arguments)) {
		const struct ir_term *application = ir_datatype_constructor(data, family, label);
		application = application ? ir_datatype_apply_arguments(data, application, arguments) : NULL;
		const struct ir_term *child = application ? ir_elaboration_context(source, input->context, input->environment, application) : NULL;
		*out = child ? ir_elaboration_apply(source, adapter->value_finish, 2,
			(const struct ir_term *[]){input->term, child}) : NULL;
		return *out ? 1 : -1;
	}
	if (ir_datatype_constructor_view(data, input->term, &family, &label)) {
		if (!ir_datatype_family_view(data, family, &seal, NULL, NULL, NULL)) return -1;
		const struct ir_term *rows = ir_elaboration_datatype_schemas_request(adapter, input->context, input->environment, family);
		*out = rows ? ir_elaboration_apply(source, adapter->constructor_rows, 5,
			(const struct ir_term *[]){input->context, input->environment, seal, label, rows}) : NULL;
		return *out ? 1 : -1;
	}
	const struct ir_term *code_head, *code_parts[2];
	int is_code = ir_spine(input->term, 2, &code_head, code_parts) && code_head == data->code;
	if (is_code || ir_datatype_type_view(data, input->term, &family, &indices)) {
		if (is_code) { family = code_parts[0]; indices = code_parts[1]; }
		if (!ir_datatype_family_view(data, family, &seal, &bound, &signature, &schemas)) return -1;
		if (is_code || signature != data->indices_empty) {
			/* A fiber/prefix applies the same declared code. Reuse an existing
			 * checked binding through ordinary source lookup and native weakening. */
			if (!is_code || indices != data->indices_empty) {
				const struct ir_term *base = ir_datatype_code(data, family, data->indices_empty);
				const struct ir_term *request = base ? ir_elaboration_context(source, input->context, input->environment, base) : NULL;
				request = request ? ir_elaboration_apply(source, source->as_value, 1, &request) : NULL;
				const struct ir_term *task = request ? ir_elaboration_apply(source, adapter->code_apply, 4,
					(const struct ir_term *[]){input->context, input->environment, indices, request}) : NULL;
				*out = task ? ir_elaboration_apply(source, is_code ? source->as_value : source->as_domain, 1, &task) : NULL;
				return *out ? 1 : -1;
			}
			const struct ir_term *rows = ir_elaboration_datatype_schemas_request(adapter, input->context, input->environment, family);
			const struct ir_term *task = rows ? ir_elaboration_apply(source, adapter->code_rows, 5,
				(const struct ir_term *[]){input->context, input->environment, seal, indices, rows}) : NULL;
			*out = task ? ir_elaboration_apply(source, is_code ? source->as_value : source->as_domain, 1, &task) : NULL;
			return *out ? 1 : -1;
		}
	} else return 0;
	if (indices != data->indices_empty ||
		!ir_datatype_family_view(data, family, &seal, &bound, &signature, &schemas) ||
		signature != data->indices_empty) return -1;
	const struct ir_term *rows = ir_elaboration_datatype_schemas_request(adapter,
		input->context, input->environment, family);
	*out = rows ? ir_elaboration_native(source, adapter->rules->type, 2,
		(const struct ir_term *[]){rows, seal}) : NULL;
	return *out ? 1 : -1;
}

static int reduce(void *state, struct ir_graph *graph, const struct ir_term *term, struct ir_reduction *out)
{
	struct ir_elaboration_datatype *adapter = state;
	int specialization = ir_elaboration_datatype_specialize_reduce(adapter, graph, term, out);
	if (specialization) return specialization;
	if (adapter->match) {
		int action = ir_elaboration_match_reduce(adapter->match, graph, term, out);
		if (action) return action;
	}
	if (adapter->declaration) {
		int action = ir_elaboration_declaration_reduce(adapter->declaration, graph, term, out);
		if (action) return action;
	}
	if (adapter->induction) {
		int action = ir_elaboration_induction_reduce(adapter->induction, graph, term, out);
		if (action) return action;
	}
	struct ir_elaboration *source = adapter->source;
	struct ir_verifier *verifier = source->inferred->verifier;
	struct ir_datatypes *data = adapter->rules->data;
	const struct ir_term *head, *a[5], *certificate;
	struct ir_sequent sequent;
	if (ir_spine(term, 4, &head, a) && head == adapter->signature) {
		const struct ir_term *signature;
		if (!metadata_ready(source, a[2], &signature)) { out->argument = 2; return 2; }
		if (signature == data->indices_empty) {
			const struct ir_term *bound = ir_elaboration_context(source, a[0], a[1], a[3]);
			bound = bound ? ir_elaboration_apply(source, source->as_domain, 1, &bound) : NULL;
			out->term = bound ? ir_elaboration_native(source, adapter->rules->signature, 1, &bound) : NULL;
		} else {
			const struct ir_term *domain;
			if (!ir_datatype_indices_view(data, signature, &domain, NULL, NULL, NULL) &&
				!ir_pi_view(adapter->pi->pi, signature, &domain, NULL, NULL)) return -1;
			const struct ir_term *formed = ir_elaboration_context(source, a[0], a[1], domain);
			formed = formed ? ir_elaboration_apply(source, source->as_domain, 1, &formed) : NULL;
			out->term = formed ? ir_elaboration_apply(source, adapter->index_domain, 5,
				(const struct ir_term *[]){a[0], a[1], signature, a[3], formed}) : NULL;
		}
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 5, &head, a) && head == adapter->index_domain) {
		const struct ir_term *bound, *tail;
		const struct ir_object *original;
		if (!ir_inferred_view(source->inferred, a[4], NULL, &sequent)) { out->argument = 4; return 2; }
		if (sequent.kind != IR_VALUE_TYPE) return -1;
		if (ir_datatype_indices_view(data, a[2], NULL, &bound, &original, &tail)) {
			if (ir_alpha_equal(bound, sequent.classifier) != 1) return -1;
		} else if (!ir_pi_view(adapter->pi->pi, a[2], NULL, &original, &tail)) return -1;
		const struct ir_object *fresh = ir_object_create(graph, IR_BINDER, original->owner, original->payload);
		const struct ir_term *key = fresh ? ir_reference(graph, fresh) : NULL;
		tail = key ? ir_substitute(graph, tail, 1, &(struct ir_binding){original, key}) : NULL;
		const struct ir_term *context = key ? ir_elaboration_native(source, verifier->proof_context_extend, 3,
			(const struct ir_term *[]){a[0], a[4], key}) : NULL;
		const struct ir_term *rest = context && tail ? ir_elaboration_apply(source, adapter->signature, 4,
			(const struct ir_term *[]){context, a[1], tail, a[3]}) : NULL;
		out->term = rest ? ir_elaboration_native(source, adapter->rules->signature_push, 3,
			(const struct ir_term *[]){a[4], rest, key}) : NULL;
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 4, &head, a) && head == adapter->rows_signature) {
		if (!ir_inferred_view(source->inferred, a[3], NULL, &sequent)) { out->argument = 3; return 2; }
		if (!ir_datatype_signature_view(adapter->rules, &sequent, NULL)) return -1;
		out->term = schemas_from_signature(adapter, a[0], a[1], a[2], a[3]); return out->term ? 1 : -1;
	}
	if (ir_spine(term, 5, &head, a) && head == adapter->code_rows) {
		if (!ir_inferred_view(source->inferred, a[4], NULL, &sequent)) { out->argument = 4; return 2; }
		const struct ir_term *code = ir_elaboration_native(source, adapter->rules->code, 2,
			(const struct ir_term *[]){a[4], a[2]});
		out->term = code ? ir_elaboration_apply(source, adapter->code_apply, 4,
			(const struct ir_term *[]){a[0], a[1], a[3], code}) : NULL;
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 4, &head, a) && head == adapter->code_apply) {
		if (!ir_inferred_view(source->inferred, a[3], NULL, &sequent)) { out->argument = 3; return 2; }
		if (sequent.kind != IR_VALUE) return -1;
		if (a[2] == data->indices_empty) { out->term = a[3]; return 1; }
		const struct ir_term *application = ir_datatype_code_apply(data, adapter->cbpv->cbpv, sequent.subject, a[2]);
		const struct ir_term *environment = ir_elaboration_binding(source, a[1], sequent.subject, a[3]);
		out->term = application && environment ? ir_elaboration_context(source, a[0], environment, application) : NULL;
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 5, &head, a) && head == adapter->constructor_rows) {
		struct ir_sequent context;
		if (!ir_inferred_view(source->inferred, a[4], &certificate, &sequent)) { out->argument = 4; return 2; }
		if (!ir_datatype_schemas_type_view(adapter->rules, &sequent, NULL) ||
			!ir_inferred_view(source->inferred, a[0], NULL, &context) || context.kind != IR_CONTEXT ||
			ir_alpha_equal(context.subject, sequent.context) != 1) return -1;
		const struct ir_term *formed = ir_elaboration_native(source, adapter->rules->constructor_type, 3,
			(const struct ir_term *[]){a[4], a[2], a[3]});
		out->term = formed ? ir_elaboration_native(source, adapter->rules->constructor, 4,
			(const struct ir_term *[]){a[4], formed, a[2], a[3]}) : NULL;
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 5, &head, a) && head == adapter->constructor_domain) {
		const struct ir_term *family, *seal, *bound, *type_bound, *schemas, *body, *code_head, *code_parts[2];
		const struct ir_object *self;
		struct ir_sequent list;
		if (!ir_inferred_view(source->inferred, a[4], NULL, &sequent)) { out->argument = 4; return 2; }
		int is_code = ir_spine(sequent.subject, 2, &code_head, code_parts) && code_head == data->code;
		if (is_code) family = code_parts[0];
		if (sequent.kind != IR_VALUE || !ir_inferred_view(source->inferred, a[3], NULL, &list) ||
			!ir_same_context(&sequent, &list) || !ir_datatype_schemas_type_view(adapter->rules, &list, &bound) ||
			(!is_code && !ir_datatype_type_view(data, sequent.subject, &family, NULL)) ||
			!ir_datatype_family_view(data, family, &seal, &type_bound, NULL, &schemas) ||
			bound != type_bound || ir_alpha_equal(schemas, list.subject) != 1 ||
			ir_datatype_schema_lookup(data, schemas, a[2], &self, &body) != 1) return -1;
		body = ir_substitute(graph, body, 1, &(struct ir_binding){self, sequent.subject});
		const struct ir_term *environment = ir_elaboration_binding(source, a[1], sequent.subject, a[4]);
		const struct ir_term *child = body && environment ? ir_elaboration_normalized_context(source, a[0], environment, body) : NULL;
		child = child ? ir_elaboration_apply(source, source->as_type, 1, &child) : NULL;
		out->term = child ? ir_elaboration_native(source, adapter->rules->constructor, 4,
			(const struct ir_term *[]){a[3], child, seal, a[2]}) : NULL;
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 5, &head, a) && head == adapter->bound) {
		if (!ir_inferred_view(source->inferred, a[4], &certificate, &sequent)) { out->argument = 4; return 2; }
		const struct ir_term *task = schemas_from_bound(adapter, a[0], a[1], a[3], a[4]);
		out->term = task ? ir_elaboration_native(source, adapter->rules->type, 2, (const struct ir_term *[]){task, a[2]}) : NULL;
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 4, &head, a) && head == adapter->rows_bound) {
		if (!ir_inferred_view(source->inferred, a[0], NULL, NULL)) { out->argument = 0; return 2; }
		if (!ir_inferred_view(source->inferred, a[3], NULL, NULL)) { out->argument = 3; return 2; }
		out->term = schemas_from_bound(adapter, a[0], a[1], a[2], a[3]); return out->term ? 1 : -1;
	}
	if (ir_spine(term, 3, &head, a) && head == adapter->schemas) {
		const struct ir_term *bound, *schemas;
		if (!ir_inferred_view(source->inferred, a[1], &certificate, &sequent)) { out->argument = 1; return 2; }
		if (!ir_datatype_signature_view(adapter->rules, &sequent, &bound)) return -1;
		if (!metadata_ready(source, a[2], &schemas)) { out->argument = 2; return 2; }
		if (schemas == data->schemas_empty) {
			out->term = ir_elaboration_native(source, adapter->rules->schemas_empty, 1, &a[1]);
			return out->term ? 1 : -1;
		}
		const struct ir_term *row, *tail, *label, *self;
		if (!ir_datatype_schemas_view(data, schemas, &row, &tail)) return -1;
		const struct ir_term *child = ir_elaboration_datatype_schema_body(adapter, a[0], a[1], row, &label, &self);
		const struct ir_term *row_task = child ? ir_elaboration_apply(source, adapter->body, 4,
			(const struct ir_term *[]){a[1], label, self, child}) : NULL;
		const struct ir_term *tail_task = ir_elaboration_apply(source, adapter->schemas, 3,
			(const struct ir_term *[]){a[0], a[1], tail});
		out->term = row_task && tail_task ? ir_elaboration_native(source, adapter->rules->schemas_push, 2,
			(const struct ir_term *[]){row_task, tail_task}) : NULL;
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 4, &head, a) && head == adapter->body) {
		if (!ir_inferred_view(source->inferred, a[3], NULL, &sequent)) { out->argument = 3; return 2; }
		if (!ir_inferred_view(source->inferred, a[0], NULL, NULL)) return -1;
		const struct ir_term *formed = a[3];
		if (sequent.kind == IR_VALUE_TYPE)
			formed = ir_elaboration_native(source, adapter->cbpv->f, 3,
				(const struct ir_term *[]){formed, adapter->cbpv->cbpv->total, adapter->cbpv->cbpv->empty_effects});
		else if (sequent.kind != IR_COMPUTATION_TYPE) return -1;
		out->term = formed ? ir_elaboration_native(source, adapter->rules->schema, 4,
			(const struct ir_term *[]){a[0], formed, a[1], a[2]}) : NULL;
		return out->term ? 1 : -1;
	}
	if (!ir_spine(term, 2, &head, a)) return 0;
	if (head == adapter->path_finish) {
		const struct ir_term *parts[3];
		if (!ir_inferred_view(source->inferred, a[1], &certificate, &sequent)) { out->argument = 1; return 2; }
		if (sequent.kind != IR_COMPUTATION || !ir_cbpv_total_f(adapter->cbpv->cbpv, sequent.classifier, parts)) return -1;
		const struct ir_term *value = ir_elaboration_native(source, adapter->cbpv->extract, 1, &a[1]);
		out->term = value ? ir_elaboration_native(source, adapter->actions->path, 2,
			(const struct ir_term *[]){value, a[0]}) : NULL;
		return out->term ? 1 : -1;
	}
	if (head == adapter->value_finish) {
		const struct ir_term *parts[3], *family, *label, *arguments, *original_family, *old_seal, *seal;
		if (!ir_inferred_view(source->inferred, a[1], &certificate, &sequent)) { out->argument = 1; return 2; }
		if (sequent.kind != IR_COMPUTATION || !ir_cbpv_total_f(adapter->cbpv->cbpv, sequent.classifier, parts) ||
			!ir_datatype_type_view(data, parts[2], &family, NULL) ||
			!ir_datatype_value_view(data, a[0], &original_family, &label, &arguments) ||
			!ir_datatype_family_view(data, original_family, &old_seal, NULL, NULL, NULL) ||
			!ir_datatype_family_view(data, family, &seal, NULL, NULL, NULL) || seal != old_seal) return -1;
		const struct ir_term *value = ir_elaboration_native(source, source->conversion->proof_head, 1, &a[1]);
		value = value ? ir_elaboration_native(source, adapter->cbpv->extract, 1, &value) : NULL;
		value = value ? ir_elaboration_native(source, source->conversion->proof_step, 1, &value) : NULL;
		value = value ? ir_elaboration_native(source, adapter->rules->value_family, 1, &value) : NULL;
		const struct ir_term *expected = ir_datatype_value(data, family, label, arguments);
		out->term = value && expected ? ir_elaboration_native(source, verifier->proof_claim, 5,
			(const struct ir_term *[]){value, verifier->sorts[IR_VALUE], sequent.context, expected, parts[2]}) : NULL;
		return out->term ? 1 : -1;
	}
	return 0;
}

int ir_elaboration_datatype_init(struct ir_elaboration_datatype *adapter, struct ir_elaboration *source,
	struct ir_datatype_verifier *rules, struct ir_pi_verifier *pi, struct ir_cbpv_verifier *cbpv)
{
	if (source->inferred->verifier != rules->verifier || source->conversion != rules->conversion ||
		pi->conversion != rules->conversion || cbpv->conversion != rules->conversion ||
		pi->pi != rules->pi || cbpv->cbpv != rules->cbpv) return 0;
	*adapter = (struct ir_elaboration_datatype){.source = source, .rules = rules, .pi = pi, .cbpv = cbpv};
	adapter->bound = ir_stage_symbol(rules->data->language, IR_STAGE_DATA_BOUND);
	adapter->schemas = ir_stage_symbol(rules->data->language, IR_STAGE_DATA_SCHEMAS);
	adapter->body = ir_stage_symbol(rules->data->language, IR_STAGE_DATA_BODY);
	adapter->rows_bound = ir_stage_symbol(rules->data->language, IR_STAGE_DATA_ROWS_BOUND);
	adapter->constructor_rows = ir_stage_symbol(rules->data->language, IR_STAGE_DATA_CONSTRUCTOR_ROWS);
	adapter->constructor_domain = ir_stage_symbol(rules->data->language, IR_STAGE_DATA_CONSTRUCTOR_DOMAIN);
	adapter->value_finish = ir_stage_symbol(rules->data->language, IR_STAGE_DATA_VALUE_FINISH);
	adapter->path_finish = ir_stage_symbol(rules->data->language, IR_STAGE_DATA_PATH_FINISH);
	adapter->signature = ir_stage_symbol(rules->data->language, IR_STAGE_DATA_SIGNATURE);
	adapter->index_domain = ir_stage_symbol(rules->data->language, IR_STAGE_DATA_INDEX_DOMAIN);
	adapter->rows_signature = ir_stage_symbol(rules->data->language, IR_STAGE_DATA_ROWS_SIGNATURE);
	adapter->code_rows = ir_stage_symbol(rules->data->language, IR_STAGE_DATA_CODE_ROWS);
	adapter->code_apply = ir_stage_symbol(rules->data->language, IR_STAGE_DATA_CODE_APPLY);
	adapter->specialize = ir_stage_symbol(rules->data->language, IR_STAGE_DATA_SCHEMA_SPECIALIZE);
	return adapter->bound && adapter->schemas && adapter->body &&
		adapter->rows_bound && adapter->constructor_rows && adapter->constructor_domain && adapter->value_finish && adapter->path_finish &&
		adapter->signature && adapter->index_domain && adapter->rows_signature && adapter->code_rows && adapter->code_apply && adapter->specialize &&
		ir_elaboration_owner(source, (struct ir_elaboration_owner){.owner = rules->data->type->as.reference->owner,
			.state = adapter, .synthesize = synthesize, .code_inputs = code_inputs, .action = ir_elaboration_datatype_act,
			.hint = ir_elaboration_match_hint, .check = ir_elaboration_match_check,
			.check_first = ir_elaboration_match_check_first});
}

struct ir_rule ir_elaboration_datatype_rule(struct ir_elaboration_datatype *adapter)
{
	return (struct ir_rule){ir_stage_owner(IR_STAGE_DOMAIN_DATATYPE), adapter, reduce};
}
