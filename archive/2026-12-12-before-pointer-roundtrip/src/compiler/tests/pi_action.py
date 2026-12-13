#!/usr/bin/env python3
"""Exercise prescribed computation-Pi action through fresh native consumers."""

import pathlib
import subprocess
import sys
import tempfile
from artifact import artifact_bytes

reader, checker, compiler = [pathlib.Path(arg).resolve() for arg in sys.argv[1:]]


def closed(dependent=False):
	codomain = "#proof_value_type_v1 (#proof_variable_v1 gx x)" if dependent else "#proof_weaken_v1 u gx"
	family = "#proof_value_family_v1 (#proof_variable_v1 g2 p)" if dependent else "#proof_weaken_v1 r g2"
	return f"""#artifact v1; #binder x; #binder x0; #binder x1; #binder p;
e := #proof_context_empty_v1;
u := #proof_universe_v1 e #U1;
gx := #proof_context_extend_v1 e u x;
sf := #proof_f_v1 ({codomain}) #TOTAL #empty_effects;
sp := #proof_pi_v1 u sf x;
b := #proof_boundary_empty_v1 e;
r := #proof_diagonal_family_v1 u;
g0 := #proof_context_extend_v1 e u x0;
g1 := #proof_context_extend_v1 g0 (#proof_weaken_v1 u g0) x1;
rp := #proof_family_instance_v1 (#proof_weaken_v1 r g1) (#proof_variable_v1 g1 x0) (#proof_variable_v1 g1 x1);
g2 := #proof_context_extend_v1 g1 rp p;
wb := #proof_weaken_v1 b g2;
ml := #proof_map_extend_v1 (#proof_boundary_left_v1 wb) gx (#proof_variable_v1 g2 x0);
mr := #proof_map_extend_v1 (#proof_boundary_right_v1 wb) gx (#proof_variable_v1 g2 x1);
bx := #proof_boundary_extend_v1 wb ml mr (#proof_weaken_v1 r g2) (#proof_variable_v1 g2 p);
s := #proof_scoped_f_v1 sf bx ({family});
pi01 := #proof_scoped_pi_v1 sp b r bx s;
"""


def chosen(constant_domain=False):
	domain = "#proof_universe_v1 gt #U1" if constant_domain else "#proof_value_type_v1 (#proof_variable_v1 gt t)"
	destination_domain = "#proof_universe_v1 d #U1" if constant_domain else "#proof_value_type_v1 (#proof_variable_v1 d a0)"
	right_domain = "#proof_universe_v1 g0 #U1" if constant_domain else "#proof_value_type_v1 (#proof_variable_v1 g0 a1)"
	domain_family = "#proof_diagonal_family_v1 (#proof_universe_v1 d #U1)" if constant_domain else "#proof_scoped_action_v1 at b"
	return f"""#artifact v1; #binder t; #binder x; #binder a0; #binder a1; #binder rr; #binder ss; #binder x0; #binder x1; #binder p;
e := #proof_context_empty_v1;
u := #proof_universe_v1 e #U1;
gt := #proof_context_extend_v1 e u t;
at := #proof_value_type_v1 (#proof_variable_v1 gt t);
ad := {domain};
gx := #proof_context_extend_v1 gt ad x;
sf := #proof_f_v1 (#proof_weaken_v1 at gx) #TOTAL #empty_effects;
sp := #proof_pi_v1 ad sf x;
da := #proof_context_extend_v1 e u a0;
db := #proof_context_extend_v1 da (#proof_universe_v1 da #U1) a1;
rt := #proof_family_instance_v1 (#proof_diagonal_family_v1 (#proof_universe_v1 db #U1)) (#proof_variable_v1 db a0) (#proof_variable_v1 db a1);
dr := #proof_context_extend_v1 db rt rr;
d := #proof_context_extend_v1 dr (#proof_weaken_v1 rt dr) ss;
m0 := #proof_map_empty_v1 d;
mt0 := #proof_map_extend_v1 m0 gt (#proof_variable_v1 d a0);
mt1 := #proof_map_extend_v1 m0 gt (#proof_variable_v1 d a1);
b0 := #proof_boundary_empty_v1 d;
uf := #proof_diagonal_family_v1 (#proof_universe_v1 d #U1);
b := #proof_boundary_extend_v1 b0 mt0 mt1 uf (#proof_variable_v1 d rr);
bs := #proof_boundary_extend_v1 b0 mt0 mt1 uf (#proof_variable_v1 d ss);
r := {domain_family};
rs := #proof_value_family_v1 (#proof_variable_v1 d ss);
g0 := #proof_context_extend_v1 d ({destination_domain}) x0;
g1 := #proof_context_extend_v1 g0 ({right_domain}) x1;
rp := #proof_family_instance_v1 (#proof_weaken_v1 r g1) (#proof_variable_v1 g1 x0) (#proof_variable_v1 g1 x1);
g2 := #proof_context_extend_v1 g1 rp p;
wb := #proof_weaken_v1 b g2;
ml := #proof_map_extend_v1 (#proof_boundary_left_v1 wb) gx (#proof_variable_v1 g2 x0);
mr := #proof_map_extend_v1 (#proof_boundary_right_v1 wb) gx (#proof_variable_v1 g2 x1);
bx := #proof_boundary_extend_v1 wb ml mr (#proof_weaken_v1 r g2) (#proof_variable_v1 g2 p);
ct := #proof_scoped_action_v1 at b;
s := #proof_scoped_f_v1 sf bx (#proof_weaken_v1 ct g2);
pi01 := #proof_scoped_pi_v1 sp b r bx s;
"""


def identity():
	return """ret := #proof_return_v1 (#proof_variable_v1 gx x);
lam := #proof_lambda_v1 u ret x;
v01 := #proof_scoped_action_v1 (#proof_variable_v1 gx x) bx;
m01 := #proof_scoped_return_v1 ret bx s v01;
lam01 := #proof_scoped_lambda_v1 lam b pi01 bx m01;
"""


def application():
	return """a := #proof_universe_v1 e @;
pa := #proof_reflexivity_v1 u a;
app := #proof_application_v1 lam a;
w0 := #proof_application_v1 (#proof_normalize_v1 lam01) a;
w1 := #proof_application_v1 w0 a;
w := #proof_application_v1 w1 pa;
f0 := #proof_f_v1 u #TOTAL #empty_effects;
f01 := #proof_scoped_f_v1 f0 b r;
app01 := #proof_scoped_witness_v1 app b f01 w;
"""


with tempfile.TemporaryDirectory(prefix="ir-rewrite-pi-action-") as directory:
	work = pathlib.Path(directory)

	def run(args, valid=True):
		result = subprocess.run([str(arg) for arg in args], capture_output=True)
		assert (result.returncode == 0) == valid, (args, result.stdout, result.stderr)
		return result

	def check(text, name, valid=True, root="main"):
		source, artifact, resaved = [work / (name + suffix) for suffix in ["-input.a", ".a", "-resaved.a"]]
		source.write_text(text)
		run([reader, source, artifact])
		source.unlink()
		before = artifact.read_bytes()
		run([checker, artifact, root], valid)
		assert artifact.read_bytes() == before
		run([reader, artifact, resaved])
		assert before == resaved.read_bytes()
		run([checker, resaved, root], valid)
		return artifact

	check(closed() + "#root main pi01;", "constant-pi")
	check(closed(True) + "#root main pi01;", "dependent-pi")
	check((closed() + identity()).replace("#U1", "#U18446744073709551614") + "#root main lam01;", "maximal-bound-lambda")
	check(closed() + identity() + "#root main lam01;", "identity-lambda")
	check(closed() + "#root main (#proof_scoped_witness_v1 (#proof_variable_v1 gx x) bx (#proof_weaken_v1 r g2) (#proof_variable_v1 g2 p));", "shared-value-witness")
	check(closed() + identity() + "#root main (#proof_scoped_witness_v1 ret bx s m01);", "shared-return-witness")
	check(closed() + identity() + "#root main (#proof_scoped_witness_v1 ret bx s (#proof_variable_v1 g2 p));", "shared-witness-wrong-phase", False)
	check(chosen() + "#root main pi01;", "chosen-domain-and-codomain")
	check(chosen() + identity().replace("#proof_lambda_v1 u ret x", "#proof_lambda_v1 ad ret x") + "#root main lam01;", "chosen-lambda")
	check(chosen(True) + "#root main pi01;", "chosen-codomain")
	check(chosen() + "#root main (#proof_substitute_v1 pi01 (#proof_map_identity_v1 d));", "reindexed-pi")
	closed_map = """z := #proof_map_empty_v1 e;
a := #proof_universe_v1 e @;
pa := #proof_reflexivity_v1 u a;
za := #proof_map_extend_v1 z da a;
zb := #proof_map_extend_v1 za db a;
zr := #proof_map_extend_v1 zb dr pa;
zall := #proof_map_extend_v1 zr d pa;
"""
	check(chosen() + closed_map + "#root main (#proof_substitute_v1 pi01 zall);", "closed-reindexed-pi")
	check(chosen() + identity().replace("#proof_lambda_v1 u ret x", "#proof_lambda_v1 ad ret x") + closed_map + "#root main (#proof_substitute_v1 lam01 zall);", "closed-reindexed-lambda")
	check(chosen().replace("sp b r bx s", "sp b rs bx s") + "#root main pi01;", "changed-domain-choice", False)
	check(chosen() + "alt := #proof_scoped_f_v1 (#proof_f_v1 at #TOTAL #empty_effects) bs rs; bad := #proof_scoped_pi_v1 sp b r bx (#proof_weaken_v1 alt g2); #root main bad;", "changed-codomain-choice", False)
	# Both boundaries below are valid and have identical endpoint maps. Only
	# their selected ambient centers differ; changing both Bx and S must reject.
	changed_prefix = chosen(True).replace("wb := #proof_weaken_v1 b g2", "wb := #proof_weaken_v1 bs g2").replace("ct := #proof_scoped_action_v1 at b", "ct := #proof_scoped_action_v1 at bs")
	check(changed_prefix + "#root main bx;", "valid-alternate-prefix")
	check(changed_prefix + "#root main pi01;", "changed-prefix", False)
	# A formal source binder can also be the free left destination variable.
	shared_binder = closed().replace("#binder x0; ", "").replace("x0", "x")
	check(shared_binder + identity() + "#root main lam01;", "shared-formal-and-free-identity")
	check(closed() + identity() + application() + "#root main app01;", "application-beta")
	check(closed() + identity() + application() + """ft := #proof_f_v1 (#proof_family_instance_v1 r a a) #TOTAL #empty_effects;
main := #proof_confirmation_v1 ft w (#proof_return_v1 pa); #root main main;
""", "application-confirmation")
	for name, text in {
		"wrong-phase": closed().replace("sp b r bx s", "sp b s bx s") + "#root main pi01;",
		"wrong-frame": closed().replace("sp b r bx s", "sp b r bx (#proof_diagonal_family_v1 sf)") + "#root main pi01;",
		"wrong-boundary": closed().replace("sp b r bx s", "sp b r wb s") + "#root main pi01;",
		"wrong-domain": closed().replace("sp b r bx s", "sp b (#proof_diagonal_family_v1 (#proof_universe_v1 e @)) bx s") + "#root main pi01;",
		"wrong-body-witness": closed() + identity().replace("lam b pi01 bx m01", "lam b pi01 bx ret") + "#root main lam01;",
		"wrong-body-boundary": closed() + identity().replace("lam b pi01 bx m01", "lam b pi01 wb m01") + "#root main lam01;",
		"wrong-lambda-family": closed() + identity().replace("lam b pi01 bx m01", "lam b s bx m01") + "#root main lam01;",
		"wrong-application-witness": closed() + identity() + application().replace("app b f01 w", "app b f01 (#proof_return_v1 a)") + "#root main app01;",
	}.items():
		check(text, name, False)

	# A second, independently typed center can be computed from an ambient
	# quoted function. Bx is valid, but the Pi frame still selects its own p.
	other_center = closed() + identity() + """#binder qf; #binder y0; #binder y1; #binder pp;
qt := #proof_u_v1 (#proof_normalize_v1 (#proof_family_instance_v1 pi01 lam lam));
dq := #proof_context_extend_v1 e qt qf;
h0 := #proof_context_extend_v1 dq (#proof_weaken_v1 u dq) y0;
h1 := #proof_context_extend_v1 h0 (#proof_weaken_v1 u h0) y1;
ht := #proof_family_instance_v1 (#proof_weaken_v1 r h1) (#proof_variable_v1 h1 y0) (#proof_variable_v1 h1 y1);
h2 := #proof_context_extend_v1 h1 ht pp;
bq := #proof_boundary_empty_v1 dq;
wbq := #proof_weaken_v1 bq h2;
mlq := #proof_map_extend_v1 (#proof_boundary_left_v1 wbq) gx (#proof_variable_v1 h2 y0);
mrq := #proof_map_extend_v1 (#proof_boundary_right_v1 wbq) gx (#proof_variable_v1 h2 y1);
q0 := #proof_application_v1 (#proof_force_v1 (#proof_variable_v1 h2 qf)) (#proof_variable_v1 h2 y0);
q1 := #proof_application_v1 q0 (#proof_variable_v1 h2 y1);
qc := #proof_extract_v1 (#proof_application_v1 q1 (#proof_variable_v1 h2 pp));
bxq := #proof_boundary_extend_v1 wbq mlq mrq (#proof_weaken_v1 r h2) qc;
sq := #proof_scoped_f_v1 sf bxq (#proof_weaken_v1 r h2);
qpi := #proof_scoped_pi_v1 sp bq (#proof_weaken_v1 r dq) bxq sq;
qv := #proof_scoped_action_v1 (#proof_variable_v1 gx x) bxq;
qm := #proof_scoped_return_v1 ret bxq sq qv;
qlam := #proof_scoped_lambda_v1 lam bq (#proof_weaken_v1 pi01 dq) bxq qm;
"""
	check(other_center + "#root main bxq;", "valid-alternate-center")
	check(other_center + "#root main qpi;", "changed-selected-center", False)
	check(other_center + "#root main qlam;", "changed-lambda-center", False)

	# A checked canonical lambda-action descriptor is consumed without source.
	provider = check(closed() + identity() + r"""pt := #pi #U1 (\x => #F #TOTAL #empty_effects #U1);
lt := #lambda #U1 (\x => #RETURN x);
pf := #act_scope #boundary_empty pt;
exported := #inferred_v1 lam01 (#sequent_v1 #computation_judgement_v1 #context_empty_v1
 (#act_scope #boundary_empty lt) (pf lt lt)); #root exported exported;
""", "provider", root="exported")
	source, output = work / "consumer.p", work / "consumer.a"
	source.write_text("#import exported; main := exported @ @ @;")
	output.write_bytes(b"previous output\n")
	run([compiler, "--imports", provider, source, output], False)
	assert output.read_bytes() == b"previous output\n"
	source.write_text("#import exported; main := exported @ @ (#Act @); main :: @ == @;")
	run([compiler, "--imports", provider, source, output])
	source.unlink()
	provider.unlink()
	run([checker, output, "main"])
	assert b"#source_" not in artifact_bytes(output)

print("pi-action: prescribed constant/dependent families, lambda/application witnesses, beta confirmation, invalid premises and fresh source/provider admission passed")
