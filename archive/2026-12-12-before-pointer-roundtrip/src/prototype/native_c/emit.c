#include "lower.h"
#include "file.h"
#include "module.h"

#include <inttypes.h>

static void expression(FILE *file, const struct nc_node *n)
{
	fprintf(file, "static struct nt_value *e_%zu(struct nt_run *r,struct nt_env *env)\n{\n\t(void)r;(void)env;\n\t", n->id);
	switch (n->form) {
	case NC_LAMBDA:
		fprintf(file, "return nt_function(r,l_%zu,env);", n->id); break;
	case NC_APPLICATION:
		fprintf(file, "return nt_apply(r,e_%zu(r,env),nt_delay(r,e_%zu,env));", n->children[0]->id, n->children[1]->id); break;
	case NC_VARIABLE:
		fprintf(file, "return nt_lookup(r,env,%zu);", n->binder); break;
	case NC_RETURN: case NC_THUNK:
		fprintf(file, "return %s(r,nt_delay(r,e_%zu,env));", n->form == NC_RETURN ? "nt_return" : "nt_thunk", n->children[0]->id); break;
	case NC_FORCE: case NC_EXTRACT:
		fprintf(file, "return %s(r,e_%zu(r,env));", n->form == NC_FORCE ? "nt_force" : "nt_extract", n->children[0]->id); break;
	case NC_BIND:
		fprintf(file, "return nt_bind(r,nt_delay(r,e_%zu,env),nt_delay(r,e_%zu,env));", n->children[0]->id, n->children[1]->id); break;
	case NC_VALUE:
		if (n->count) {
			fprintf(file, "struct nt_lazy *fields[%zu];\n", n->count);
			for (size_t i = 0; i < n->count; ++i)
				fprintf(file, "\tfields[%zu]=nt_delay(r,e_%zu,env);\n", i, n->children[i]->id);
			fprintf(file, "\treturn nt_data(r,%zu,%zu,%zu,fields);", n->family, n->label, n->count);
		} else fprintf(file, "return nt_data(r,%zu,%zu,0,NULL);", n->family, n->label);
		break;
	case NC_CONSTRUCTOR:
		fprintf(file, "return nt_constructor(r,%zu,%zu,%zu);", n->family, n->label, n->arity); break;
	case NC_INDUCTION:
		fprintf(file, "return nt_apply(r,nt_function(r,r_%zu,env),nt_delay(r,e_%zu,env));", n->id, n->children[0]->id); break;
	case NC_TYPE:
		fprintf(file, "return nt_token(r,SIZE_MAX);"); break;
	case NC_NOMINAL:
		fprintf(file, "return nt_token(r,%zu);", n->binder); break;
	default: fprintf(file, "nt_fail(r,4);return NULL;"); break;
	}
	fprintf(file, "\n}\n");
}

static void lambda(FILE *file, const struct nc_node *n)
{
	fprintf(file, "static struct nt_value *l_%zu(struct nt_run *r,void *base,struct nt_lazy *argument)\n{\n"
		"\tstruct nt_env *env=nt_extend(r,base,%zu,argument);\n\treturn env?e_%zu(r,env):NULL;\n}\n",
		n->id, n->binder, n->children[0]->id);
}

static void induction(FILE *file, const struct nc_node *n)
{
	fprintf(file, "static struct nt_value *r_%zu(struct nt_run *r,void *base,struct nt_lazy *argument)\n{\n"
		"\tstruct nt_value *value=nt_evaluate(r,argument);\n"
		"\tif(!value||value->kind!=NT_DATA||value->as.data.family!=%zu){nt_fail(r,4);return NULL;}\n"
		"\tswitch(value->as.data.label){\n", n->id, n->family);
	for (size_t j = 0; j < n->case_count; ++j) {
		const struct nc_case *branch = &n->cases[j];
		fprintf(file, "\tcase %zu:{\n\t\tif(value->as.data.count!=%zu){nt_fail(r,4);return NULL;}\n"
			"\t\tstruct nt_env *env=nt_extend(r,base,%zu,nt_immediate(r,nt_function(r,r_%zu,base)));\n",
			branch->label, branch->count, n->binder, n->id);
		for (size_t i = 0; i < branch->count; ++i)
			fprintf(file, "\t\tenv=nt_extend(r,env,%zu,value->as.data.fields[%zu]);\n", branch->fields[i].binder, i);
		fprintf(file, "\t\tif(!env)return NULL;\n\t\tstruct nt_value *result=e_%zu(r,env);\n", branch->body->id);
		for (size_t i = 0; i < branch->count; ++i) {
			fprintf(file, "\t\tresult=nt_apply(r,result,value->as.data.fields[%zu]);\n", i);
			if (branch->fields[i].ih)
				fprintf(file, "\t\tresult=nt_apply(r,result,nt_delay(r,e_%zu,env));\n", branch->fields[i].ih->id);
		}
		fprintf(file, "\t\treturn result;\n\t}\n");
	}
	fprintf(file, "\tdefault:nt_fail(r,4);return NULL;\n\t}\n}\n");
}

static int write_program(FILE *file, const void *state, struct ir_diagnostic *diagnostic)
{
	const struct nc_program *p = state;
	fprintf(file, "/* Generated native functions; no Core/type/proof runtime. */\n#include \"target.h\"\n#include <string.h>\n\n");
	for (size_t i = 0; i < p->count; ++i) {
		const struct nc_node *n = p->nodes[i];
		fprintf(file, "static struct nt_value *e_%zu(struct nt_run *,struct nt_env *);\n", n->id);
		if (n->form == NC_LAMBDA) fprintf(file, "static struct nt_value *l_%zu(struct nt_run *,void *,struct nt_lazy *);\n", n->id);
		if (n->form == NC_INDUCTION) fprintf(file, "static struct nt_value *r_%zu(struct nt_run *,void *,struct nt_lazy *);\n", n->id);
	}
	for (size_t i = 0; i < p->count; ++i) {
		const struct nc_node *n = p->nodes[i];
		if (n->form == NC_LAMBDA) lambda(file, n);
		if (n->form == NC_INDUCTION) induction(file, n);
		expression(file, n);
	}
	fprintf(file, "int main(int argc,char **argv)\n{\n\tsize_t limit=SIZE_MAX;\n"
		"\tif(argc>1&&!strcmp(argv[1],\"--alloc-limit\")){\n"
		"\t\tif(argc<3||!argv[2][0])return 1;\n\t\tlimit=0;\n"
		"\t\tfor(const unsigned char *s=(const unsigned char *)argv[2];*s;++s){\n"
		"\t\t\tif(*s<'0'||*s>'9'||limit>(SIZE_MAX-(*s-'0'))/10)return 1;\n\t\t\tlimit=limit*10+*s-'0';\n\t\t}\n"
		"\t\targc-=2;argv+=2;\n\t}\n\tstruct nt_run run;nt_init(&run,limit);\n"
		"\tconst struct nt_profile profile={%zu,%zu,%zu,%zu,%zu,%zu};\n"
		"\tstruct nt_lazy *input=nt_read_list(&run,&profile,argc-1,argv+1);\n"
		"\tstruct nt_value *function=e_%zu(&run,NULL);\n",
		p->abi.list_family, p->abi.nil, p->abi.cons, p->abi.nat_family, p->abi.zero, p->abi.succ, p->root->id);
	if (p->entry_force) fprintf(file, "\tfunction=nt_force(&run,function);\n");
	fprintf(file, "\tstruct nt_value *result=nt_extract(&run,nt_apply(&run,function,input));\n"
		"\tif(!run.status)nt_write_list(&run,&profile,result,stdout);\n"
		"\tint status=run.status;nt_destroy(&run);return status;\n}\n");
	if (!ferror(file)) return 1;
	diagnostic->message = "generated C write failure"; return 0;
}

int nc_program_save(const struct nc_program *p, const char *path, struct ir_diagnostic *diagnostic)
{
	if (!p->root || !p->abi.list_family || !p->abi.nat_family) { diagnostic->message = "missing numeric entry ABI"; return 0; }
	for (size_t i = 0; i < p->count; ++i) {
		enum nc_form form = p->nodes[i]->form;
		if (form == NC_CONSTRUCTOR_BUILD || form == NC_OBSERVATION || form == NC_CODE || form == NC_UNKNOWN) {
			diagnostic->message = "reachable runtime owner is outside the native C profile"; return 0;
		}
	}
	return ir_file_save(path, p, write_program, diagnostic);
}
