#!/usr/bin/env python3
"""Exercise an Acc IH inside an indexed-list branch and verify its result."""

import pathlib
import re
import subprocess
import sys
import tempfile

from artifact import graph
from artifact import artifact_text
from artifact import artifact_bytes

compiler, solver, checker, reader = [pathlib.Path(a).resolve() for a in sys.argv[1:]]
fixture = pathlib.Path(__file__).with_name("fixtures") / "acc_list_copy_explicit.p"
annotated = artifact_text(fixture)
program = annotated.replace("access @(current self=>SizedList Bool current->List Bool) @acc", "access @acc")
assert program != annotated

with tempfile.TemporaryDirectory(prefix="ir-acc-list-copy-") as directory:
	work = pathlib.Path(directory)

	def run(args, code=0):
		r = subprocess.run(list(map(str, args)), capture_output=True, timeout=600)
		assert r.returncode == code, (args, r.returncode, r.stdout, r.stderr)
		return r

	source, whole, pending, inert, resumed = [work / n for n in
		["input.p", "whole.a", "pending.a", "inert.a", "resumed.a"]]
	source.write_text(program)
	r = run([compiler, "--fuel", 4000000, 3000000, source, whole])
	total = int(re.search(rb"compiled: validation=\d+ work=(\d+);", r.stdout)[1])
	run([checker, whole, "copy"]); run([checker, whole, "main"])
	run([compiler, "--fuel", 4000000, total // 2, source, pending]); source.unlink()
	run([reader, pending, inert]); assert pending.read_bytes() == inert.read_bytes()
	run([compiler, "--fuel", 4000000, total - total // 2, inert, resumed])
	assert resumed.read_bytes() == whole.read_bytes()

	text, _, roots, spine, _ = graph(whole)
	for label in ["main", "expected", "empty_expected"]:
		text += f"#root {label}_nf (#proof_reduce_v1 {spine(roots[label])[1][0]});\n"
	request, actual, both = [work / n for n in ["request.a", "actual.a", "both.a"]]
	request.write_text(text)
	r = run([solver, request, "main_nf", actual, 3000000, 2000000])
	normal_work = int(re.search(rb"verified: validation=\d+ work=(\d+);", r.stdout)[1])
	run([solver, request, "main_nf", pending, 3000000, normal_work // 2])
	run([reader, pending, inert]); assert pending.read_bytes() == inert.read_bytes()
	run([solver, inert, "main_nf", resumed, 3000000, normal_work - normal_work // 2])
	assert resumed.read_bytes() == actual.read_bytes()
	run([solver, actual, "expected_nf", both, 3000000, 2000000])
	text, _, roots, spine, _ = graph(both)
	proof = spine(roots["main_nf"])[1][0]
	sequent = spine(spine(roots["expected_nf"])[1][1])[1]
	both.write_text(text + f"#root same (#proof_claim_v1 {proof} {' '.join(sequent)});\n")
	run([checker, both, "same"])

	# Independent actual-result comparison must distinguish the empty list.
	run([solver, both, "empty_expected_nf", resumed, 3000000, 2000000])
	text, _, roots, spine, _ = graph(resumed)
	proof = spine(roots["main_nf"])[1][0]
	sequent = spine(spine(roots["empty_expected_nf"])[1][1])[1]
	resumed.write_text(text + f"#root wrong (#proof_claim_v1 {proof} {' '.join(sequent)});\n")
	run([checker, resumed, "wrong"], 1)
	# The universal copy body must not accept a false smaller-size argument.
	control = artifact_text(fixture.with_name("acc_list_copy.p"))
	control = control.replace("access @acc", "access @(current self=>SizedList Bool current->List Bool) @acc")
	bad = control.replace("*down n (LT.step n) tail", "*down (Nat.succ n) (LT.step n) tail")
	assert bad != control
	source.write_text(bad); target = work / "invalid.a"
	r = run([compiler, "--fuel", 3000000, 2000000, source, target], 2)
	assert b"failed:" in r.stdout
	source.unlink()
	run([reader, target, inert]); assert target.read_bytes() == inert.read_bytes()
	r = run([compiler, "--fuel", 3000000, 0, inert, resumed], 2)
	assert b"failed:" in r.stdout and target.read_bytes() == resumed.read_bytes()
	# Artifact inputs remain explicit workspace continuations without --fuel.
	# A validated failed request is preserved; malformed state is rejected.
	r = run([compiler, target, resumed], 2)
	assert b"failed:" in r.stdout and target.read_bytes() == resumed.read_bytes()
	corrupted = work / "corrupted.a"
	corrupted.write_text(artifact_text(target) + "\n#root extra #proof_context_empty_v1;\n")
	resumed.write_bytes(b"previous output\n")
	run([compiler, corrupted, resumed], 1); assert resumed.read_bytes() == b"previous output\n"
	print(f"acc-list-copy: both motives omitted, native IH/result checks, "
		f"wrong descent rejection and exact source-free compilation/reduction replay passed; source_work={total}, normal_work={normal_work}")
