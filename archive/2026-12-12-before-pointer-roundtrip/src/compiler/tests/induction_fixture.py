"""Program-free native Nat induction fixture shared by CLI/fault checks."""

native = """#artifact v1;
#object decl #declaration_v1 v1;
#binder self; #binder n; #binder ih; #binder z;
e := #proof_context_empty_v1;
u := #proof_universe_v1 e @;
sig := #proof_data_signature_v1 u;
gs := #proof_context_extend_v1 e u self;
s := #proof_value_type_v1 (#proof_variable_v1 gs self);
c0 := #proof_f_v1 s #TOTAL #empty_effects;
gns := #proof_context_extend_v1 gs s n;
c1 := #proof_pi_v1 s (#proof_f_v1 (#proof_weaken_v1 s gns) #TOTAL #empty_effects) n;
rz := #proof_data_schema_v1 sig c0 #constructor_label_v1_zero self;
rs := #proof_data_schema_v1 sig c1 #constructor_label_v1_succ self;
rows := #proof_data_schemas_push_v1 rz (#proof_data_schemas_push_v1 rs (#proof_data_schemas_empty_v1 sig));
t := #proof_data_type_v1 rows decl;
map := #proof_map_extend_v1 (#proof_map_empty_v1 e) gs (#proof_type_value_v1 t);
ct0 := #proof_substitute_v1 c0 map;
ct1 := #proof_substitute_v1 c1 map;
zero := #proof_data_constructor_v1 rows ct0 decl #constructor_label_v1_zero;
succ := #proof_data_constructor_v1 rows ct1 decl #constructor_label_v1_succ;
v0 := #proof_extract_v1 zero;
v1 := #proof_extract_v1 (#proof_application_v1 succ v0);
v2 := #proof_extract_v1 (#proof_application_v1 succ v1);
gz := #proof_context_extend_v1 e t z;
mt := #proof_f_v1 (#proof_weaken_v1 t gz) #TOTAL #empty_effects;
m := #proof_data_motive_v1 rows mt decl z;
ft := #proof_f_v1 t #TOTAL #empty_effects;
b0 := #proof_data_branch_v1 m ft (#proof_return_v1 v0) #constructor_label_v1_zero;
gn := #proof_context_extend_v1 e t n;
tn := #proof_weaken_v1 t gn;
fn := #proof_f_v1 tn #TOTAL #empty_effects;
qn := #proof_u_v1 fn;
gih := #proof_context_extend_v1 gn qn ih;
fih := #proof_f_v1 (#proof_weaken_v1 t gih) #TOTAL #empty_effects;
bt := #proof_pi_v1 t (#proof_pi_v1 qn fih ih) n;
iv := #proof_variable_v1 gih ih;
step := #proof_application_v1 (#proof_weaken_v1 succ gih) (#proof_extract_v1 (#proof_force_v1 iv));
bl := #proof_lambda_v1 t (#proof_lambda_v1 qn step ih) n;
b1 := #proof_data_branch_v1 m bt bl #constructor_label_v1_succ;
empty := #proof_data_branches_empty_v1 m;
bs := #proof_data_branches_push_v1 b1 (#proof_data_branches_push_v1 b0 empty);
result := #proof_data_induction_v1 m bs v2 ft;
#root Nat t;
#root Copied (#proof_extract_v1 result);
#root main (#proof_reduce_v1 result);
"""

# A closed induction in a constant lambda exercises scoped action generation.
# Checked motive instances may avoid reconstructing its result TYPE in source.
constant = native.replace("#binder self;", "#binder ignored; #binder self;").replace(
	"#root main (#proof_reduce_v1 result);", """gi := #proof_context_extend_v1 e t ignored;
constant := #proof_lambda_v1 t (#proof_weaken_v1 result gi) ignored;
#root T (#proof_pi_v1 t (#proof_weaken_v1 ft gi) ignored);
#root Constant constant;
#root main constant;""")

# Small complete producer workload for exhaustive CLI allocation injection.
# The larger Nat case still exercises every reconstruction allocation separately.
constant_unit = """#artifact v1;
#object decl #declaration_v1 v1;
#binder self; #binder z; #binder ignored;
e := #proof_context_empty_v1; u := #proof_universe_v1 e @;
sig := #proof_data_signature_v1 u;
gs := #proof_context_extend_v1 e u self;
s := #proof_value_type_v1 (#proof_variable_v1 gs self);
ct := #proof_f_v1 s #TOTAL #empty_effects;
row := #proof_data_schema_v1 sig ct #constructor_label_v1_one self;
rows := #proof_data_schemas_push_v1 row (#proof_data_schemas_empty_v1 sig);
t := #proof_data_type_v1 rows decl;
map := #proof_map_extend_v1 (#proof_map_empty_v1 e) gs (#proof_type_value_v1 t);
c := #proof_data_constructor_v1 rows (#proof_substitute_v1 ct map) decl #constructor_label_v1_one;
v := #proof_extract_v1 c;
gz := #proof_context_extend_v1 e t z;
m := #proof_data_motive_v1 rows (#proof_f_v1 (#proof_weaken_v1 t gz) #TOTAL #empty_effects) decl z;
ft := #proof_f_v1 t #TOTAL #empty_effects;
b := #proof_data_branch_v1 m ft (#proof_return_v1 v) #constructor_label_v1_one;
bs := #proof_data_branches_push_v1 b (#proof_data_branches_empty_v1 m);
r := #proof_data_induction_v1 m bs v ft;
gi := #proof_context_extend_v1 e u ignored;
#root T (#proof_pi_v1 u (#proof_weaken_v1 ft gi) ignored);
#root main (#proof_lambda_v1 u (#proof_weaken_v1 r gi) ignored);
"""
