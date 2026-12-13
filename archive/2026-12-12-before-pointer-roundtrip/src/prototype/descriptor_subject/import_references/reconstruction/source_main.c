#include "runtime.h"
#include "source_rebuild.h"
#include "compile.h"
#include "module_cli.h"
#include "elaborator.h"

#include <inttypes.h>
#include <string.h>

struct compiler_client {
	struct ir_compiler *compiler;
	struct ir_checkpoints *checkpoints;
	uint64_t validation, work, validation_steps, work_steps;
	enum ir_resume_status status;
	int bounded, fresh, resumed;
};

static int compile_current(struct compiler_client *client, const struct ir_module *input,
	struct ir_module *output, const struct ir_term *certificate, struct ir_diagnostic *diagnostic)
{
	struct ir_compiler *compiler = client->compiler;
	const struct ir_term *candidate = NULL;
	const char *name = "compilation";
	if (input->artifact) {
		for (size_t i = 0; i < input->count; ++i) {
			const struct ir_statement *statement = &input->statements[i];
			const struct ir_term *head = statement->term;
			while (head->kind == IR_APPLICATION) head = head->as.application.function;
			if (head != client->checkpoints->request) continue;
			struct ir_checkpoint_view view; const struct ir_term *task[2];
			if (input->count != 1 || input->dependency_count || statement->kind != IR_DEFINITION ||
				!ir_checkpoint_view(client->checkpoints, statement->term, &view)) {
				diagnostic->message = "invalid source compilation workspace"; return 0;
			}
			if (!(ir_spine(view.certificate, 2, &head, task) && head == compiler->proof)) {
				if (!ir_spine(view.certificate, 1, &head, task) || head != compiler->proof) {
					diagnostic->message = "invalid source compilation task"; return 0;
				}
				task[1] = compiler->source->empty;
			}
			candidate = statement->term; certificate = ir_proof(client->checkpoints->verifier, compiler->proof, 2, task); name = statement->name;
		}
	}
	if (!client->bounded && !candidate) return ir_compile_module(compiler, input, output, diagnostic);
	client->resumed = 1;
	if (!certificate) certificate = ir_compile_request(compiler, input, diagnostic);
	if (!certificate) { diagnostic->message = "compilation task construction failed"; return 0; }
	if (!candidate || client->fresh) candidate = ir_checkpoint_new(client->checkpoints, certificate);
	struct ir_resume *resume = candidate ? ir_resume_start_bound(client->checkpoints, candidate, certificate) : NULL;
	if (!resume) { diagnostic->message = "compilation continuation allocation failure"; return 0; }
	client->status = ir_resume_advance(resume, client->validation, client->work);
	client->validation_steps = ir_resume_validation_steps(resume); client->work_steps = ir_resume_work_steps(resume);
	int result = 0;
	if (client->status == IR_RESUME_REJECTED || client->status == IR_RESUME_FAULT) {
		diagnostic->message = ir_resume_diagnostic(resume); goto done;
	}
	if (client->status == IR_RESUME_SUCCEEDED) {
		struct ir_sequent sequent;
		result = ir_resume_result(resume, &sequent) && ir_compile_output(compiler, &sequent, &input->source, output, diagnostic);
	} else {
		const struct ir_term *snapshot = ir_resume_snapshot(resume);
		struct ir_module saved; ir_module_init(&saved, output->pi); saved.artifact = 1;
		if (snapshot && ir_module_emit(&saved, NULL, IR_DEFINITION, name, snapshot, NULL) && ir_source_view_copy(&saved.source, &input->source)) {
			ir_module_destroy(output); *output = saved; saved = (struct ir_module){0}; result = 1;
		}
		ir_module_destroy(&saved);
	}
done:
	ir_resume_destroy(resume); return result;
}

static int compile(void *state, const struct ir_module *input, struct ir_module *output, struct ir_diagnostic *diagnostic)
{
	struct compiler_client *client = state;
	const struct ir_term *legacy = NULL;
	if (client->fresh && input->artifact && input->source.present && input->count == 1) {
		struct ir_checkpoint_view view;
		const struct ir_term *head;
		if (ir_checkpoint_view(client->checkpoints, input->statements[0].term, &view) &&
			ir_spine(view.certificate, 1, &head, &legacy) && head == client->compiler->proof) {
			if (input->dependency_count || input->statements[0].kind != IR_DEFINITION) {
				diagnostic->message = "invalid source compilation workspace"; return 0;
			}
			struct ir_module rebuilt; ir_module_init(&rebuilt, input->pi);
			struct ir_root_scope roots = {0};
			const struct ir_term *certificate = ir_compile_source_restart(client->compiler, legacy,
				&input->source, &rebuilt, diagnostic);
			int result = 0;
			if (certificate && ir_graph_roots_begin(input->pi->language->graph, &roots,
				&rebuilt, ir_module_visit_roots)) result = compile_current(client, &rebuilt, output, certificate, diagnostic);
			ir_graph_roots_end(&roots); ir_module_destroy(&rebuilt); return result;
		}
	}
	return compile_current(client, input, output, NULL, diagnostic);
}

int main(int argc, char **argv)
{
	char *program = argv[0];
	struct compiler_client client = {.validation = UINT64_MAX, .work = UINT64_MAX};
	while (argc > 1) {
		if (!strcmp(argv[1], "--fuel")) {
			if (argc < 4 || !ir_u64_parse(argv[2], strlen(argv[2]), &client.validation) || !ir_u64_parse(argv[3], strlen(argv[3]), &client.work)) {
				fprintf(stderr, "usage: %s [--fuel validation work] [--fresh] [--imports provider.p-or-a] input.p-or-a output.a\n", program); return 1;
			}
			client.bounded = 1; argv += 3; argc -= 3;
		} else if (!strcmp(argv[1], "--fresh")) { client.fresh = client.bounded = 1; ++argv; --argc; }
		else break;
	}
	argv[0] = program;
	int status = 1;
	struct ir_runtime runtime;
	struct ir_elaborator elaborator = {0}; struct ir_compiler compiler = {0};
	if (!ir_runtime_init(&runtime) || !ir_elaborator_init(&elaborator, &runtime) ||
		!ir_compiler_init(&compiler, &elaborator.core, &runtime.scalars, 0, NULL) ||
		!ir_compiler_profile(&compiler, &runtime.checkpoints)) goto done;
	client.compiler = &compiler; client.checkpoints = &runtime.checkpoints;
	ir_graph_collect_after(runtime.graph, 2000000);
	status = ir_module_command(argc, argv, &runtime.pi, "compilation IR", &client, compile, NULL);
	if (!status && client.resumed) {
		const char *state = client.status == IR_RESUME_SUCCEEDED ? "compiled" : client.status == IR_RESUME_FAILED ? "failed" :
			client.status == IR_RESUME_VALIDATING ? "validating" : client.status == IR_RESUME_BLOCKED ? "blocked" : "pending";
		printf("%s: validation=%" PRIu64 " work=%" PRIu64 "; artifact saved\n", state, client.validation_steps, client.work_steps);
		if (client.status == IR_RESUME_FAILED) status = 2;
	}
done:
	ir_elaborator_destroy(&elaborator); ir_runtime_destroy(&runtime); return status;
}
