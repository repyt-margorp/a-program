#!/usr/bin/env python3
"""Generate native evidence with shared elaboration and export no programs."""

import pathlib
import re
import subprocess
import sys
import tempfile

from artifact import graph, statements
from artifact import artifact_text
from artifact import artifact_bytes

solver, checker, reader, compiler = [pathlib.Path(arg).resolve() for arg in sys.argv[1:]]

with tempfile.TemporaryDirectory(prefix="ir-rewrite-generation-") as directory:
	work = pathlib.Path(directory)

	def run(args, code=0):
		result = subprocess.run(list(map(str, args)), capture_output=True, timeout=60)
		assert result.returncode == code, (args, result.returncode, result.stdout, result.stderr)
		return result

	def advance(source, target, fuel=1000000, validation=1000000, code=0, fresh=False):
		result = run([solver, *(["--fresh"] if fresh else []), "--reduce", "T", source, "main", target, validation, fuel], code)
		if code == 1:
			return result
		match = re.fullmatch(rb"(reduced|pending|validating|failed|blocked): validation=(\d+) work=(\d+); artifact saved\n", result.stdout)
		assert match, result.stdout
		return match[1].decode(), int(match[2]), int(match[3])

	def compile_text(text, name, providers=()):
		source, artifact = work / (name + ".p"), work / (name + ".a")
		source.write_text(text)
		args = [compiler]
		for provider in providers:
			args += ["--imports", provider]
		run([*args, source, artifact]); source.unlink()
		return artifact

	def native(text, name):
		source, artifact = work / (name + ".txt"), work / (name + ".a")
		source.write_text(text); run([reader, source, artifact]); source.unlink()
		run([checker, artifact, "main"])
		return artifact

	def job(artifact):
		_, _, roots, spine, _ = graph(artifact)
		candidates = [(root, spine(reference)[1]) for root, reference in roots.items() if spine(reference)[0] == "#verification_request_v1"]
		assert len(candidates) == 1
		return candidates[0][1], spine

	def change_argument(text, definitions, alias, value):
		before = definitions[alias]; fields = before.split(); assert len(fields) == 2
		return text.replace(f"{alias} := {before};", f"{alias} := {fields[0]} {value};")

	whole, partial, final = [work / name for name in ["whole.a", "partial.a", "final.a"]]
	programs = [
		("#U1 -> #U1", "\\x:#U1 => #EXTRACT ((\\y:#U1 => y) x)"),
		("(A:#U1) -> A -> A", "\\A:#U1 => \\x:A => #EXTRACT ((\\y:A => y) x)"),
		("#U0 -> #U0", "(\\A:#U1 => \\x:A => #EXTRACT ((\\y:A => y) x)) #U0"),
	]
	for index, (type_, code) in enumerate(programs):
		initial = compile_text(f"T := {type_}; main := {code}; alias := main; main :: T;", "program" + str(index))
		original = statements(initial)
		state, _, steps = advance(initial, whole); assert state == "reduced"
		assert all(statement in statements(whole) for statement in original)
		assert not any(marker in artifact_bytes(whole) for marker in [b"#proof_generate_", b"#generate_rewrite_", b"#generated_rewrite_", b"#elaboration_", b"#elaborate_", b"#proof_compile_"])
		run([checker, whole, "main"]); run([checker, whole, "_reduction0"])
		advance(whole, final); assert final.read_bytes() == whole.read_bytes(), "normal code grew generation history"
		for cut in sorted({0, 1, 17, steps // 2, steps - 1}):
			assert advance(initial, partial, cut)[0] == "pending"
			before = partial.read_bytes(); assert b"#root _reduction0 " not in artifact_bytes(before)
			assert b"#proof_generate_rewrite_v1" in artifact_bytes(before)
			run([reader, partial, final]); assert final.read_bytes() == before, "inert reader needed the producer"
			run([checker, partial, "main"], 1)
			assert advance(partial, final, 0, 0) == ("validating", 0, 0) and final.read_bytes() == before
			assert advance(partial, final, steps - cut)[0] == "reduced" and final.read_bytes() == whole.read_bytes()
		# Generated identity traces govern replay, not only its displayed term.
		assert advance(initial, partial, steps // 2)[0] == "pending"
		text, definitions, roots, spine, _ = graph(partial); fields, _ = job(partial)
		head, strategy = spine(fields[1]); assert head == "#verification_fresh_v2"
		head, events = spine(strategy[0]); assert head == "#fresh_object_v1" and len(events) == 2
		prefix = definitions[strategy[0]].split()[0]
		input_binder = re.search(r"^#binder (\w+);$", artifact_text(initial), re.MULTILINE)[1]
		bad_texts = [
			change_argument(text, definitions, prefix, input_binder),
			change_argument(text, definitions, fields[1], "#fresh_objects_empty_v1"),
			change_argument(text, definitions, roots[next(name for name, ref in roots.items() if spine(ref)[0] == "#verification_request_v1")], "#context_empty_v1"),
		]
		for number, bad_text in enumerate(bad_texts):
			bad = work / f"bad-{index}-{number}.a"; bad.write_text(bad_text)
			final.write_bytes(b"previous output\n"); advance(bad, final, code=1)
			assert final.read_bytes() == b"previous output\n"
			assert advance(bad, final, fresh=True)[0] == "reduced"
			assert artifact_text(final) == artifact_text(whole)
			run([checker, final, "main"]); run([checker, final, "_reduction0"])
		# Manifest kind is part of the checking contract even with identical names.
		_, registry = spine(fields[0]); cursor = registry[3]
		while True:
			head, entry = spine(cursor); assert head == "#verification_rule_v2" and len(entry) == 5
			if spine(entry[0])[0] == "#proof_generate_rewrite_v1":
				assert spine(entry[3])[0] == "#u64_1"
				kind_node = definitions[cursor].split()[0]
				bad = work / "bad-kind.a"; bad.write_text(change_argument(text, definitions, kind_node, "#u64_0"))
				final.write_bytes(b"previous output\n"); assert b"registry" in advance(bad, final, code=1).stderr
				assert final.read_bytes() == b"previous output\n"
				break
			cursor = entry[4]
		initial.unlink()
		assert advance(partial, final)[0] == "reduced" and final.read_bytes() == whole.read_bytes()
	# Logical universe levels extend beyond words while checkpoint fuel/counts
	# remain checked uint64 metadata. The source is deleted before native Solve.
	large = "9999999999999999999999999999999999999999"
	initial = compile_text(f"T := #U{large} -> #U{large}; main := \\x:#U{large} => #EXTRACT ((\\y:#U{large} => y) x); main :: T;", "large-level-action")
	state, _, steps = advance(initial, whole); assert state == "reduced"
	assert advance(initial, partial, steps // 2)[0] == "pending"; initial.unlink()
	assert advance(partial, final, steps - steps // 2)[0] == "reduced" and final.read_bytes() == whole.read_bytes()
	run([checker, final, "main"]); run([checker, final, "_reduction0"])

	# Open native contexts and an ambient value are reconstructed from their
	# native derivations, without a source environment or a precomputed witness.
	ambient = native("""#artifact v1; #binder A; #binder y; #binder x; #binder z;
e := #proof_context_empty_v1;
ua := #proof_universe_v1 e #U1;
ga := #proof_context_extend_v1 e ua A;
a := #proof_value_type_v1 (#proof_variable_v1 ga A);
gy := #proof_context_extend_v1 ga a y;
ay := #proof_weaken_v1 a gy;
gx := #proof_context_extend_v1 gy ay x;
ax := #proof_weaken_v1 a gx;
gz := #proof_context_extend_v1 gx ax z;
inner := #proof_lambda_v1 ax (#proof_return_v1 (#proof_variable_v1 gz z)) z;
body := #proof_application_v1 inner (#proof_variable_v1 gx y);
#root T (#proof_pi_v1 ay (#proof_f_v1 ax #TOTAL #empty_effects) x);
#root main (#proof_lambda_v1 ay body x);
""", "ambient")
	state, _, steps = advance(ambient, whole); assert state == "reduced"
	advance(ambient, partial, steps // 2); ambient.unlink(); advance(partial, final, steps - steps // 2)
	assert final.read_bytes() == whole.read_bytes(); run([checker, final, "_reduction0"])

	provider = compile_text("PType := #U1 -> #U1; f := \\x:#U1 => #EXTRACT ((\\y:#U1=>y) x);", "provider")
	consumer = compile_text("#import PType; #import f; T := PType; main := f; main :: T;", "consumer", [provider])
	provider.unlink()
	state, _, steps = advance(consumer, whole); assert state == "reduced"
	advance(consumer, partial, steps // 2); consumer.unlink(); advance(partial, final, steps - steps // 2)
	assert whole.read_bytes() == final.read_bytes(); run([checker, final, "_reduction0"])

	# Derived CF reflexivity admits partial computation evidence without
	# executing its residual, asserting totality or granting VALUE extraction.
	partial_base = """#artifact v1; #binder u;
e := #proof_context_empty_v1;
f := #proof_f_v1 (#proof_universe_v1 e #U1) #UNSPECIFIED #empty_effects;
g := #proof_context_extend_v1 e (#proof_u_v1 f) u;
#root T (#proof_weaken_v1 f g);
"""
	partial_value = native(partial_base + """
#root main (#proof_force_v1 (#proof_variable_v1 g u));
""", "partial-computation")
	assert advance(partial_value, final)[0] == "reduced"
	assert b"#root _reduction0 " not in artifact_bytes(final), "normal residual grew duplicate equality history"
	partial_redex = native(partial_base + """#binder x;
domain := #proof_universe_v1 g #U1;
gx := #proof_context_extend_v1 g domain x;
body := #proof_force_v1 (#proof_variable_v1 gx u);
fn := #proof_lambda_v1 domain body x;
arg := #proof_type_value_v1 (#proof_universe_v1 g @);
#root main (#proof_application_v1 fn arg);
""", "partial-redex")
	state, _, steps = advance(partial_redex, whole); assert state == "reduced"
	assert b"#root _reduction0 " in artifact_bytes(whole)
	_, _, roots, spine, _ = graph(whole)
	_, fields = spine(roots["_reduction0"]); _, sequent = spine(fields[1])
	assert spine(sequent[0])[0] == "#computation_judgement_v1"
	assert advance(partial_redex, partial, steps // 2)[0] == "pending"; partial_redex.unlink()
	assert advance(partial, final, steps - steps // 2)[0] == "reduced" and final.read_bytes() == whole.read_bytes()
	run([checker, final, "_reduction0"])

	# Checked program data cannot be smuggled through a native guard premise.
	stage = work / "stage-dependency.a"
	stage.write_text("#artifact v1; e := #proof_context_empty_v1; a := #proof_universe_v1 e #U1; "
		"v := #proof_type_value_v1 (#proof_universe_v1 e @); "
		"p := #proof_generate_rewrite_v1 a v #rewrite_label_v1_main #rewrite_label_v1_T; "
		"d := #proof_require_v1 p v; #root T a; #root main d;")
	final.write_bytes(b"previous output\n"); advance(stage, final, code=1); assert final.read_bytes() == b"previous output\n"
	stage.write_text("#artifact v1; e := #proof_context_empty_v1; v := #proof_type_value_v1 (#proof_universe_v1 e @); "
		"p := #proof_compile_module_v1 #elaboration_empty_v1; "
		"d := #inferred_v1 (#proof_require_v1 p v) (#sequent_v1 #value_judgement_v1 #context_empty_v1 @ #U1); #root main d;")
	run([reader, stage, partial]); run([checker, partial, "main"], 1)
	run([compiler, stage, final], 1); assert final.read_bytes() == b"previous output\n"
	# A fabricated data envelope cannot stand in for an expanded certificate.
	stage.write_text("#artifact v1; e := #proof_context_empty_v1; a := #proof_universe_v1 e #U1; "
		"v := #proof_type_value_v1 (#proof_universe_v1 e @); "
		"d := #inferred_v1 v (#sequent_v1 #data_judgement_v1 #context_empty_v1 @ #generated_rewrite_v1); "
		"#root T a; #root main d;")
	run([reader, stage, partial]); run([checker, partial, "main"], 1)
	advance(partial, final, code=2); assert b"#root _reduction0 " not in artifact_bytes(final)
	stage.write_text(artifact_text(stage).replace("#inferred_v1 v", "#inferred_v1 (#generate_rewrite_finish_v1 (#sequent_v1 #local_judgement_v1 #context_empty_v1 @ @))"))
	run([reader, stage, partial]); run([checker, partial, "main"], 1)
	advance(partial, final, code=2); assert b"#root _reduction0 " not in artifact_bytes(final)
	print("generation: shared IR elaboration, automatic Pi/dependent/ambient actions, expanded native evidence, inert readers, governed binders/kinds, stage export rejection and zero/split/whole source-free work passed")
