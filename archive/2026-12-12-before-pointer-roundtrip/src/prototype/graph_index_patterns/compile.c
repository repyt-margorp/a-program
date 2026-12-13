#include "compile.h"
#include "../descriptor_subject/import_references/reconstruction/source_rebuild.h"
#include "memory.h"
#include "stage_symbols.h"
#include "store.h"
#include "declaration.h"

#include <stdlib.h>
#include <string.h>


static const struct ir_term *apply(struct ir_compiler *c, const struct ir_term *operation,
	size_t count, const struct ir_term *const *arguments)
{
	return ir_elaboration_apply(c->source, operation, count, arguments);
}

static const struct ir_term *label(struct ir_compiler *c, const char *name, size_t length)
{
	return ir_label(c->scalars, IR_LABEL_COMPILE, name, length);
}

static const char *label_view(struct ir_compiler *c, const struct ir_term *term)
{
	if (term == c->source->empty) return NULL;
	return ir_label_view(term, IR_LABEL_COMPILE);
}

static int row(struct ir_compiler *c, const struct ir_term *term, struct ir_statement *statement,
	uint64_t *flags, const struct ir_term **origin)
{
	const struct ir_term *head, *fields[6]; uint64_t kind;
	int legacy = ir_spine(term, 5, &head, fields) &&
		head == ir_stage_symbol(c->source->inferred->verifier->language, IR_STAGE_COMPILATION_STATEMENT_LEGACY);
	if (legacy) fields[5] = c->source->empty;
	if ((!legacy && (!ir_spine(term, 6, &head, fields) || head != c->statement)) || !ir_u64_view(fields[0], &kind) ||
		kind > IR_REQUIRED || !ir_u64_view(fields[2], flags) || *flags > 3) return 0;
	const char *name = label_view(c, fields[1]);
	if ((kind == IR_DEFINITION) != (name != NULL) || (kind != IR_DEFINITION && fields[1] != c->source->empty)) return 0;
	int checking = kind == IR_EXPECTATION || kind == IR_ASSURANCE;
	if (checking == (fields[4] == c->source->empty)) return 0;
	if (fields[5] != c->source->empty && (kind != IR_DEFINITION || !ir_declaration_view(fields[5]))) return 0;
	if (origin) *origin = fields[5];
	*statement = (struct ir_statement){(enum ir_statement_kind)kind, name, fields[3], checking ? fields[4] : NULL}; return 1;
}

static int pop(struct ir_compiler *c, const struct ir_term *list, const struct ir_term **fields)
{
	const struct ir_term *head;
	return ir_spine(list, 2, &head, fields) && head == c->entry;
}

static const struct ir_term *request(struct ir_compiler *c, const struct ir_statement *s,
	uint64_t flags, const struct ir_term *environment, const struct ir_term *tail)
{
	struct ir_elaboration *source = c->source;
	struct ir_verifier *v = source->inferred->verifier;
	int checking = s->kind == IR_EXPECTATION || s->kind == IR_ASSURANCE;
	if (checking && (flags & 1)) {
		const struct ir_term *obligation = ir_inferred_obligation(source->inferred, s);
		return obligation ? ir_elaboration_prove(source, obligation) : NULL;
	}
	if (s->kind == IR_EXPECTATION)
		return apply(c, source->assert, 4, (const struct ir_term *[]){v->proof_empty_context, environment, s->term, s->type});
	if (s->kind == IR_ASSURANCE) return NULL;
	struct ir_statement next; uint64_t next_flags;
	const struct ir_term *entry[2];
	if (s->kind == IR_DEFINITION && !flags && pop(c, tail, entry) && row(c, entry[0], &next, &next_flags, NULL) &&
		next.kind == IR_EXPECTATION && !next_flags && next.term == s->term) {
		int first = ir_elaboration_check_first(source, s->term);
		if (first < 0) return NULL;
		if (first) {
			const struct ir_term *context = ir_elaboration_prove(source, v->proof_empty_context);
			const struct ir_term *expected = context ? ir_elaboration_context(source, context, environment, next.type) : NULL;
			expected = expected ? apply(c, source->as_type, 1, &expected) : NULL;
			return expected ? apply(c, source->definition_check, 4,
				(const struct ir_term *[]){context, environment, s->term, expected}) : NULL;
		}
	}
	return ir_elaboration_request(source, v->proof_empty_context, environment, s->term);
}

static int conclude(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)premises;
	struct ir_compiler *c = state;
	const struct ir_term *cursor = arguments[0], *list[2], *batch = verifier->proof_empty_context;
	struct ir_statement statement; uint64_t flags;
	/* One native DAG shares common proof premises. The batch is derived from
	 * this exact task, never supplied as an unchecked validation receipt. */
	while (cursor != c->source->empty) {
		if (!pop(c, cursor, list) || !row(c, list[0], &statement, &flags, NULL)) return 0;
		if ((flags & 1) && ir_inferred_view(c->source->inferred, statement.term, NULL, NULL)) {
			const struct ir_term *obligation = ir_inferred_obligation(c->source->inferred, &statement);
			if (!obligation) return 0;
			batch = ir_proof(verifier, verifier->proof_require, 2,
				(const struct ir_term *[]){obligation, batch});
			if (!batch) return -1;
		}
		cursor = list[1];
	}
	const struct ir_term *checked = ir_application(verifier->language->graph, verifier->check, batch);
	conclusion->computation = checked ? apply(c, c->retained, 3,
		(const struct ir_term *[]){arguments[0], arguments[1], checked}) : NULL;
	return conclusion->computation ? 2 : -1;
}

static int reduce(void *state, struct ir_graph *graph, const struct ir_term *term, struct ir_reduction *out)
{
	struct ir_compiler *c = state;
	struct ir_elaboration *source = c->source;
	struct ir_verifier *v = source->inferred->verifier;
	const struct ir_term *head, *a[6], *list[2];
	struct ir_statement statement; uint64_t flags;
	if (ir_spine(term, 3, &head, a) && head == c->retained) {
		struct ir_sequent checked;
		if (!ir_sequent_view(v, a[2], &checked)) { out->argument = 2; return 2; }
		if (checked.kind != IR_CONTEXT || checked.context != v->empty_context ||
			checked.subject != v->empty_context || checked.classifier != v->no_classifier) return -1;
		out->term = apply(c, c->next, 4,
			(const struct ir_term *[]){a[0], a[0], a[1], source->empty});
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 4, &head, a) && head == c->next) {
		if (a[1] == source->empty) {
			const struct ir_term *classifier = apply(c, c->result, 1, a);
			out->term = classifier ? ir_sequent_term(v, &(struct ir_sequent){IR_DATA, v->empty_context, a[3], classifier}) : NULL;
		} else {
			if (!pop(c, a[1], list) || !row(c, list[0], &statement, &flags, NULL)) return -1;
			struct ir_sequent retained;
			/* The preceding batch checked all retained descriptor claims.
			 * Publication still retains their exact original certificates. */
			if ((flags & 1) && ir_inferred_view(source->inferred, statement.term, NULL, &retained)) {
				if (ir_verifier_exportable(v, statement.term) != 1) return -1;
				const struct ir_term *checked = ir_sequent_term(v, &retained);
				out->term = checked ? apply(c, c->admit, 6,
					(const struct ir_term *[]){a[0], a[1], a[2], a[3], statement.term, checked}) : NULL;
				return out->term ? 1 : -1;
			}
			const struct ir_term *work = request(c, &statement, flags, a[2], list[1]);
			out->term = work ? apply(c, c->synth, 5, (const struct ir_term *[]){a[0], a[1], a[2], a[3], work}) : NULL;
		}
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 5, &head, a) && head == c->synth) {
		if (!ir_inferred_view(source->inferred, a[4], NULL, NULL)) { out->argument = 4; return 2; }
		/* Generated native evidence cannot depend on certificate programs. */
		if (ir_verifier_exportable(v, a[4]) != 1) return -1;
		const struct ir_term *claim = ir_inferred_claim(source->inferred, a[4]);
		const struct ir_term *check = claim ? ir_application(graph, v->check, claim) : NULL;
		out->term = check ? apply(c, c->admit, 6, (const struct ir_term *[]){a[0], a[1], a[2], a[3], a[4], check}) : NULL;
		return out->term ? 1 : -1;
	}
	if (!ir_spine(term, 6, &head, a) || head != c->admit) return 0;
	struct ir_sequent sequent;
	if (!ir_sequent_view(v, a[5], &sequent)) { out->argument = 5; return 2; }
	const struct ir_term *origin;
	if (sequent.context != v->empty_context || !pop(c, a[1], list) || !row(c, list[0], &statement, &flags, &origin)) return -1;
	const struct ir_term *payload = a[4], *classifier = sequent.classifier;
	if (flags & 1) {
		struct ir_sequent original;
		if (!ir_inferred_view(source->inferred, statement.term, NULL, &original)) return -1;
		payload = statement.term; classifier = statement.type ? statement.type : original.classifier;
	}
	const struct ir_term *bound = payload, *retained_origin;
	int named = ir_inferred_binding_view(source->inferred, payload, &retained_origin, NULL);
	if (origin != source->empty) {
		if (named && origin != retained_origin) return -1;
		if (!named) bound = ir_inferred_binding(source->inferred, payload, origin);
		if (!bound) return -2;
		if (!(flags & 1)) payload = bound;
	}
	enum ir_statement_kind kind = statement.kind;
	if (kind == IR_DEFINITION && (flags & 2)) kind = IR_REQUIRED;
	/* An imported expectation is a checked dependency fact. Its authored
	 * source occurrence belongs to the provider, not the importing module. */
	if (kind == IR_EXPECTATION && (flags & 2)) kind = IR_ASSURANCE;
	const struct ir_term *name = kind == IR_DEFINITION ? label(c, statement.name, strlen(statement.name)) : source->empty;
	const struct ir_term *number = ir_u64(c->scalars, kind);
	const struct ir_term *output = name && number ? apply(c, c->output_row, 4, (const struct ir_term *[]){number, name, payload, classifier}) : NULL;
	const struct ir_term *accumulator = output ? apply(c, c->entry, 2, (const struct ir_term *[]){output, a[3]}) : NULL;
	int bind = statement.kind == IR_DEFINITION || (statement.kind == IR_REQUIRED && named);
	const struct ir_term *environment = bind ? ir_elaboration_binding(source, a[2], statement.term, bound) : a[2];
	out->term = accumulator && environment ? apply(c, c->next, 4, (const struct ir_term *[]){a[0], list[1], environment, accumulator}) : NULL;
	return out->term ? 1 : -1;
}

int ir_compiler_init(struct ir_compiler *c, struct ir_elaboration *source, struct ir_scalars *scalars,
	size_t count, const struct ir_rule *rules)
{
	*c = (struct ir_compiler){.source = source, .scalars = scalars};
	struct ir_verifier *v = source->inferred->verifier;
	if (!scalars || scalars->language != v->language || v->active || (count && !rules)) return 0;
	c->statement = ir_stage_symbol(v->language, IR_STAGE_COMPILATION_STATEMENT);
	c->entry = ir_stage_symbol(v->language, IR_STAGE_COMPILATION_ENTRY);
	c->output_row = ir_stage_symbol(v->language, IR_STAGE_COMPILED_STATEMENT);
	c->result = ir_stage_symbol(v->language, IR_STAGE_COMPILED_MODULE);
	c->policy = ir_stage_symbol(v->language, IR_STAGE_SOURCE_POLICY);
	c->next = ir_stage_symbol(v->language, IR_STAGE_COMPILE_NEXT);
	c->retained = ir_stage_symbol(v->language, IR_STAGE_COMPILE_RETAINED);
	c->synth = ir_stage_symbol(v->language, IR_STAGE_COMPILE_SYNTH);
	c->admit = ir_stage_symbol(v->language, IR_STAGE_COMPILE_ADMIT);
	c->proof = ir_stage_symbol(v->language, IR_STAGE_COMPILE_MODULE);
	c->proof = c->proof ? ir_verifier_program(v, c->proof, 2, 0, c, conclude) : NULL;
	if (!c->statement || !c->entry || !c->output_row || !c->result || !c->policy || !c->retained || !c->next || !c->synth || !c->admit || !c->proof ||
		!ir_freshness_init(&c->freshness, v->language)) return 0;
	return ir_verifier_extend(v, count, rules) && ir_verifier_compute(v, (struct ir_rule){ir_stage_owner(IR_STAGE_DOMAIN_COMPILER), c, reduce});
}

int ir_compiler_profile(struct ir_compiler *c, struct ir_checkpoints *checkpoints)
{
	if (checkpoints->active || checkpoints->verifier != c->source->inferred->verifier || checkpoints->verifier->active) return 0;
	checkpoints->policy = c->policy; checkpoints->version = 121; checkpoints->freshness = &c->freshness; return 1;
}

const struct ir_term *ir_compile_request(struct ir_compiler *c, const struct ir_module *input, struct ir_diagnostic *diagnostic)
{
	if (!input || !input->pi || input->pi->language != c->scalars->language) {
		if (diagnostic) diagnostic->message = "incompatible compilation language";
		return NULL;
	}
	struct ir_module_statement *statements = NULL; size_t count = 0;
	if (!ir_module_statements(input, &count, &statements, diagnostic)) return NULL;
	const struct ir_term *entries = c->source->empty;
	for (size_t i = count; entries && i; --i) {
		const struct ir_module_statement *item = &statements[i - 1];
		const struct ir_statement *s = item->statement;
		const struct ir_term *kind = ir_u64(c->scalars, s->kind), *flags = ir_u64(c->scalars, item->artifact + 2 * item->required);
		const struct ir_term *name = s->kind == IR_DEFINITION ? label(c, s->name, strlen(s->name)) : c->source->empty;
		const struct ir_term *record = kind && flags && name ? apply(c, c->statement, 6,
			(const struct ir_term *[]){kind, name, flags, s->term, s->type ? s->type : c->source->empty,
				item->origin ? item->origin : c->source->empty}) : NULL;
		entries = record ? apply(c, c->entry, 2, (const struct ir_term *[]){record, entries}) : NULL;
	}
	free(statements);
	const struct ir_term *environment = c->source->empty;
	for (size_t i = 0; entries && environment && i < input->source.item_count; ++i) {
		const struct ir_source_item *item = &input->source.items[i];
		if (item->kind != IR_SOURCE_IMPORT || !item->result || item->term == item->result) continue;
		environment = ir_elaboration_binding(c->source, environment, item->term, item->result);
	}
	return entries && environment ? ir_proof(c->source->inferred->verifier, c->proof, 2,
		(const struct ir_term *[]){entries, environment}) : NULL;
}

const struct ir_term *ir_compile_source_restart(struct ir_compiler *c,
	const struct ir_term *plan, const struct ir_source_view *source,
	struct ir_module *output, struct ir_diagnostic *diagnostic)
{
	struct ir_module imports, parsed;
	ir_module_init(&imports, output->pi); ir_module_init(&parsed, output->pi);
	const struct ir_module presentation = {.pi = output->pi, .source = *source};
	const struct ir_term **required = NULL, *cursor = plan, *parts[2], *result = NULL;
	size_t count = 0, capacity = 0;
	if (!ir_module_source_check(&presentation, diagnostic)) goto done;
	for (size_t i = 0; i < source->item_count; ++i) {
		const struct ir_source_item *item = &source->items[i];
		if (item->kind != IR_SOURCE_IMPORT) continue;
		if (!ir_module_emit(&imports, NULL, IR_DEFINITION, source->tokens[item->name].text,
			item->result ? item->result : item->term, NULL)) goto done;
	}
	const struct ir_module *provider = &imports;
	if (!ir_module_source_read(&parsed, source, 1, &provider, diagnostic)) goto done;
	/* Supplied names are descriptive. The original task's required rows, not
	 * these temporary export stubs, supply the actual retained obligations. */
	free(parsed.dependencies); parsed.dependencies = NULL;
	parsed.dependency_count = parsed.dependency_capacity = 0;
	const struct ir_term *certificate = ir_compile_request(c, &parsed, diagnostic), *head, *task[2];
	if (!certificate || !ir_spine(certificate, 2, &head, task) || head != c->proof) goto done;
	while (cursor != c->source->empty) {
		struct ir_statement statement; uint64_t flags;
		if (!pop(c, cursor, parts) || !row(c, parts[0], &statement, &flags, NULL)) goto done;
		if (flags & 2) {
			if (!ir_reserve((void **)&required, &capacity, count + 1, sizeof(*required))) goto done;
			required[count++] = parts[0];
		}
		cursor = parts[1];
	}
	while (count) {
		task[0] = apply(c, c->entry, 2, (const struct ir_term *[]){required[--count], task[0]});
		if (!task[0]) goto done;
	}
	result = ir_proof(c->source->inferred->verifier, c->proof, 2, task);
	if (result) { ir_module_destroy(output); *output = parsed; parsed = (struct ir_module){0}; }
done:
	free(required); ir_module_destroy(&parsed); ir_module_destroy(&imports);
	if (!result && diagnostic && !diagnostic->message) diagnostic->message = "source task reconstruction failed";
	return result;
}

int ir_compile_output(struct ir_compiler *c, const struct ir_sequent *sequent,
	const struct ir_source_view *source_view, struct ir_module *output, struct ir_diagnostic *diagnostic)
{
	const struct ir_term *head, *input, *list = sequent->subject, *entry[2];
	struct ir_verifier *v = c->source->inferred->verifier;
	if (!output || !output->pi || output->pi->language != v->language || sequent->kind != IR_DATA ||
		sequent->context != v->empty_context || !ir_spine(sequent->classifier, 1, &head, &input) || head != c->result) return 0;
	const struct ir_term **rows = NULL; size_t count = 0, capacity = 0;
	struct ir_module compiled; ir_module_init(&compiled, output->pi); compiled.artifact = 1;
	struct ir_table assurances = {0}, retained_assurances = {0}, definitions = {0}, results = {0}; int result = 0;
	if (!ir_source_view_copy(&compiled.source, source_view)) goto done;
	if (compiled.source.present) {
		const struct ir_module presentation = {.pi = compiled.pi, .source = compiled.source};
		if (!ir_module_source_check(&presentation, diagnostic)) goto done;
	}
	/* Native recompilation rechecks materialized descriptors and preserves
	 * their original source anchors. Reduction facts connect changed roots;
	 * publication does not re-elaborate or silently rebind those anchors. */
	int materialized = compiled.source.present;
	for (size_t i = 0; i < compiled.source.item_count; ++i)
		if (!compiled.source.items[i].result) materialized = 0;
	/* The native batch already checked these retained assurance rows. Preserve
	 * their exact classifier spelling instead of adding the descriptor's
	 * alpha-equivalent spelling before visiting the original assurance. */
	const struct ir_term *retained = input;
	while (retained != c->source->empty) {
		const struct ir_term *entry[2]; struct ir_statement statement; uint64_t flags;
		if (!pop(c, retained, entry) || !row(c, entry[0], &statement, &flags, NULL)) goto done;
		if ((flags & 1) && statement.kind == IR_ASSURANCE &&
			!ir_table_put(&retained_assurances, statement.term, NULL, 0, statement.term)) goto done;
		retained = entry[1];
	}
	size_t source_index = 0;
	while (list != c->source->empty) {
		if (!pop(c, list, entry) || !ir_reserve((void **)&rows, &capacity, count + 1, sizeof(*rows))) goto done;
		rows[count++] = entry[0]; list = entry[1];
	}
	while (count) {
		const struct ir_term *fields[4]; uint64_t number;
		if (!ir_spine(rows[--count], 4, &head, fields) || head != c->output_row || !ir_u64_view(fields[0], &number) || number > IR_REQUIRED) goto done;
		enum ir_statement_kind kind = (enum ir_statement_kind)number;
		const char *name = label_view(c, fields[1]);
		if ((kind == IR_DEFINITION) != (name != NULL) || !ir_inferred_view(c->source->inferred, fields[2], NULL, NULL)) goto done;
		int checking = kind == IR_EXPECTATION || kind == IR_ASSURANCE;
		const struct ir_term *input_entry[2]; struct ir_statement original; uint64_t flags;
		if (!pop(c, input, input_entry) || !row(c, input_entry[0], &original, &flags, NULL)) goto done;
		input = input_entry[1];
		if (materialized && !(flags & 2) && !(flags & 1)) goto done;
		if (compiled.source.present && !materialized) {
			if (!ir_table_put(&results, fields[2], NULL, 0, fields[2])) goto done;
			if (original.kind == IR_DEFINITION) {
				const struct ir_term *key = label(c, original.name, strlen(original.name));
				if (!key || !ir_table_put(&definitions, original.term, key, 0, fields[2])) goto done;
			}
			if (!(flags & 2) && (original.kind == IR_DEFINITION || original.kind == IR_EXPECTATION)) {
				while (source_index < compiled.source.item_count && compiled.source.items[source_index].kind == IR_SOURCE_IMPORT) ++source_index;
				if (source_index >= compiled.source.item_count) goto done;
				struct ir_source_item *item = &compiled.source.items[source_index++];
				if ((original.kind == IR_DEFINITION) != (item->kind == IR_SOURCE_DEFINITION)) goto done;
				if (original.kind == IR_DEFINITION && strcmp(original.name, compiled.source.tokens[item->name].text)) goto done;
				if (original.term != item->result && (original.term != item->term || (checking && original.type != item->type))) goto done;
				item->result = fields[2];
			}
		}
		struct ir_entry *existing = ir_table_find(&retained_assurances, fields[2], NULL, 0);
		if (!ir_module_emit(&compiled, &assurances, kind, name, fields[2], checking ? fields[3] : NULL) ||
			((!existing || !existing->first) && !ir_module_emit(&compiled, &assurances, IR_ASSURANCE, NULL, fields[2], fields[3]))) goto done;
	}
	if (input != c->source->empty) goto done;
	if (compiled.source.present && !materialized) {
		while (source_index < compiled.source.item_count && compiled.source.items[source_index].kind == IR_SOURCE_IMPORT) ++source_index;
		if (source_index != compiled.source.item_count) goto done;
		for (size_t i = 0; i < compiled.source.item_count; ++i) {
			struct ir_source_item *item = &compiled.source.items[i];
			if (item->kind != IR_SOURCE_IMPORT) continue;
			const char *name = compiled.source.tokens[item->name].text;
			const struct ir_term *key = label(c, name, strlen(name));
			if (!key) goto done;
			struct ir_entry *entry = ir_table_find(&definitions, item->term, key, 0);
			if (entry && entry->first) item->result = entry->value;
			entry = item->result ? ir_table_find(&results, item->result, NULL, 0) : NULL;
			if (!entry || !entry->first) goto done;
		}
	}
	ir_module_destroy(output); *output = compiled; compiled = (struct ir_module){0}; result = 1;
done:
	free(rows); free(assurances.entries); free(retained_assurances.entries); free(definitions.entries); free(results.entries); ir_module_destroy(&compiled);
	if (!result && diagnostic && !diagnostic->message) diagnostic->message = "compilation result publication failed";
	return result;
}

int ir_compile_module(struct ir_compiler *c, const struct ir_module *input, struct ir_module *output, struct ir_diagnostic *diagnostic)
{
	struct ir_diagnostic local = {0}; if (!diagnostic) diagnostic = &local;
	*diagnostic = (struct ir_diagnostic){0};
	const struct ir_term *certificate = ir_compile_request(c, input, diagnostic);
	struct ir_verification *verification = certificate ? ir_verification_start(c->source->inferred->verifier, certificate) : NULL;
	if (!verification) { diagnostic->message = "compilation request allocation or input failure"; return 0; }
	enum ir_compute_status status = ir_verification_advance(verification, UINT64_MAX);
	struct ir_sequent sequent; int result = 0;
	if (status == IR_COMPUTE_DONE && ir_verification_result(verification, &sequent)) result = ir_compile_output(c, &sequent, &input->source, output, diagnostic);
	else diagnostic->message = status == IR_COMPUTE_FAULT ? "source computation operational failure" : status == IR_COMPUTE_BLOCKED ? "source computation blocked" : "source compilation/check rejected";
	ir_verification_destroy(verification); return result;
}
