#!/usr/bin/env python3
"""Check declared constructor congruence, selected paths and native replay."""

import pathlib
import re
import subprocess
import sys
import tempfile

from artifact import graph, statements
from artifact import artifact_text
from artifact import artifact_bytes

compiler, solver, checker, reader = [pathlib.Path(a).resolve() for a in sys.argv[1:]]
nat = "Nat := @{zero:*; succ:* -> *;}; "
pack = "Pack := @{pack:(A:@) -> A -> *;}; "

with tempfile.TemporaryDirectory(prefix="ir-constructor-action-") as directory:
	work = pathlib.Path(directory)

	def run(args, code=0):
		r = subprocess.run(list(map(str, args)), capture_output=True, timeout=120)
		assert r.returncode == code, (args, r.returncode, r.stdout, r.stderr)
		return r

	def compile_text(name, text, valid=True, providers=()):
		source, target = work / (name + ".p"), work / (name + ".a")
		source.write_text(text); target.write_bytes(b"previous output\n")
		run([compiler, *[arg for p in providers for arg in ["--imports", p]], source, target], 0 if valid else 1)
		source.unlink()
		if not valid:
			assert target.read_bytes() == b"previous output\n"
			return target
		run([checker, target, "main"])
		assert b"#proof_reflexivity_v1" in artifact_bytes(target)
		return target

	def certificate(path, label):
		_, _, roots, spine, _ = graph(path)
		return spine(roots[label])[1][0]

	def advance(source, target, fuel=1000000, validation=1000000, native=False):
		args = [solver, "--reduce", "T", source, "main", target, validation, fuel] if native else [compiler, "--fuel", validation, fuel, source, target]
		r = run(args)
		m = re.search(rb"(compiled|reduced|pending|validating): validation=(\d+) work=(\d+); artifact saved\n$", r.stdout)
		assert m, r.stdout
		return m[1].decode(), int(m[3])

	compile_text("constructor", nat + "main := #Act Nat.succ; main :: Nat.succ == Nat.succ;")
	compile_text("nullary", nat + "main := #Act Nat.zero;")
	compile_text("nested", nat + "f := \\n:Nat => Nat.succ (Nat.succ n); main := #Act f; main :: f == f;")
	compile_text("dependent-constructor", nat + pack + "main := #Act Pack.pack; main :: Pack.pack == Pack.pack;")
	compile_text("dependent-function", nat + pack + "f := \\A:@ => \\x:A => Pack.pack A x; main := #Act f; main :: f == f;")
	compile_text("open-congruence", nat + "f := \\n:Nat => Nat.succ n; "
		"main := \\x:Nat => \\y:Nat => \\p:(x==y) => (#Act f) x y p; "
		"main :: (x:Nat)->(y:Nat)->(p:(x==y))->(f x)==(f y);")
	closed_path = "#EXTRACT ((#Act Nat.succ) Nat.zero Nat.zero (#Act Nat.zero))"
	path_type = "(#EXTRACT (Nat.succ Nat.zero)) == (#EXTRACT (Nat.succ Nat.zero))"
	path_provider = compile_text("closed-path", nat + f"main := {closed_path}; main :: {path_type};")
	# The path introduction checks this exact typed action/application, then
	# fixed conversion. Its fields may retain typed reducible expressions.
	_, _, roots, spine, _ = graph(path_provider)
	fields = spine(spine(roots["main"])[1][1])[1]
	head, extracted = spine(fields[2]); assert head == "#EXTRACT"
	head, call = spine(extracted[0]); assert head == "#Act" and len(call) == 4
	head, ctor = spine(call[0]); assert head == "#data_constructor_v1"
	triples = "#data_arguments_empty_v1"
	for argument in reversed(call[1:]):
		triples = f"(#data_arguments_push_v1 {argument} {triples})"
	node = f"(#data_constructor_path_v1 {ctor[0]} {ctor[1]} {triples})"
	for name, parameter, valid in [
		("typed-fields", node, True),
		("changed-family", node.replace(ctor[0], "#data_indices_empty_v1", 1), False),
		("malformed-fields", f"(#data_constructor_path_v1 {ctor[0]} {ctor[1]} @)", False),
	]:
		raw = work / (name + "-path.a")
		raw.write_text(artifact_text(path_provider) + f"\n#root path (#proof_data_constructor_path_v1 {certificate(path_provider, 'main')} {parameter});\n")
		run([checker, raw, "path"], 0 if valid else 1)
	chosen = pack + "main := \\A:@ => \\B:@ => \\R:(A==B) => \\S:(A==B) => \\x:A => \\y:B => "
	compile_text("chosen-dependent", chosen + "\\p:(R x y) => (#Act Pack.pack) A B R x y p;")
	compile_text("foreign-dependent", chosen + "\\p:(S x y) => (#Act Pack.pack) A B R x y p;", False)
	compile_text("wrong-endpoints", nat + "main := \\x:Nat => \\y:Nat => (#Act Nat.succ) x y (#Act x);", False)
	compile_text("wrong-seal", nat + "Other := @{zero:*; succ:* -> *;}; main := (#Act Nat.succ) Nat.zero Other.zero (#Act Nat.zero);", False)
	compile_text("phase-mismatch", nat + f"main := {closed_path}; main :: (Nat.succ Nat.zero)==(Nat.succ Nat.zero);", False)

	# The primitive is restricted to actual checked constructors and a checked
	# CF input. Shape, displayed sequents and arbitrary function evidence fail.
	base = compile_text("native-rule", nat + "T := Nat -> Nat; c := Nat.succ; f := \\n:Nat => Nat.succ n; main := #Act c;")
	for name, type_, operand, valid in [
		("valid", certificate(base, "T"), certificate(base, "c"), True),
		("value-type", certificate(base, "Nat"), certificate(base, "c"), False),
		("function", certificate(base, "T"), certificate(base, "f"), False),
		("display", certificate(base, "T"), "(#sequent_v1 #computation_judgement_v1 #context_empty_v1 @ @)", False),
	]:
		raw = work / (name + "-rule.a")
		raw.write_text(artifact_text(base) + f"\n#root rule (#proof_data_constructor_action_v1 {type_} {operand});\n")
		run([checker, raw, "rule"], 0 if valid else 1)

	# Normalized paths retain the selected p/q key even at identical endpoints
	# and types. A neutral abstract equality is not replaced with reflexivity.
	for selected, index in [("p", 2), ("q", 3)]:
		initial = compile_text("choice-" + selected, nat + "main := \\x:Nat => \\y:Nat => \\p:(x==y) => \\q:(x==y) => "
			f"#EXTRACT ((#Act Nat.succ) x y {selected});")
		raw, normal = work / "raw.a", work / "normal.a"
		raw.write_text(artifact_text(initial) + f"\n#root nf (#proof_reduce_v1 {certificate(initial, 'main')});\n")
		run([solver, raw, "nf", normal, 1000000, 1000000]); run([checker, normal, "nf"])
		_, definitions, roots, spine, _ = graph(normal)
		task = spine(roots["nf"])[1]; term = spine(task[1])[1][2]; keys, domains = [], []
		for _ in range(4):
			head, a = spine(term); assert head == "#lambda" and len(a) == 2
			domains.append(a[0])
			m = re.fullmatch(r"\\(\w+) => (\w+)", definitions[a[1]]); assert m
			keys.append(m[1]); term = m[2]
		head, a = spine(term); assert head == "#RETURN"
		# Neutral paths normalize to ordinary relation-family values. Their
		# exact field triple must still retain the selected abstract witness.
		head, a = spine(a[0]); assert head == "#data_value_v1" and len(a) == 3
		assert spine(a[1])[0] == "#constructor_label_v1_succ"
		cursor, values = a[2], []
		head, family = spine(a[0]); assert head == "#data_family_v1" and len(family) == 4
		head, origin = spine(family[3]); assert head == "#data_relation_schemas_v1" and len(origin) == 1
		head, domain = spine(domains[0]); assert head == "#data_type_v1" and domain[0] == origin[0]
		head, original = spine(origin[0]); assert head == "#data_family_v1" and family[0] == original[0]
		while spine(cursor)[0] != "#data_arguments_empty_v1":
			head, a = spine(cursor); assert head == "#data_arguments_push_v1"
			values.append(spine(a[0])[0]); cursor = a[1]
		assert values == [keys[0], keys[1], keys[index]], values

	# Source and native generation share the same owner/planner. Check actual
	# code rewriting and equality publication with the original source absent.
	source, initial, whole, pending, final = [work / name for name in ["replay.p", "initial.a", "whole.a", "pending.a", "final.a"]]
	source.write_text(nat + "T := Nat -> Nat; main := \\n:Nat => Nat.succ n;")
	state, total = advance(source, initial); assert state == "compiled"
	for cut in sorted({17, total // 2, total - 1}):
		assert advance(source, pending, cut) == ("pending", cut)
		assert advance(pending, final, total - cut)[0] == "compiled" and final.read_bytes() == initial.read_bytes()
	source.unlink()
	assert advance(pending, final)[0] == "compiled" and final.read_bytes() == initial.read_bytes()
	obligations = statements(initial)
	state, total = advance(initial, whole, native=True); assert state == "reduced"
	assert all(s in statements(whole) for s in obligations)
	run([checker, whole, "main"]); run([checker, whole, "_reduction0"])
	for cut in sorted({17, total // 2, total - 1}):
		assert advance(initial, pending, cut, native=True) == ("pending", cut)
		assert advance(pending, final, total - cut, native=True)[0] == "reduced"
		assert final.read_bytes() == whole.read_bytes()
	initial.unlink()
	assert advance(pending, final, native=True)[0] == "reduced" and final.read_bytes() == whole.read_bytes()
	run([reader, whole, final]); assert final.read_bytes() == whole.read_bytes()
	consumer = compile_text("consumer", "#import Nat; #import main; f := main; main := #Act f; main :: f == f;", providers=(whole,))
	whole.unlink(); final.unlink(); pending.unlink(); run([checker, consumer, "main"])
	# Reconstruct normalized canonical equality through the same planner after
	# source deletion. Retain the original stored-path certificate as well;
	# noncanonical stored nodes are checked separately in the chosen cases above.
	constant = compile_text("constant-path", nat + f"T := #U1 -> ({path_type}); main := \\A:#U1 => {closed_path};")
	raw = work / "constant-path-raw.a"
	raw.write_text(artifact_text(constant) + f"\n#root nf (#proof_reduce_v1 {certificate(constant, 'main')});\n")
	normal = work / "constant-path-normal.a"
	run([solver, raw, "nf", normal, 1000000, 1000000]); constant.unlink(); raw.unlink()
	args = [solver, "--reduce", "T", normal, "nf"]
	# Constructor Act is an explicit CF-reflexivity derivation. Bound both
	# reconstruction and fresh validation of its saved proof work separately.
	r = run([*args, whole, 5000000, 3000000])
	m = re.search(rb"reduced: validation=\d+ work=(\d+); artifact saved\n$", r.stdout); assert m, r.stdout
	total = int(m[1]); assert total > 0
	r = run([*args, pending, 5000000, total - 1]); assert b"pending:" in r.stdout
	assert b"#proof_data_constructor_path_v1" in artifact_bytes(pending), "original native stored-path evidence was lost"
	normal.unlink()
	run([solver, "--reduce", "T", pending, "nf", final, 5000000, 1])
	assert final.read_bytes() == whole.read_bytes()
	run([checker, final, "nf"])
	assert b"#root _reduction0 " not in artifact_bytes(final), "normal code grew duplicate equality history"
	print("constructor-action: dependent declared congruence, exact selected field witnesses, native restrictions, wrong seals/relations/phases, source-free generation and exact compilation/native replay passed")
