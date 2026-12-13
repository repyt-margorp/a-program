#!/usr/bin/env python3
"""Check source-independent textual IR transport; this is not type validation."""

import pathlib
import re
import subprocess
import sys
import tempfile
from artifact import artifact_bytes


tool = pathlib.Path(sys.argv[1]).resolve()
repo = pathlib.Path(__file__).resolve().parents[3]
with tempfile.TemporaryDirectory(prefix="ir-rewrite-frontend-") as directory:
	work = pathlib.Path(directory)

	def run(*arguments, success=True):
		result = subprocess.run([str(tool), *map(str, arguments)], capture_output=True)
		assert (result.returncode == 0) == success, (arguments, result.returncode, result.stderr)
		if success:
			assert result.stdout.startswith(b"unverified IR:"), result.stdout
		return result

	for name in ["00_universe.p", "01_function.p", "02_dependent.p"]:
		source = repo / "examples/type-infer-and-check/level0" / name
		first, second = work / "first.a", work / "second.a"
		run(source, first)
		run(first, second)
		assert first.read_bytes() == second.read_bytes(), name
		before = first.read_bytes()
		run(first, first)
		assert before == first.read_bytes(), "in-place round trip"

	# The ordinary-source view uses captured occurrences, not the graph dump.
	original, recovered = work / "original.p", work / "recovered.p"
	original.write_text("T1:=@{zero:*;one:*;};T2:=@{zero:*;one:*;};"
		"alias:=T1;a:=T1.one;b:=T2.one;a::T1;b::T2;\n")
	run("--source", original, recovered)
	readable = recovered.read_bytes()
	assert all(s not in artifact_bytes(readable) for s in [b"#artifact", b"#binder", b"#object", b"::: "])
	assert b"alias := T1" in artifact_bytes(readable) and b"a :: T1" in artifact_bytes(readable) and b"b :: T2" in artifact_bytes(readable)
	for _ in range(3):
		run("--source", recovered, recovered)
		assert recovered.read_bytes() == readable
	run(recovered, first)
	run("--source", first, recovered); assert recovered.read_bytes() == readable
	opaque = work / "opaque-native.a"
	opaque.write_text("#artifact v1;#root main #U0;")
	run(opaque, first)
	recovered.write_bytes(b"previous source\n")
	# Legacy native input has no presentation; failure must remain explicit.
	assert b"source presentation is unavailable" in run("--source", first, recovered, success=False).stderr
	assert recovered.read_bytes() == b"previous source\n"

	provider = work / "provider.p"
	equality = work / "equality.p"
	equality.write_text("a := @ == #U1; main := a -> @;\n")
	first, second = work / "equality.a", work / "equality-resaved.a"
	run(equality, first)
	assert b"#equal_v1" in artifact_bytes(first), "inert source equality did not lower to a shared owner reference"
	equality.unlink()
	run(first, second)
	assert first.read_bytes() == second.read_bytes()
	equality.write_text("main := @ == @ == @;\n")
	before = first.read_bytes()
	assert b"non-associative" in run(equality, first, success=False).stderr
	assert first.read_bytes() == before

	provider.write_text("base := \\A:@ => A; base :: @;\n")
	consumer = work / "consumer.p"
	consumer.write_text("#import base; import := base; main := import;\n")
	output = work / "consumer.a"
	run("--imports", provider, consumer, output)
	assert b"#require " in artifact_bytes(output) and b" :: " in artifact_bytes(output)
	provider.unlink()
	consumer.unlink()
	run(output, work / "resaved.a")
	assert output.read_bytes() == (work / "resaved.a").read_bytes()

	# Intrinsic decoding transports descriptions without advancing computation.
	# No owner identity is inferred from ordinary source identifiers.
	cbpv = work / "cbpv.p"
	cbpv.write_text("F := @; U := @; FORCE := @;\n"
		"result_type := #F #TOTAL #empty_effects @;\n"
		"unknown_type := #F #UNSPECIFIED #empty_effects @;\n"
		"quoted_type := #U result_type;\n"
		"main := #FORCE (#THUNK (#RETURN @));\n"
		"geometry := #dimension_inverse #D_3_3_4_2_3;\n")
	cbpv_output = work / "cbpv.a"
	run(cbpv, cbpv_output)
	encoded = cbpv_output.read_bytes()
	assert b"#FORCE" in artifact_bytes(encoded) and b"#THUNK" in artifact_bytes(encoded) and b"#RETURN" in artifact_bytes(encoded)
	assert b"#TOTAL" in artifact_bytes(encoded) and b"#UNSPECIFIED" in artifact_bytes(encoded)
	assert b"#dimension_inverse" in artifact_bytes(encoded) and b"#D_3_3_4_2_3" in artifact_bytes(encoded)
	cbpv.unlink()
	run(cbpv_output, work / "cbpv-resaved.a")
	assert encoded == (work / "cbpv-resaved.a").read_bytes()

	# Equal descriptor payloads do not merge separately declared identities.
	nominal = work / "nominal.a"
	nominal.write_text("#artifact v1;\n"
		"#object t1 #declaration_v1 v1;\n"
		"#object t2 #declaration_v1 v1;\n"
		"#root T1 t1; #root T2 t2; #root alias t1;\n")
	nominal_out = work / "nominal-out.a"
	run(nominal, nominal_out)
	encoded = nominal_out.read_bytes()
	assert artifact_bytes(encoded).count(b"#declaration_v1 v1;") == 2
	roots = dict(re.findall(rb"#root (T1|T2|alias) (\w+);", artifact_bytes(encoded)))
	assert roots[b"T1"] != roots[b"T2"] and roots[b"alias"] == roots[b"T1"]
	nominal.unlink()
	run(nominal_out, work / "nominal-resaved.a")
	assert encoded == (work / "nominal-resaved.a").read_bytes()

	hott = work / "hott.p"
	hott.write_text("main := #Act (\\x:@ => x);\n"
		"family := #Act (#U (#F #TOTAL #empty_effects @));\n"
		"transport := #trr (#Act @) @;\n")
	hott_out = work / "hott.a"
	run(hott, hott_out)
	encoded = hott_out.read_bytes()
	assert b"#Act" in artifact_bytes(encoded) and b"#trr" in artifact_bytes(encoded) and b"#lambda" in artifact_bytes(encoded)
	hott.unlink()
	run(hott_out, work / "hott-resaved.a")
	assert encoded == (work / "hott-resaved.a").read_bytes()

	previous = b"existing output must survive failed translation\n"
	output.write_bytes(previous)
	invalid = work / "invalid.p"
	invalid.write_text("x := unknown;\n")
	run(invalid, output, success=False)
	assert output.read_bytes() == previous
	invalid.write_text("#artifact v1; #object x #declaration_v1 v2; #root main x;\n")
	run(invalid, output, success=False)
	assert output.read_bytes() == previous
	invalid.write_text("#artifact v1; #object x #unknown_v1 v1; #root main x;\n")
	run(invalid, output, success=False)
	assert output.read_bytes() == previous
	for numeral in ["#U00", "#U01", "#U-1", "#u64_18446744073709551616"]:
		invalid.write_text(f"main := {numeral};\n")
		run(invalid, output, success=False); assert output.read_bytes() == previous
	run(work / "missing.p", output, success=False)
	assert output.read_bytes() == previous
	invalid.write_text("x := @;\n")
	run(invalid, work / "missing-parent/output.a", success=False)
	assert not list(work.glob("*.tmp*")), "temporary output cleanup"

print("frontend: existing seeds, fresh-process CBPV/HOTT/dimension/nominal transport, #import and output preservation passed")
