#!/usr/bin/env python3
"""Consume checked equality witnesses without inventing actions or reflection."""

import pathlib
import re
import subprocess
import sys
import tempfile

from artifact import graph, statements, descriptor_fields
from artifact import artifact_text
from artifact import artifact_bytes

solver, checker, reader, compiler = [pathlib.Path(arg).resolve() for arg in sys.argv[1:]]

with tempfile.TemporaryDirectory(prefix="ir-rewrite-confirmation-") as directory:
	work = pathlib.Path(directory)

	def run(args, code=0):
		result = subprocess.run(list(map(str, args)), capture_output=True, timeout=60)
		assert result.returncode == code, (args, result.returncode, result.stdout, result.stderr)
		return result

	def advance(source, target, fuel=1000000, validation=1000000, witness="w", root="main", type_root="T", code=0, fresh=False):
		args = [solver, *(["--fresh"] if fresh else []), "--reduce", type_root]
		if witness is not None:
			args += ["--confirm", witness]
		result = run([*args, source, root, target, validation, fuel], code)
		if code == 1:
			return result
		match = re.fullmatch(rb"(reduced|pending|validating|blocked|failed): validation=(\d+) work=(\d+); artifact saved\n", result.stdout)
		assert match, result.stdout
		return match[1].decode(), int(match[2]), int(match[3])

	def descriptor(path, name):
		_, _, roots, spine, _ = graph(path)
		fields = descriptor_fields(spine, roots[name])
		head, sequent = spine(fields[1]); assert head == "#sequent_v1" and len(sequent) == 4
		return fields[0], sequent

	def compile_text(text, name, providers=()):
		source, target = work / (name + ".p"), work / (name + ".a")
		source.write_text(text)
		args = [compiler]
		for provider in providers:
			args += ["--imports", provider]
		run([*args, source, target]); source.unlink()
		return target

	def check_native(text, name, valid=True):
		source, target = work / (name + ".txt"), work / (name + ".a")
		source.write_text(text); run([reader, source, target]); source.unlink()
		run([checker, target, "main"], 0 if valid else 1)
		return target

	whole, pending, final = [work / name for name in ["whole.a", "pending.a", "final.a"]]
	cases = [
		("#U1 -> #U1", "\\x:#U1 => #EXTRACT ((\\y:#U1 => y) x)"),
		("(A:#U1) -> A -> A", "\\A:#U1 => \\x:A => #EXTRACT ((\\y:A => y) x)"),
		("(m:#U (#F #TOTAL #empty_effects #U1)) -> #U1",
			"\\m:#U (#F #TOTAL #empty_effects #U1) => #EXTRACT (#BIND (#FORCE m) (\\A:#U1 => #RETURN A))"),
	]
	for index, (type_, code) in enumerate(cases):
		initial = compile_text(f"T := {type_}; main := {code}; w := #Act main; other := #FORCE (#THUNK w); main :: T;", "pi" + str(index))
		original = statements(initial)
		assert advance(initial, final, witness=None)[0] == "reduced"
		run([checker, final, "_reduction0"])
		for witness in ["w", "other"]:
			state, _, steps = advance(initial, whole, witness=witness); assert state == "reduced"
			assert descriptor(whole, "_reduction0")[1][2] == descriptor(whole, witness)[1][2], "chosen witness was replaced"
			assert descriptor(whole, "w")[1][2] != descriptor(whole, "other")[1][2], "witnesses collapsed"
			assert descriptor(whole, "main")[1][2] != descriptor(whole, witness)[1][2]
			assert all(statement in statements(whole) for statement in original)
			run([checker, whole, "main"]); run([checker, whole, "_reduction0"])
			advance(whole, final, witness=witness); assert final.read_bytes() == whole.read_bytes()
			run([reader, whole, final]); assert final.read_bytes() == whole.read_bytes()
			for cut in sorted({0, 1, 17, steps // 2, steps - 1}):
				assert advance(initial, pending, cut, witness=witness)[0] == "pending"
				before = pending.read_bytes(); assert b"#root _reduction0 " not in artifact_bytes(before)
				assert advance(pending, final, 0, 0, witness=witness) == ("validating", 0, 0) and final.read_bytes() == before
				assert advance(pending, final, steps - cut, witness=witness)[0] == "reduced" and final.read_bytes() == whole.read_bytes()
		# The saved certificate commits to the chosen evidence, not only its type.
		advance(initial, pending, 17)
		final.write_bytes(b"previous output\n")
		advance(pending, final, witness="other", code=1); assert final.read_bytes() == b"previous output\n"
		assert advance(pending, final, witness="other", fresh=True)[0] == "reduced"
		advance(initial, whole, witness="other"); assert final.read_bytes() == whole.read_bytes()
		# An automatic task cannot silently acquire a different explicit witness.
		advance(initial, pending, 17, witness=None)
		advance(pending, final, code=1)
		assert advance(pending, final, fresh=True)[0] == "reduced"
		if not index:
			# Explicit ambient assumptions supply two different computation paths.
			# Reuse the provider's native proofs; no source elaborator runs here.
			type_proof, _ = descriptor(initial, "T")
			term_proof, _ = descriptor(initial, "main")
			ambient = artifact_text(initial) + f"""
#binder pp; #binder qq;
ce := #proof_context_empty_v1;
it := #proof_family_instance_v1 (#proof_diagonal_family_v1 {type_proof}) {term_proof} {term_proof};
ut := #proof_u_v1 it;
gp := #proof_context_extend_v1 ce ut pp;
gq := #proof_context_extend_v1 gp (#proof_weaken_v1 ut gp) qq;
#root ambientT (#proof_weaken_v1 {type_proof} gq);
#root ambient (#proof_weaken_v1 {term_proof} gq);
#root left (#proof_force_v1 (#proof_variable_v1 gq pp));
#root right (#proof_force_v1 (#proof_variable_v1 gq qq));
"""
			ambient = check_native(ambient, "ambient")
			observations = []
			for witness in ["left", "right"]:
				state, _, count = advance(ambient, whole, witness=witness, root="ambient", type_root="ambientT"); assert state == "reduced"
				_, _, _, spine, _ = graph(whole)
				head, fields = spine(descriptor(whole, "_reduction0")[1][2]); assert head == "#FORCE" and len(fields) == 1
				observations.append(spine(fields[0])[0])
				advance(ambient, pending, count // 2, witness=witness, root="ambient", type_root="ambientT")
				advance(pending, final, count - count // 2, witness=witness, root="ambient", type_root="ambientT")
				assert whole.read_bytes() == final.read_bytes()
				run([checker, final, "_reduction0"])
			assert observations[0] != observations[1]

	# A native provider supplies the function/type; original provider and consumer
	# files are absent before native work, including explicit evidence admission.
	provider = compile_text("T := #U1 -> #U1; f := \\x:#U1 => #EXTRACT ((\\y:#U1 => y) x);", "provider")
	initial = compile_text("#import T; #import f; Typ := T; main := f; w := #Act main;", "consumer", [provider])
	provider.unlink()
	assert advance(initial, whole, type_root="Typ")[0] == "reduced"
	advance(initial, pending, 17, type_root="Typ"); initial.unlink()
	assert advance(pending, final, type_root="Typ")[0] == "reduced" and final.read_bytes() == whole.read_bytes()
	run([checker, final, "_reduction0"])

	# Compilation consumes accumulated facts: produce a reduction equality,
	# import it as a checked witness, apply first-order Act, transport a type,
	# and publish another reduction equality. No source/provider survives resume.
	provider = compile_text("T := #U2; old := #EXTRACT ((\\A:#U2 => A) #U1); main := old; main :: T;", "facts-provider")
	first = work / "first-fact.a"
	assert advance(provider, first, witness=None)[0] == "reduced"
	consumer = compile_text("#import old; #import main; #import _reduction0; "
		"id := \\A:#U2 => A; eq0 := _reduction0; "
		"eq1 := #EXTRACT ((#Act id) old main eq0); eq1 :: old == main; "
		"V := #U1; value := #trr eq1 @; value :: V; before := value;",
		"facts-consumer", [first])
	provider.unlink(); first.unlink()
	for label in ["eq0", "eq1", "value"]:
		run([checker, consumer, label])
	old_statements = statements(consumer)
	state, _, steps = advance(consumer, whole, witness=None, root="value", type_root="V")
	assert state == "reduced" and all(s in statements(whole) for s in old_statements)
	for label in ["eq0", "eq1", "value", "_reduction0"]:
		run([checker, whole, label])
	assert advance(consumer, pending, steps // 2, witness=None, root="value", type_root="V")[0] == "pending"
	# A new colon statement grants no authority to an otherwise valid fact.
	forged = work / "forged-fact.a"
	forged.write_text(artifact_text(consumer) + "\neq1 ::: #U1;\n")
	run([checker, forged, "value"], 1)
	bad_source = work / "bad-fact-consumer.p"; bad_source.write_text("#import eq1; main := eq1;")
	final.write_bytes(b"previous output\n")
	run([compiler, "--imports", forged, bad_source, final], 1)
	assert final.read_bytes() == b"previous output\n"
	consumer.unlink()
	assert advance(pending, final, steps - steps // 2, witness=None, root="value", type_root="V")[0] == "reduced"
	assert final.read_bytes() == whole.read_bytes()
	third = compile_text("#import before; #import value; #import eq1; #import _reduction0; "
		"previous := eq1; main := _reduction0; main :: before == value;", "next-fact", [final])
	whole.unlink(); pending.unlink(); final.unlink()
	run([checker, third, "previous"]); run([checker, third, "main"])

	# At the same endpoint types, a chosen family R is not the canonical Act A.
	# Distinct assumptions p0/p1 at the canonical identity remain distinct values.
	chosen = """#artifact v1; #binder A; #binder R; #binder x; #binder p; #binder p0; #binder p1;
e := #proof_context_empty_v1;
u := #proof_universe_v1 e #U1;
gA := #proof_context_extend_v1 e u A;
a := #proof_value_type_v1 (#proof_variable_v1 gA A);
rr := #proof_family_instance_v1 (#proof_diagonal_family_v1 (#proof_weaken_v1 u gA)) (#proof_variable_v1 gA A) (#proof_variable_v1 gA A);
gR := #proof_context_extend_v1 gA rr R;
gx := #proof_context_extend_v1 gR (#proof_weaken_v1 a gR) x;
r := #proof_value_family_v1 (#proof_variable_v1 gx R);
rp := #proof_family_instance_v1 r (#proof_variable_v1 gx x) (#proof_variable_v1 gx x);
gp := #proof_context_extend_v1 gx rp p;
cp := #proof_family_instance_v1 (#proof_diagonal_family_v1 (#proof_weaken_v1 a gp)) (#proof_variable_v1 gp x) (#proof_variable_v1 gp x);
g0 := #proof_context_extend_v1 gp cp p0;
g1 := #proof_context_extend_v1 g0 (#proof_weaken_v1 cp g0) p1;
#root T (#proof_weaken_v1 a g1);
#root main (#proof_extract_v1 (#proof_return_v1 (#proof_variable_v1 g1 x)));
#root w (#proof_variable_v1 g1 p0);
#root same (#proof_variable_v1 g1 p0);
#root other (#proof_variable_v1 g1 p1);
#root wrong (#proof_variable_v1 g1 p);
"""
	initial = check_native(chosen, "chosen")
	advance(initial, pending, 17)
	assert advance(pending, final, witness="same")[0] == "reduced"
	advance(initial, whole); assert whole.read_bytes() == final.read_bytes(), "an identical proof alias changed the task"
	results = []
	for witness in ["w", "other"]:
		assert advance(initial, whole, witness=witness)[0] == "reduced"
		run([checker, whole, "_reduction0"])
		_, _, _, spine, _ = graph(whole)
		results.append(spine(descriptor(whole, "_reduction0")[1][2])[0])
	assert results[0] != results[1], "different canonical paths were collapsed"
	assert advance(initial, final, witness="wrong", code=2)[0] == "failed"
	assert b"#root _reduction0 " not in artifact_bytes(final)
	# Exercise the assembler directly, without the CLI's derived conversion
	# certificate. Constructor shape cannot substitute for typed endpoint checks.
	stage = chosen + """
pt := #proof_weaken_v1 a g1;
old := #proof_extract_v1 (#proof_return_v1 (#proof_variable_v1 g1 x));
pn := #proof_reduce_v1 old;
pw := #proof_variable_v1 g1 p0;
bad := #proof_variable_v1 g1 p;
#root record (#proof_rewrite_v1 pt old pn pw #rewrite_label_v1_main #rewrite_label_v1_T);
"""
	check_native(stage, "direct-equality-record")
	check_native(stage.replace("pt old pn pw", "pt old pn bad"), "direct-foreign-family", False)
	check_native(stage.replace("pt old pn pw", "pt old pn (#proof_variable_v1 g1 x)"), "direct-non-equality", False)

	# Typed equality for another function and a value of the wrong phase cannot
	# stand in for the requested function's confirmation; there is no fallback.
	bad = compile_text("T := #U1 -> #U1; main := \\x:#U1 => #EXTRACT ((\\y:#U1=>y) x); f := \\x:#U1 => @; w := #Act f; value := @;", "wrong-evidence")
	for witness in ["w", "value"]:
		assert advance(bad, final, witness=witness, code=2)[0] == "failed"
		assert b"#root _reduction0 " not in artifact_bytes(final)
	for witness in ["missing", "_verification0"]:
		final.write_bytes(b"previous output\n"); advance(bad, final, witness=witness, code=1)
		assert final.read_bytes() == b"previous output\n"
	run([solver, "--confirm", "w", bad, "main", final, 1000000, 1000000], 1)
	assert final.read_bytes() == b"previous output\n"
	print("confirmation: checked Pi/dependent evidence, chosen witness identity, foreign-family/phase/endpoints, three-artifact equality accumulation/Act/transport, forged assurance rejection and fresh source-free zero/split/whole publication passed")
