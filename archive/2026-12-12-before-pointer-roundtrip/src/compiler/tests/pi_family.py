import pathlib
import subprocess
import sys
import tempfile
from artifact import artifact_bytes

reader, checker, compiler = map(pathlib.Path, sys.argv[1:4])


def closed(level=1, codomain="constant", frame="correct"):
	text = f"""#artifact v1; #binder x0; #binder x1; #binder p;
e := #proof_context_empty_v1;
u := #proof_universe_v1 e #U{level};
r := #proof_diagonal_family_v1 u;
g0 := #proof_context_extend_v1 e u x0;
g1 := #proof_context_extend_v1 g0 (#proof_weaken_v1 u g0) x1;
rp := #proof_family_instance_v1 (#proof_weaken_v1 r g1) (#proof_variable_v1 g1 x0) (#proof_variable_v1 g1 x1);
"""
	ptype = "rp" if frame == "correct" else "(#proof_weaken_v1 u g1)"
	text += f"g2 := #proof_context_extend_v1 g1 {ptype} p;\n"
	ctype = "(#proof_weaken_v1 u g2)" if codomain == "constant" else f"(#proof_value_type_v1 (#proof_variable_v1 g2 {codomain}))"
	text += f"f := #proof_f_v1 {ctype} #TOTAL #empty_effects;\n"
	text += "c := #proof_diagonal_family_v1 f; rel := #proof_pi_family_v1 r c;\n"
	return text


def witness():
	return """left := #proof_lambda_v1 u (#proof_return_v1 (#proof_variable_v1 g0 x0)) x0;
lp := #proof_lambda_v1 rp (#proof_return_v1 (#proof_variable_v1 g2 p)) p;
l1 := #proof_lambda_v1 (#proof_weaken_v1 u g0) lp x1;
w := #proof_lambda_v1 u l1 x0;
target := #proof_normalize_v1 (#proof_family_instance_v1 rel left left);
main := #proof_convert_v1 w target; #root main main;
"""


def chosen():
	return """#artifact v1; #binder rvar; #binder svar; #binder t; #binder x0; #binder x1; #binder p;
e := #proof_context_empty_v1;
u1 := #proof_universe_v1 e #U1; u2 := #proof_universe_v1 e #U2;
rtype := #proof_family_instance_v1 (#proof_diagonal_family_v1 u2) u1 u1;
gr := #proof_context_extend_v1 e rtype rvar;
gs := #proof_context_extend_v1 gr (#proof_weaken_v1 rtype gr) svar;
u := #proof_weaken_v1 u1 gs;
rdom := #proof_value_family_v1 (#proof_variable_v1 gs rvar);
sdom := #proof_value_family_v1 (#proof_variable_v1 gs svar);
gt := #proof_context_extend_v1 e u2 t;
tt := #proof_value_type_v1 (#proof_variable_v1 gt t);
sf := #proof_f_v1 tt #TOTAL #empty_effects;
m0 := #proof_map_empty_v1 gs; mt := #proof_map_extend_v1 m0 gt u;
b0 := #proof_boundary_empty_v1 gs; fu := #proof_diagonal_family_v1 (#proof_weaken_v1 u2 gs);
br := #proof_boundary_extend_v1 b0 mt mt fu (#proof_variable_v1 gs rvar);
bs := #proof_boundary_extend_v1 b0 mt mt fu (#proof_variable_v1 gs svar);
cr := #proof_scoped_f_v1 sf br rdom; cs := #proof_scoped_f_v1 sf bs sdom;
g0 := #proof_context_extend_v1 gs u x0;
g1 := #proof_context_extend_v1 g0 (#proof_weaken_v1 u g0) x1;
rp := #proof_family_instance_v1 (#proof_weaken_v1 rdom g1) (#proof_variable_v1 g1 x0) (#proof_variable_v1 g1 x1);
g2 := #proof_context_extend_v1 g1 rp p;
c := #proof_weaken_v1 cr g2;
rel := #proof_pi_family_v1 rdom c;
alt := #proof_pi_family_v1 rdom (#proof_weaken_v1 cs g2);
"""


with tempfile.TemporaryDirectory(prefix="a-program-pi-family-") as directory:
	work = pathlib.Path(directory)

	def run(args, valid=True):
		result = subprocess.run([str(a) for a in args], capture_output=True)
		assert (result.returncode == 0) == valid, (args, result.stdout, result.stderr)
		return result

	def artifact(text, name, valid=True, root="main"):
		source = work / (name + "-input.a")
		output = work / (name + ".a")
		source.write_text(text)
		run([reader, source, output])
		source.unlink()
		before = output.read_bytes()
		run([checker, output, root], valid)
		assert output.read_bytes() == before
		resaved = work / (name + "-resaved.a")
		run([reader, output, resaved])
		assert resaved.read_bytes() == before
		return output

	artifact(closed() + witness(), "identity")
	# Eliminate a chosen computation-family witness through three ordinary Pi
	# applications, then confirm its beta result without assuming Act(Pi).
	pointwise = """a := #proof_universe_v1 e @;
pa := #proof_reflexivity_v1 u a;
a0 := #proof_application_v1 w a;
a1 := #proof_application_v1 a0 a;
app := #proof_application_v1 a1 pa;
ft := #proof_f_v1 (#proof_family_instance_v1 r a a) #TOTAL #empty_effects;
result := #proof_return_v1 pa;
confirmed := #proof_confirmation_v1 ft app result;
#root main confirmed;
"""
	artifact(closed() + witness() + pointwise, "pointwise-application")
	artifact((closed() + witness() + pointwise).replace("#proof_application_v1 a1 pa", "#proof_application_v1 a1 a"), "pointwise-wrong-witness", False)
	artifact((closed() + witness() + pointwise).replace("#proof_application_v1 a1 pa", "#proof_application_v1 a1 (#proof_return_v1 pa)"), "pointwise-wrong-phase", False)
	artifact(closed(2**64 - 2) + witness(), "maximum-bound")
	artifact((closed() + witness()).replace("x0", "a0").replace("x1", "a1"), "renamed-formals")
	artifact(chosen() + witness(), "chosen-correspondence")
	artifact(chosen() + "#root main alt;", "alternate-family")
	artifact(chosen() + witness() + "bad := #proof_convert_v1 w (#proof_normalize_v1 (#proof_family_instance_v1 alt left left)); #root main bad;", "different-codomain-choice", False)
	artifact(chosen() + "bad := #proof_pi_family_v1 sdom c; #root main bad;", "different-domain-choice", False)
	for name, text in {
		"wrong-witness-domain": closed(frame="wrong") + "#root main rel;",
		"left-endpoint-depends-right": closed(codomain="x1") + "#root main rel;",
		"right-endpoint-depends-left": closed(codomain="x0") + "#root main rel;",
		"wrong-domain-phase": closed() + "main := #proof_pi_family_v1 c c; #root main main;",
		"too-short-frame": closed().replace("#proof_weaken_v1 u g2", "#proof_weaken_v1 u g1") + "#root main rel;",
		"not-value-universe": closed() + "main := #proof_family_value_v1 rel; #root main main;",
	}.items():
		artifact(text, name, False)

	provider_text = closed() + r"""exported := #inferred_v1 rel
(#sequent_v1 #local_judgement_v1 #context_empty_v1
 (#pi_family_v1 #U1 #U1 (#Act #U1) (\x0 => \x1 => \p => #Act (#F #TOTAL #empty_effects #U1)))
 (#computation_family_v1 (#pi #U1 (\x0 => #F #TOTAL #empty_effects #U1)) (#pi #U1 (\x1 => #F #TOTAL #empty_effects #U1)) #U2));
#root exported exported;
"""
	provider = artifact(provider_text, "provider", root="exported")
	artifact(provider_text.rsplit("#U2", 1)[0] + "#U1" + provider_text.rsplit("#U2", 1)[1], "forged-bound", False, root="exported")
	source, output = work / "consumer.p", work / "consumer.a"
	source.write_text("#import exported; id := \\x:#U1 => x; main := \\x0:#U1 => \\x1:#U1 => \\p:(x0==x1) => x0; main :: exported id id;")
	output.write_bytes(b"previous output\n")
	run([compiler, "--imports", provider, source, output], False)
	assert output.read_bytes() == b"previous output\n"
	source.write_text("#import exported; id := \\x:#U1 => x; main := \\x0:#U1 => \\x1:#U1 => \\p:(x0==x1) => p; main :: exported id id;")
	run([compiler, "--imports", provider, source, output])
	source.unlink()
	provider.unlink()
	run([checker, output, "main"])
	assert b"#source_" not in artifact_bytes(output)

print("pi-family: computational function families, distinct chosen correspondences, endpoint independence, maximum bounds, forged claims and source-free provider use passed")
