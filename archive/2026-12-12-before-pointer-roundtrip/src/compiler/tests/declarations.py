#!/usr/bin/env python3
"""Check lexical declaration identity, inferred bounds and source-free replay."""

import pathlib
import re
import subprocess
import sys
import tempfile

from artifact import graph, descriptor_fields
from artifact import artifact_text
from artifact import artifact_bytes

compiler, solver, checker, reader = [pathlib.Path(arg).resolve() for arg in sys.argv[1:]]

with tempfile.TemporaryDirectory(prefix="ir-source-declarations-") as directory:
	work = pathlib.Path(directory)

	def run(arguments, code=0):
		result = subprocess.run(list(map(str, arguments)), capture_output=True, timeout=120)
		assert result.returncode == code, (arguments, result.returncode, result.stdout, result.stderr)
		return result

	def compile_text(name, text):
		source, artifact = work / (name + ".p"), work / (name + ".a")
		source.write_text(text); run([compiler, source, artifact]); source.unlink()
		run([checker, artifact, "main"])
		assert not any(marker in artifact_bytes(artifact) for marker in [b"#data_declaration_", b"#data_member_v1", b"#elaboration_declaration_"])
		return artifact

	def family(artifact, name):
		_, _, roots, spine, _ = graph(artifact)
		descriptor = descriptor_fields(spine, roots[name])
		head, sequent = spine(descriptor[1]); assert head == "#sequent_v1"
		head, fields = spine(sequent[2]); assert head == "#data_type_v1"
		head, fields = spine(fields[0]); assert head == "#data_family_v1"
		return spine(fields[0])[0], spine(fields[1])[0]

	two = compile_text("two", "T1 := @{zero:*; one:*;}; T2 := @{zero:*; one:*;}; Alias := T1; "
		"a := T1.one; b := T2.one; a :: T1; b :: T2; main := a;")
	first, level = family(two, "T1"); second, _ = family(two, "T2")
	assert first != second and family(two, "Alias")[0] == first and level == "#U0"
	nat = "Nat := @{zero:*; succ:* -> *;}; "
	compile_text("nat", nat + "main := Nat.succ (Nat.succ Nat.zero); main :: Nat;")
	pack = compile_text("pack", nat + "Pack := @{pack:(A:@) -> A -> *;}; main := Pack.pack Nat Nat.zero; main :: Pack;")
	assert family(pack, "Pack")[1] == "#U1"
	compile_text("after-recursion", nat + "D := @{zero:*; step:(n:*) -> (A:@) -> A -> *;}; "
		"main := D.step D.zero Nat Nat.zero; main :: D;")
	compile_text("dependent-shadow", nat + "D := @{pack:(A:@) -> (A:A) -> *;}; main := D.pack Nat Nat.zero; main :: D;")
	compile_text("empty", "D := @{}; main := D; main :: @;")
	compile_text("nested", "D := @{pack:@{one:*;} -> *;}; main := D;")
	compile_text("import-member", "import := @{import:*;}; main := import.import; main :: import;")
	large = "9999999999999999999999999999999999999999"
	bound = str(int(large) + 1)
	high = compile_text("large", f"D := @{{lo:@ -> *; hi:#U{large} -> *;}}; main := D; main :: #U{bound};")
	assert family(high, "D")[1] == "#U" + bound
	parameterized = nat + "F := \\A:@ => @{one:A -> *;}; X := F Nat; Y := F Nat; "
	repeated = compile_text("repeated", parameterized + "main := X.one Nat.zero; main :: Y;")
	compile_text("literal-under-lambda", nat + "F := \\A:@ => @{zero:*; one:*;}; "
		"X := F Nat; Y := F Nat; main := X.one; main :: Y;")
	compile_text("phantom-same-argument", nat + "Box := \\A:@ => @{box:*;}; main := (Box Nat).box; main :: Box Nat;")
	compile_text("generative-action-inferred", "Box := \\A:@ => @{box:*;}; main := #Act Box;")
	compile_text("generative-action-self", "Box := \\A:@ => @{box:*;}; main := #Act Box; main :: Box == Box;")
	bad_programs = [
		"T1 := @{one:*;}; T2 := @{one:*;}; main := T1.one; main :: T2;",
		nat + "main := Nat.missing;",
		"D := @{one:*; one:*;}; main := D;",
		"D := @{one:@;}; main := D;",
		"D := @{bad:(* -> *) -> *;}; main := D;",
		"main := *;",
		"D := @{one:@ -> *;}; main := D; main :: @;",
		"Box := \\A:@ => @{box:*;}; Other := \\A:@ => @{box:*;}; main := #Act Box; main :: Box == Other;",
		nat + "F := \\A:@ => @{one:*;}; G := \\A:@ => @{one:*;}; X := F Nat; Y := G Nat; main := X.one; main :: Y;",
		parameterized + "Other := @{zero:*; succ:* -> *;}; Z := F Other; main := X.one Nat.zero; main :: Z;",
		nat + "Bool := @{false:*; true:*;}; Box := \\A:@ => @{box:*;}; main := (Box Nat).box; main :: Box Bool;",
	]
	for number, text in enumerate(bad_programs):
		source, target = work / "bad.p", work / "bad.a"; source.write_text(text)
		target.write_bytes(b"previous output\n"); run([compiler, source, target], 1)
		assert target.read_bytes() == b"previous output\n", number

	def advance(source, target, fuel=1000000, validation=1000000, fresh=False):
		r = run([compiler, "--fuel", validation, fuel, *(["--fresh"] if fresh else []), source, target])
		match = re.search(rb"(compiled|pending|validating): validation=(\d+) work=(\d+); artifact saved\n$", r.stdout)
		assert match, r.stdout
		return match[1].decode(), int(match[2]), int(match[3])

	source, eager, whole, pending, final = [work / name for name in ["replay.p", "eager.a", "whole.a", "pending.a", "final.a"]]
	source.write_text(parameterized + "value := X.one Nat.zero; value :: Y; "
		"Box := \\A:@ => @{box:*;}; main := (Box Nat).box; main :: Box Nat;")
	run([compiler, source, eager]); state, _, total = advance(source, whole); assert state == "compiled"
	assert eager.read_bytes() == whole.read_bytes()
	for cut in sorted({0, 1, 17, total // 2, total - 1}):
		state, _, count = advance(source, pending, cut); assert state == "pending" and count == cut
		before = pending.read_bytes(); run([reader, pending, final]); assert final.read_bytes() == before
		run([checker, pending, "compilation"], 1)
		assert advance(pending, final, 0, 0) == ("validating", 0, 0) and final.read_bytes() == before
		assert advance(pending, final, total - cut)[0] == "compiled" and final.read_bytes() == whole.read_bytes()
	for cut in [*range(1, min(256, total)), 256, 1024, 4096, 16384]:
		if cut >= total:
			continue
		assert advance(source, pending, cut)[0] == "pending"
		stage = re.search(rb"#elaboration_declaration_\w+", artifact_bytes(pending))
		if stage:
			break
	else:
		raise AssertionError("no saved declaration inference stage")
	assert b"#declaration_v1" in artifact_bytes(pending)
	bad = work / "bad-stage.a"; bad.write_bytes(artifact_bytes(pending).replace(stage[0], b"#elaboration_data_bound_v1"))
	final.write_bytes(b"previous output\n")
	run([compiler, "--fuel", 1000000, 1000000, bad, final], 1); assert final.read_bytes() == b"previous output\n"
	assert advance(bad, final, fresh=True)[0] == "compiled"
	assert artifact_text(final) == artifact_text(whole)
	run([checker, final, "main"])
	source.unlink(); assert advance(pending, final)[0] == "compiled" and final.read_bytes() == whole.read_bytes()
	run([checker, final, "main"])
	# A saved source request must retain a phantom mismatch after source deletion.
	source.write_text(nat + "Bool := @{false:*; true:*;}; Box := \\A:@ => @{box:*;}; "
		"main := (Box Nat).box; main :: Box Bool;")
	assert advance(source, pending, 0)[0] == "pending"
	assert b"#data_declaration_v3" in artifact_bytes(pending)
	source.unlink()
	r = run([compiler, "--fuel", 1000000, 1000000, pending, final], 2)
	assert re.search(rb"\nfailed: validation=\d+ work=\d+; artifact saved\n$", r.stdout), r.stdout
	run([checker, final, "main"], 1)
	# Retired literals are inert data, not a capture-free compatibility producer.
	legacy = work / "legacy.p"; legacy_native = work / "legacy.a"
	legacy.write_text("#artifact v1; #object seal #declaration_v1 v1; "
		"value := #data_declaration_v1 seal #data_schemas_empty_v1; #root main value;")
	run([reader, legacy, legacy_native]); run([reader, legacy_native, final])
	assert b"#data_declaration_v1" in artifact_bytes(final)
	final.write_bytes(b"previous output\n")
	run([compiler, legacy_native, final], 1)
	assert final.read_bytes() == b"previous output\n"
	# A source-declared provider becomes ordinary independently checked native IR.
	provider = compile_text("provider", "D := @{one:*;}; main := D.one;")
	other_provider = compile_text("other-provider", "E := @{one:*;}; main := E.one;")
	consumer = work / "consumer.p"; consumer.write_text("#import D; #import main; copied := main; copied :: D; result := copied;")
	consumer_native = work / "consumer-native.a"
	run([compiler, "--imports", provider, consumer, consumer_native])
	consumer.write_text("#import D; #import E; a := D.one; b := E.one; a :: D; b :: E; main := a;")
	run([compiler, "--imports", provider, "--imports", other_provider, consumer, final]); run([checker, final, "main"])
	consumer.write_text("#import D; #import E; main := D.one; main :: E;")
	final.write_bytes(b"previous output\n")
	run([compiler, "--imports", provider, "--imports", other_provider, consumer, final], 1)
	assert final.read_bytes() == b"previous output\n"
	provider.unlink(); other_provider.unlink(); consumer.unlink()
	run([checker, consumer_native, "result"])
	# Native generation reconstructs the resulting explicit family without .p.
	initial = compile_text("rewrite", nat + "T := Nat -> Nat; main := \\x:Nat => #EXTRACT ((\\y:Nat => y) x); main :: T;")
	r = run([solver, "--reduce", "T", initial, "main", whole, 1000000, 1000000])
	assert r.stdout.startswith(b"reduced:")
	run([checker, whole, "main"]); run([checker, whole, "_reduction0"])
	print("declarations: lexical seals/aliases/parameters, checked unbounded universe maxima, dependent fields, inert exact replay, rejected stages/foreign families and deleted-provider native use passed")
