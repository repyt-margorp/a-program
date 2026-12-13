#!/usr/bin/env python3
"""Inject each allocation failure once around the real native/source CLI."""

import pathlib
import re
import subprocess
import sys
import tempfile

from induction_fixture import native as induction_fixture, constant_unit
from artifact import graph
from artifact import artifact_bytes

solve, compiler, checker = [pathlib.Path(arg).resolve() for arg in sys.argv[1:]]
unlimited = str(2**64 - 1)

with tempfile.TemporaryDirectory(prefix="ir-rewrite-allocation-") as directory:
	work = pathlib.Path(directory)
	native, source, target = [work / name for name in ["native.a", "source.p", "output.a"]]
	native.write_text("#artifact v1; e := #proof_context_empty_v1; u := #proof_universe_v1 e @; #root main u;")
	source.write_text("main := @; main :: #U1;")
	previous = b"previous artifact\n"

	def run(binary, after, arguments):
		result = subprocess.run([str(binary), str(after), *map(str, arguments)], capture_output=True, timeout=60)
		match = re.search(rb"allocation-test: failed=(\d+) attempts=(\d+) status=(\d+)\n$", result.stderr)
		assert match, (binary, after, result.returncode, result.stdout, result.stderr)
		failed, attempts, status = map(int, match.groups())
		assert result.returncode == status, (after, status, result.returncode, result.stderr)
		return result, failed, attempts

	false_native, false_source = [work / name for name in ["false.a", "false.p"]]
	false_native.write_text("#artifact v1; e := #proof_context_empty_v1; u := #proof_universe_v1 e @; "
		"bad := #proof_claim_v1 u #value_type_judgement_v1 #context_empty_v1 @ @; #root main bad;")
	false_source.write_text("main := @; main :: @;")
	observation_source = work / "observation.p"
	observation_source.write_text("f := \\x:#U1 => #EXTRACT (#RETURN x); main := #Act f; main :: f == f;")
	rewrite, wrong_rewrite = work / "rewrite.a", work / "wrong-rewrite.a"
	rewrite_text = ("#artifact v1; e := #proof_context_empty_v1; u := #proof_universe_v1 e #U1; "
		"v := #proof_type_value_v1 (#proof_universe_v1 e #U0); "
		"m := #proof_extract_v1 (#proof_return_v1 v); #root T u; #root main m; #root w (#proof_reflexivity_v1 u v);")
	rewrite.write_text(rewrite_text)
	wrong_rewrite.write_text(rewrite_text.replace("#root T u;", "#root T (#proof_universe_v1 e #U0);"))
	large_universe = work / "large-universe.a"
	large_universe.write_text("#artifact v1; #root main (#proof_universe_v1 #proof_context_empty_v1 #U9999999999999999999999999999999999999999);")
	datatype, wrong_datatype = work / "datatype.a", work / "wrong-datatype.a"
	datatype_text = """#artifact v1; #object d #declaration_v1 v1; #binder self; #binder x;
e := #proof_context_empty_v1; u := #proof_universe_v1 e @;
sig := #proof_data_signature_v1 u; gs := #proof_context_extend_v1 e u self;
s := #proof_value_type_v1 (#proof_variable_v1 gs self);
gx := #proof_context_extend_v1 gs s x;
ct := #proof_pi_v1 s (#proof_f_v1 (#proof_weaken_v1 s gx) #TOTAL #empty_effects) x;
rz := #proof_data_schema_v1 sig (#proof_f_v1 s #TOTAL #empty_effects) #constructor_label_v1_zero self;
rs := #proof_data_schema_v1 sig ct #constructor_label_v1_succ self;
rows := #proof_data_schemas_push_v1 rz (#proof_data_schemas_push_v1 rs (#proof_data_schemas_empty_v1 sig));
#root main (#proof_data_type_v1 rows d);
"""
	datatype.write_text(datatype_text)
	wrong_datatype.write_text(datatype_text.replace("#constructor_label_v1_succ self", "#constructor_label_v1_succ x"))
	constructor, wrong_constructor = work / "constructor.a", work / "wrong-constructor.a"
	constructor_text = datatype_text.replace("#root main (#proof_data_type_v1 rows d);", """t := #proof_data_type_v1 rows d;
m := #proof_map_extend_v1 (#proof_map_empty_v1 e) gs (#proof_type_value_v1 t);
ctd := #proof_substitute_v1 ct m;
c := #proof_data_constructor_v1 rows ctd d #constructor_label_v1_succ;
#root main (#proof_head_v1 c);""")
	constructor.write_text(constructor_text)
	wrong_constructor.write_text(constructor_text.replace("rows ctd d #constructor_label_v1_succ", "rows ctd d #constructor_label_v1_zero"))
	induction, wrong_induction = work / "induction.a", work / "wrong-induction.a"
	induction.write_text(induction_fixture)
	wrong_induction.write_text(induction_fixture.replace("m bs v2 ft", "m empty v2 ft"))
	induction_producer = work / "induction-producer.a"
	induction_producer.write_text(constant_unit)
	declaration_source, wrong_declaration = work / "declaration.p", work / "wrong-declaration.p"
	declaration_source.write_text("Pack := @{pack:(A:@) -> A -> *;}; Nat := @{zero:*;}; main := Pack.pack Nat Nat.zero; main :: Pack;")
	wrong_declaration.write_text("D := @{bad:(* -> *) -> *;}; main := D;")
	capture_source, wrong_capture = work / "capture.p", work / "wrong-capture.p"
	capture_prefix = "Nat := @{zero:*;}; Bool := @{false:*; true:*;}; Box := \\A:@ => @{box:*;}; main := (Box Nat).box; "
	capture_source.write_text(capture_prefix + "main :: Box Nat;")
	wrong_capture.write_text(capture_prefix + "main :: Box Bool;")
	match_source, wrong_match = work / "match.p", work / "wrong-match.p"
	match_prefix = "Bool := @{false:*; true:*;}; "
	match_source.write_text(match_prefix + "f := \\b:Bool => b @false => Bool.true @true => Bool.false; main := f Bool.true;")
	wrong_match.write_text(match_prefix + "main := Bool.false @false => Bool.true;")
	provider_source, provider, imported = [work / name for name in ["provider.p", "provider.a", "imported.p"]]
	provider_source.write_text("provided:=@;provided::#U1;spare:=\\A:@=>A;spare::(A:@)->@;")
	result, failed, _ = run(compiler, unlimited, [provider_source, provider])
	assert result.returncode == 0 and not failed
	assert subprocess.run([str(checker), str(provider), "provided"], capture_output=True).returncode == 0
	imported.write_text("#import provided;main:=provided;main::#U1;")
	text, definitions, roots, spine, _ = graph(provider)
	_, descriptor = spine(roots["spare"])
	sequent = descriptor[1]
	prefix, _ = definitions[sequent].split()
	false_provider = work / "false-provider.a"
	false_provider.write_text(text.replace(f"{sequent} := {definitions[sequent]};", f"{sequent} := {prefix} #U0;"))
	cases = [(solve, [native, "main", target, 100000, 100000], 0), (compiler, [source, target], 0),
		(solve, [false_native, "main", target, 100000, 100000], 2), (compiler, [false_source, target], 1),
		(compiler, [observation_source, target], 0),
		(solve, ["--reduce", "T", rewrite, "main", target, 100000, 100000], 0),
		(solve, ["--reduce", "T", wrong_rewrite, "main", target, 100000, 100000], 2),
		(solve, ["--reduce", "T", "--confirm", "w", rewrite, "main", target, 100000, 100000], 0),
		(solve, ["--reduce", "T", "--confirm", "main", rewrite, "main", target, 100000, 100000], 2),
		(solve, [large_universe, "main", target, 100000, 100000], 0),
		(solve, [datatype, "main", target, 100000, 100000], 0),
		(solve, [wrong_datatype, "main", target, 100000, 100000], 2),
		(solve, [constructor, "main", target, 100000, 100000], 0),
		(solve, [wrong_constructor, "main", target, 100000, 100000], 2),
		(solve, [induction, "main", target, 100000, 100000], 0),
		(solve, [wrong_induction, "main", target, 100000, 100000], 2),
		(solve, ["--reduce", "T", induction_producer, "main", target, 1000000, 1000000], 0),
		(compiler, [declaration_source, target], 0), (compiler, [wrong_declaration, target], 1),
		(compiler, [capture_source, target], 0), (compiler, [wrong_capture, target], 1),
		(compiler, [match_source, target], 0), (compiler, [wrong_match, target], 1),
		(compiler, ["--imports", provider, imported, target], 0),
		(compiler, ["--imports", false_provider, imported, target], 1)]
	totals = []
	for binary, arguments, expected in cases:
		target.write_bytes(previous)
		result, failed, count = run(binary, unlimited, arguments)
		assert result.returncode == expected and not failed
		if expected == 0:
			assert subprocess.run([str(checker), str(target), "main"], capture_output=True).returncode == 0
		elif expected == 2:
			assert result.stdout.startswith(b"failed:") and b" ::: " not in artifact_bytes(target)
		else:
			assert target.read_bytes() == previous
		for after in range(count):
			target.write_bytes(previous)
			result, failed, _ = run(binary, after, arguments)
			assert failed == 1 and result.returncode == 1, (binary, after, result.returncode, result.stdout, result.stderr)
			assert target.read_bytes() == previous, (binary, after, result.stdout, result.stderr)
			assert not list(work.glob("output.a.tmp*")), (binary, after, "temporary output leaked")
		totals.append(count)

	# The retained batch is part of the saved source computation. Fail every
	# allocation during source/provider-free replay and native admission too.
	import_pending = work / "import-pending.a"
	for cut in [1, 2, 4, 8, 16, 32, 64, 128]:
		result, failed, _ = run(compiler, unlimited,
			["--fuel", 1000000, cut, "--imports", provider, imported, import_pending])
		assert result.returncode == 0 and not failed and b"pending:" in result.stdout
		_, definitions, _, spine, _ = graph(import_pending)
		if any(head == "#compile_retained_v1" and len(arguments) == 2 and
			spine(arguments[1])[0] != "#sequent_v1"
			for head, arguments in (spine(key) for key in definitions)):
			break
	else:
		raise AssertionError("no saved pending retained-admission batch")
	provider_source.unlink(); imported.unlink(); provider.unlink()
	arguments = ["--fuel", 1000000, 1000000, import_pending, target]
	result, failed, count = run(compiler, unlimited, arguments)
	assert result.returncode == 0 and not failed and b"compiled:" in result.stdout
	assert subprocess.run([str(checker), str(target), "main"], capture_output=True).returncode == 0
	for after in range(count):
		target.write_bytes(previous)
		result, failed, _ = run(compiler, after, arguments)
		assert failed == 1 and result.returncode == 1, (after, result.stdout, result.stderr)
		assert target.read_bytes() == previous and not list(work.glob("output.a.tmp*"))
	totals.append(count)

	# Repeat with a saved pending prefix: allocation failure during replay must
	# preserve the published file rather than masquerade as corrupt or false IR.
	pending = work / "pending.a"
	result, failed, _ = run(solve, unlimited, [native, "main", pending, 100000, 2])
	assert result.returncode == 0 and not failed and result.stdout.startswith(b"pending:")
	result, failed, count = run(solve, unlimited, [pending, "main", target, 100000, 100000])
	assert result.returncode == 0 and not failed
	for after in range(count):
		target.write_bytes(previous)
		result, failed, _ = run(solve, after, [pending, "main", target, 100000, 100000])
		assert failed == 1 and result.returncode == 1, (after, result.stdout, result.stderr)
		assert target.read_bytes() == previous, (after, result.stdout, result.stderr)
		assert not list(work.glob("output.a.tmp*"))
	totals.append(count)

	# Schema normalization and self/positivity guards are reconstructed from
	# their native certificate, never from a displayed saved row judgement.
	result, failed, _ = run(solve, unlimited, [datatype, "main", pending, 100000, 17])
	assert result.returncode == 0 and not failed and result.stdout.startswith(b"pending:")
	arguments = [pending, "main", target, 100000, 100000]
	result, failed, count = run(solve, unlimited, arguments)
	assert result.returncode == 0 and not failed and result.stdout.startswith(b"verified:")
	for after in range(count):
		target.write_bytes(previous)
		result, failed, _ = run(solve, after, arguments)
		assert failed == 1 and result.returncode == 1, (after, result.stdout, result.stderr)
		assert target.read_bytes() == previous and not list(work.glob("output.a.tmp*"))
	totals.append(count)

	# A saved constructor/head computation must retain its mode and fresh-key
	# transaction while reconstructing native membership and lambda expansion.
	result, failed, _ = run(solve, unlimited, [constructor, "main", pending, 100000, 17])
	assert result.returncode == 0 and not failed and result.stdout.startswith(b"pending:")
	arguments = [pending, "main", target, 100000, 100000]
	result, failed, count = run(solve, unlimited, arguments)
	assert result.returncode == 0 and not failed and result.stdout.startswith(b"verified:")
	for after in range(count):
		target.write_bytes(previous)
		result, failed, _ = run(solve, after, arguments)
		assert failed == 1 and result.returncode == 1, (after, result.stdout, result.stderr)
		assert target.read_bytes() == previous and not list(work.glob("output.a.tmp*"))
	totals.append(count)

	# Retain an actual field/IH application stage in a saved native job.
	result, failed, _ = run(solve, unlimited, [induction, "main", target, 100000, 100000])
	assert result.returncode == 0 and not failed
	total = int(re.search(rb"work=(\d+);", result.stdout)[1])
	for cut in range(1, total):
		result, failed, _ = run(solve, unlimited, [induction, "main", pending, 100000, cut])
		assert result.returncode == 0 and not failed
		if b"#data_induction_fields_v1" in artifact_bytes(pending):
			break
	else:
		raise AssertionError("no saved induction field stage")
	arguments = [pending, "main", target, 100000, 100000]
	result, failed, count = run(solve, unlimited, arguments)
	assert result.returncode == 0 and not failed and result.stdout.startswith(b"verified:")
	for after in range(count):
		target.write_bytes(previous)
		result, failed, _ = run(solve, after, arguments)
		assert failed == 1 and result.returncode == 1, (after, result.stdout, result.stderr)
		assert target.read_bytes() == previous and not list(work.glob("output.a.tmp*"))
	totals.append(count)

	# Confirmed rewrite replay includes constructing replacement/equality
	# descriptors and publishing them atomically after fresh success.
	result, failed, _ = run(solve, unlimited, ["--reduce", "T", rewrite, "main", pending, 100000, 7])
	assert result.returncode == 0 and not failed and result.stdout.startswith(b"pending:")
	arguments = ["--reduce", "T", pending, "main", target, 100000, 100000]
	result, failed, count = run(solve, unlimited, arguments)
	assert result.returncode == 0 and not failed and result.stdout.startswith(b"reduced:")
	assert subprocess.run([str(checker), str(target), "_reduction0"], capture_output=True).returncode == 0
	for after in range(count):
		target.write_bytes(previous)
		result, failed, _ = run(solve, after, arguments)
		assert failed == 1 and result.returncode == 1, (after, result.stdout, result.stderr)
		assert target.read_bytes() == previous and not list(work.glob("output.a.tmp*"))
	totals.append(count)

	# The explicitly selected witness is part of a saved request and its fault
	# boundary, including derived formation/conversion and equality publication.
	result, failed, _ = run(solve, unlimited, ["--reduce", "T", "--confirm", "w", rewrite, "main", pending, 100000, 7])
	assert result.returncode == 0 and not failed and result.stdout.startswith(b"pending:")
	arguments = ["--reduce", "T", "--confirm", "w", pending, "main", target, 100000, 100000]
	result, failed, count = run(solve, unlimited, arguments)
	assert result.returncode == 0 and not failed and result.stdout.startswith(b"reduced:")
	for after in range(count):
		target.write_bytes(previous)
		result, failed, _ = run(solve, after, arguments)
		assert failed == 1 and result.returncode == 1, (after, result.stdout, result.stderr)
		assert target.read_bytes() == previous and not list(work.glob("output.a.tmp*"))
	totals.append(count)

	# Source-stage work and saved generated-binder traces use the same fault
	# contract as native replay, including snapshot construction/publication.
	staged_source, staged = work / "staged.p", work / "staged.a"
	staged_source.write_text("main := \\A:#U1 => A; main :: #U1 -> #U1;")
	for cut in [17, 32, 64, 128, 256]:
		result, failed, _ = run(compiler, unlimited, ["--fuel", 1000000, cut, staged_source, staged])
		assert result.returncode == 0 and not failed
		if b"pending:" in result.stdout and b"#fresh_object_v1" in artifact_bytes(staged):
			break
	else:
		raise AssertionError("no saved pending generated-binder trace")
	for arguments in [["--fuel", 1000000, 1000000, staged_source, target], ["--fuel", 1000000, 1000000, staged, target]]:
		result, failed, count = run(compiler, unlimited, arguments)
		assert result.returncode == 0 and not failed
		for after in range(count):
			target.write_bytes(previous)
			result, failed, _ = run(compiler, after, arguments)
			assert failed == 1 and result.returncode == 1, (after, result.stdout, result.stderr)
			assert target.read_bytes() == previous, (after, result.stdout, result.stderr)
			assert not list(work.glob("output.a.tmp*"))
		totals.append(count)
	# A source-deleted Match request reconstructs its owner stages and native
	# induction after admission; any allocation failure must preserve output.
	match_pending = work / "match-pending.a"
	result, failed, _ = run(compiler, unlimited, ["--fuel", 1000000, 0, match_source, match_pending])
	assert result.returncode == 0 and not failed and b"pending:" in result.stdout
	assert b"#data_match_v1" in artifact_bytes(match_pending)
	match_source.unlink()
	arguments = ["--fuel", 1000000, 1000000, match_pending, target]
	result, failed, count = run(compiler, unlimited, arguments)
	assert result.returncode == 0 and not failed and b"compiled:" in result.stdout
	assert subprocess.run([str(checker), str(target), "main"], capture_output=True).returncode == 0
	for after in range(count):
		target.write_bytes(previous)
		result, failed, _ = run(compiler, after, arguments)
		assert failed == 1 and result.returncode == 1, (after, result.stdout, result.stderr)
		assert target.read_bytes() == previous and not list(work.glob("output.a.tmp*"))
	totals.append(count)
	print("allocation-cli: all", totals, "allocation boundaries fail once without overwriting prior output, leaking temporary files or publishing assurances")
