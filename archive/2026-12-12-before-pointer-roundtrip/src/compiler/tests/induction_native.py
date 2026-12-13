#!/usr/bin/env python3
"""Check native induction admission, generated-key replay and inert transport."""

import pathlib
import re
import subprocess
import sys
import tempfile

reader, checker, solver, compiler = [pathlib.Path(arg).resolve() for arg in sys.argv[1:]]
from induction_fixture import native, constant
from artifact import graph
from artifact import artifact_bytes


with tempfile.TemporaryDirectory(prefix="ir-induction-native-") as directory:
	work = pathlib.Path(directory)

	def run(args, code=0):
		r = subprocess.run(list(map(str, args)), capture_output=True, timeout=120)
		assert r.returncode == code, (args, r.returncode, r.stdout, r.stderr)
		return r

	def advance(source, target, fuel=1000000, validation=1000000, code=0, fresh=False):
		r = run([solver, *(["--fresh"] if fresh else []), source, "main", target, validation, fuel], code)
		if code == 1:
			return r
		m = re.fullmatch(rb"(verified|pending|validating|failed|blocked): validation=(\d+) work=(\d+); artifact saved\n", r.stdout)
		assert m, r.stdout
		return m[1].decode(), int(m[2]), int(m[3])

	initial, canonical, whole, pending, final = [work / name for name in ["input.a", "canonical.a", "whole.a", "pending.a", "final.a"]]
	initial.write_text(native)
	run([reader, initial, canonical]); run([checker, canonical, "main"])
	initial.unlink()
	state, _, total = advance(canonical, whole); assert state == "verified"
	for cut in sorted({0, 1, 17, total // 2, total - 1}):
		assert advance(canonical, pending, cut)[0] == "pending"
		before = pending.read_bytes(); run([reader, pending, final]); assert final.read_bytes() == before
		assert advance(pending, final, 0, 0) == ("validating", 0, 0) and final.read_bytes() == before
		assert advance(pending, final)[0] == "verified" and final.read_bytes() == whole.read_bytes()
		run([checker, final, "main"])
	# Locate an actual saved branch-application stage, rather than invent a job.
	for cut in range(1, total):
		advance(canonical, pending, cut)
		if b"#data_induction_fields_v1" in artifact_bytes(pending):
			break
	else:
		raise AssertionError("no saved induction-fields stage")
	assert b"#fresh_object_v1" in artifact_bytes(pending)
	forged = work / "forged.a"
	forged.write_bytes(artifact_bytes(pending).replace(b"#data_induction_fields_v1", b"#data_constructor_build_v1"))
	final.write_bytes(b"previous output\n")
	advance(forged, final, code=1); assert final.read_bytes() == b"previous output\n"
	assert advance(forged, final, fresh=True)[0] == "verified"
	run([checker, final, "main"])
	# Missing coverage and false branch declarations never publish assurances.
	for text in [native.replace("m bs v2 ft", "m empty v2 ft"), native.replace("m bt bl #constructor_label_v1_succ", "m bt bl #constructor_label_v1_zero")]:
		bad = work / "bad.a"; bad.write_text(text); run([checker, bad, "main"], 1)
		assert advance(bad, final, code=2)[0] == "failed"
		assert b" ::: " not in artifact_bytes(final)
		run([checker, final, "main"], 1)
	# An independently checked value containing induction is usable as a provider.
	source, compiled = work / "main.p", work / "compiled.a"
	source.write_text("#import Nat; #import Copied; main := Copied; main :: Nat;\n")
	# A solved main alone leaves unadmitted native siblings. Preserve that boundary.
	run([compiler, "--imports", whole, source, compiled], 1)
	provider = whole
	for name in ["Nat", "Copied"]:
		target = work / (name + ".a")
		run([solver, provider, name, target, 1000000, 1000000]); provider = target
	run([compiler, "--imports", provider, source, compiled])
	source.unlink(); canonical.unlink(); whole.unlink()
	for name in ["Nat.a", "Copied.a"]:
		(work / name).unlink()
	run([checker, compiled, "main"])
	# Generate scoped action for a native constant function. Its raw induction
	# body is reconstructed by the same elaborator used by source compilation.
	def generate(source, target, fuel=1000000, validation=1000000, code=0, fresh=False):
		r = run([solver, *(["--fresh"] if fresh else []), "--reduce", "T", source, "main", target, validation, fuel], code)
		if code == 1:
			return r
		m = re.fullmatch(rb"(reduced|pending|validating|failed|blocked): validation=(\d+) work=(\d+); artifact saved\n", r.stdout)
		assert m, r.stdout
		return m[1].decode(), int(m[2]), int(m[3])

	initial = work / "constant.a"
	initial.write_text(constant)
	state, _, total = generate(initial, whole); assert state == "reduced"
	for root in ["main", "_reduction0"]:
		run([checker, whole, root])
	markers = [b"#elaboration_", b"#elaborate_", b"#proof_generate_", b"#generate_rewrite_", b"#generated_rewrite_"]
	assert not any(marker in whole.read_bytes() for marker in markers)
	for cut in sorted({0, 1, 17, total // 2, total - 1}):
		state, _, count = generate(initial, pending, cut); assert state == "pending" and count == cut
		before = pending.read_bytes(); run([reader, pending, final]); assert final.read_bytes() == before
		run([checker, pending, "main"], 1)
		assert generate(pending, final, 0, 0) == ("validating", 0, 0) and final.read_bytes() == before
		assert generate(pending, final, total - cut)[0] == "reduced" and final.read_bytes() == whole.read_bytes()
	# The actual action producer can reuse a checked motive instance without
	# reconstructing an induction hidden inside its result TYPE. Tamper with
	# a real action/induction stage, rather than requiring that redundant work.
	for cut in [16, 32, 64, 128, 256, 512, 1024, 4096, 16384, 32768, 65536, 131072]:
		if cut >= total:
			continue
		assert generate(initial, pending, cut)[0] == "pending"
		stage = re.search(rb"#(?:elaboration_induction_\w+|elaborate_action_ready_v1)", artifact_bytes(pending))
		if stage:
			break
	else:
		raise AssertionError("no saved action/induction producer stage")
	assert b"#fresh_object_v1" in artifact_bytes(pending)
	native_pending = work / "native-generation-pending.a"
	native_pending.write_bytes(pending.read_bytes())
	for bad in [artifact_bytes(pending).replace(stage[0], b"#elaboration_data_bound_v1"),
		artifact_bytes(pending).replace(b"#fresh_object_v1", b"#fresh_objects_empty_v1")]:
		forged.write_bytes(bad)
		final.write_bytes(b"previous output\n"); generate(forged, final, code=1)
		assert final.read_bytes() == b"previous output\n"
		assert generate(forged, final, fresh=True)[0] == "reduced" and final.read_bytes() == whole.read_bytes()
	# Source action activates the identical induction adjunct and generic join.
	provider = initial
	for name in ["Nat", "Copied", "T", "Constant", "main"]:
		target = work / ("provider-" + name + ".a")
		run([solver, provider, name, target, 1000000, 1000000]); provider = target
	source.write_text("#import Constant; main := #Act Constant; main :: Constant == Constant;\n")
	run([compiler, "--imports", provider, source, compiled])
	run([checker, compiled, "main"])
	def compile_advance(source, target, fuel, validation=1000000, providers=()):
		args = [compiler, "--fuel", validation, fuel]
		for imported in providers:
			args += ["--imports", imported]
		r = run([*args, source, target])
		m = re.search(rb"(compiled|pending|validating): validation=(\d+) work=(\d+); artifact saved\n$", r.stdout)
		assert m, r.stdout
		return m[1].decode(), int(m[2]), int(m[3])
	state, _, count = compile_advance(source, final, 1000000, providers=[provider])
	assert state == "compiled" and final.read_bytes() == compiled.read_bytes()
	assert compile_advance(source, pending, count // 2, providers=[provider])[0] == "pending"
	before = pending.read_bytes(); run([reader, pending, final]); assert final.read_bytes() == before
	assert b" ::: " not in artifact_bytes(before)
	source.unlink(); initial.unlink()
	for path in work.glob("provider-*.a"):
		path.unlink()
	assert compile_advance(pending, final, 0, 0) == ("validating", 0, 0) and final.read_bytes() == before
	assert compile_advance(pending, final, count - count // 2)[0] == "compiled"
	assert final.read_bytes() == compiled.read_bytes()
	run([checker, final, "main"])
	assert not any(marker in final.read_bytes() for marker in markers)
	# The native generation workspace is equally self-contained after deletion.
	assert generate(native_pending, final)[0] == "reduced"
	assert final.read_bytes() == whole.read_bytes()
	run([checker, final, "_reduction0"])
	# Reconstructing a varying function may preserve its neutral action; it
	# must not replace that function by the earlier closed constant candidate.
	varying = work / "varying.a"
	varying.write_text(constant.replace("(#proof_weaken_v1 result gi)",
		"(#proof_data_induction_v1 (#proof_weaken_v1 m gi) (#proof_weaken_v1 bs gi) "
		"(#proof_variable_v1 gi ignored) (#proof_weaken_v1 ft gi))"))
	run([checker, varying, "main"])
	assert generate(varying, final)[0] == "reduced"
	run([checker, final, "_reduction0"])
	text, definitions, roots, spine, _ = graph(final)
	empty = next(key for key in definitions if spine(key) == ("#proof_context_empty_v1", []))
	_, function = spine(roots["Constant"])
	key = function[2]
	closed = (f"(#proof_lambda_v1 {roots['Nat']} (#proof_return_v1 "
		f"(#proof_weaken_v1 {roots['Copied']} (#proof_context_extend_v1 "
		f"{empty} {roots['Nat']} {key}))) {key})")
	control = work / "closed-constant.a"
	control.write_text(text + f"#root closed_constant {closed};\n")
	run([solver, control, "closed_constant", final, 1000000, 1000000])
	text, _, roots, spine, _ = graph(final)
	_, proof = spine(roots["_reduction0"]); _, result = spine(proof[1])
	_, endpoints = spine(result[3]); assert len(endpoints) == 3
	_, main = spine(roots["main"]); _, main = spine(main[1])
	assert endpoints[2] == main[2], "the original varying function must remain the endpoint"
	_, closed = spine(roots["closed_constant"]); _, closed = spine(closed[1])
	wrong = f"(#Act {endpoints[0]} {endpoints[1]} {closed[2]})"
	forged.write_text(text + f"#root wrong_constant (#proof_claim_v1 "
		f"{proof[0]} {result[0]} {result[1]} {result[2]} {wrong});\n")
	run([checker, forged, "wrong_constant"], 1)
	# Captured schemas retain the full family through constructor lookup,
	# branch coverage, pure IH application and independent admission.
	captured = work / "captured.a"
	captured.write_text(native.replace("rows := #proof_data_schemas_push_v1", "plain_rows := #proof_data_schemas_push_v1").replace(
		"t := #proof_data_type_v1 rows decl;",
		"captures := #proof_data_captures_push_v1 (#proof_type_value_v1 u) (#proof_data_captures_empty_v1 e);\n"
		"rows := #proof_data_capture_v1 plain_rows captures;\nt := #proof_data_type_v1 rows decl;"))
	run([checker, captured, "main"])
	state, _, count = advance(captured, whole); assert state == "verified"
	assert advance(captured, pending, count // 2)[0] == "pending"
	captured.unlink()
	assert advance(pending, final, count - count // 2)[0] == "verified" and final.read_bytes() == whole.read_bytes()
	run([checker, final, "main"])
	print("induction-native-cli: native and shared source reconstruction, scoped constant computation action, exact replay, inert stages, rejected residual/coverage forgeries and deleted-provider admission passed")
