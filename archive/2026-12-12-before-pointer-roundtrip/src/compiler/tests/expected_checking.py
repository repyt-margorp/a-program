#!/usr/bin/env python3
"""Check expected-type propagation through ordinary native indexed induction."""

import pathlib
import re
import subprocess
import sys
import tempfile

from artifact import graph
from artifact import artifact_text
from artifact import artifact_bytes

compiler, solver, checker, reader = [pathlib.Path(a).resolve() for a in sys.argv[1:]]
fixture = pathlib.Path(__file__).with_name("fixtures") / "expected_empty_fiber.p"
program = artifact_text(fixture)

with tempfile.TemporaryDirectory(prefix="ir-expected-checking-") as directory:
	work = pathlib.Path(directory)

	def run(args, code=0):
		r = subprocess.run(list(map(str, args)), capture_output=True, timeout=240)
		assert r.returncode == code, (args, r.returncode, r.stdout, r.stderr)
		return r

	source, whole, pending, inert, resumed = [work / n for n in
		["input.p", "whole.a", "pending.a", "inert.a", "resumed.a"]]
	source.write_text(program)
	r = run([compiler, "--fuel", 2000000, 2000000, source, whole])
	total = int(re.search(rb"compiled: validation=\d+ work=(\d+);", r.stdout)[1])
	for name in ["main", "result"]:
		run([checker, whole, name])
	for cut in sorted({0, total // 2, total - 1}):
		source.write_text(program)
		run([compiler, "--fuel", 2000000, cut, source, pending]); source.unlink()
		run([reader, pending, inert]); assert pending.read_bytes() == inert.read_bytes()
		run([compiler, "--fuel", 2000000, total - cut, inert, resumed])
		assert resumed.read_bytes() == whole.read_bytes(), cut
		run([checker, resumed, "main"])

	def compare(native):
		text, _, roots, spine, _ = graph(native)
		for name in ["result", "expected"]:
			text += f"#root {name}_nf (#proof_reduce_v1 {spine(roots[name])[1][0]});\n"
		request, actual, both = [work / n for n in ["request.a", "actual.a", "both.a"]]
		request.write_text(text)
		run([solver, request, "result_nf", actual, 2000000, 2000000])
		run([solver, actual, "expected_nf", both, 2000000, 2000000])
		text, _, roots, spine, _ = graph(both)
		proof = spine(roots["result_nf"])[1][0]
		sequent = spine(spine(roots["expected_nf"])[1][1])[1]
		both.write_text(text + f"#root same (#proof_claim_v1 {proof} {' '.join(sequent)});\n")
		run([checker, both, "same"])

	compare(whole)
	# The index is an arbitrary nominal enumeration, not a distinguished Nat.
	enum = ("Nat:=@{zero:*;succ:*->*;};Bool:=@{false:*;true:*;};"
		"Key:=@{missing:*;live:*;};Only:=@\\k:Key=>{item:* Key.live;};"
		"Pack:=@{pack:((p:Only Key.missing)->Nat)->*;};"
		"main:=Pack.pack (&(\\p:Only Key.missing=>p @item=>Bool.true));"
		"result:=main @pack f=>Nat.succ Nat.zero;expected:=Nat.succ Nat.zero;")
	source.write_text(enum); run([compiler, source, resumed]); run([checker, resumed, "main"]); compare(resumed)
	# &f already denotes the chosen quotation. Checking an argument must not
	# replace that neutral value by THUNK(FORCE f), which has no judgemental eta.
	quotation = ("Nat:=@{zero:*;succ:*->*;};Wrap:=@{wrap:(Nat->Nat)->*;};"
		"result:=\\f:Nat->Nat=>Wrap.wrap (&f);"
		"result::(f:Nat->Nat)->Wrap;"
		"expected:=\\f:Nat->Nat=>Wrap.wrap f;")
	source.write_text(quotation); run([compiler, source, resumed]); compare(resumed)
	# The expected target depends on an actual index variable, then on the
	# scrutinee itself. Native induction checks the generalized motives/bodies.
	indexed = ("Nat:=@{zero:*;succ:*->*;};"
		"Indexed:=@\\n:Nat=>{base:* Nat.zero;push:(n:Nat)->* n->* (Nat.succ n);};"
		"Pack:=@{pack:((n:Nat)->Indexed n->Indexed n)->*;};"
		"main:=Pack.pack (&(\\n:Nat=>\\v:Indexed n=>v "
		"@base=>Indexed.base @push n p=>Indexed.push n p));"
		"result:=main @pack f=>f (Nat.succ Nat.zero) (Indexed.push Nat.zero Indexed.base);"
		"expected:=Indexed.push Nat.zero Indexed.base;")
	source.write_text(indexed); run([compiler, source, resumed]); run([checker, resumed, "main"]); compare(resumed)
	for replacement in ["Nat.zero", "Indexed.push (Nat.succ n) p"]:
		invalid = indexed.replace("Indexed.push n p", replacement)
		assert invalid != indexed
		source.write_text(invalid); run([compiler, source, resumed], 1)
	self_target = ("Unit:=@{unit:*;};At:=@\\x:Unit=>{at:* Unit.unit;};"
		"Pack:=@{pack:((u:Unit)->At u)->*;};"
		"main:=Pack.pack (&(\\u:Unit=>u @unit=>At.at));"
		"result:=main @pack f=>f Unit.unit;expected:=At.at;")
	source.write_text(self_target); run([compiler, source, resumed]); run([checker, resumed, "main"]); compare(resumed)
	# A native induction motive supplies the expected branch type as well.
	# Check every branch even though the selected outer constructor is zero.
	branch = artifact_text(fixture.with_name("expected_branch.p"))
	source.write_text(branch)
	r = run([compiler, "--fuel", 2000000, 2000000, source, whole]); run([checker, whole, "main"])
	branch_work = int(re.search(rb"compiled: validation=\d+ work=(\d+);", r.stdout)[1])
	run([compiler, "--fuel", 2000000, branch_work // 2, source, pending]); source.unlink()
	run([compiler, "--fuel", 2000000, branch_work - branch_work // 2, pending, resumed])
	assert resumed.read_bytes() == whole.read_bytes()
	run([checker, resumed, "main"])
	invalid_branch = branch.replace("@succ n=>(\\p:NoZero Nat.zero=>Nat.zero)",
		"@succ n=>(\\p:NoZero Nat.zero=>Bool.true)")
	assert invalid_branch != branch
	source.write_text(invalid_branch); resumed.write_bytes(b"previous output\n")
	run([compiler, source, resumed], 1); assert resumed.read_bytes() == b"previous output\n"

	bad = [
		# A reachable zero constructor cannot be discarded as an empty fiber.
		program.replace("next:(k:Nat)->* (Nat.succ k);", "here:* Nat.zero;next:(k:Nat)->* (Nat.succ k);")
			.replace("@next k=>Bool.true", "@here=>Bool.true @next k=>Bool.true"),
		# An unknown result index may overlap the selected zero index.
		program.replace("next:(k:Nat)->* (Nat.succ k);", "any:(k:Nat)->* k;next:(k:Nat)->* (Nat.succ k);")
			.replace("@next k=>Bool.true", "@any k=>Bool.true @next k=>Bool.true"),
		# Expected checking must preserve the lambda's authored domain.
		program.replace("&(\\p:NoZero Nat.zero", "&(\\p:NoZero (Nat.succ Nat.zero)"),
		program.replace("Wanted:=", "Other:=@\\n:Nat=>{next:(k:Nat)->* (Nat.succ k);};Wanted:=")
			.replace("&(\\p:NoZero Nat.zero", "&(\\p:Other Nat.zero"),
		program + "bad:=main @mk f=>f (NoZero.next Nat.zero);",
		program + "result::Bool;",
	]
	for number, text in enumerate(bad):
		assert text != program, number
		source.write_text(text); resumed.write_bytes(b"previous output\n")
		run([compiler, source, resumed], 1); assert resumed.read_bytes() == b"previous output\n", number
	print("expected-checking: formed targets through quoted lambdas, ordinary empty-fiber "
		"type codes, nominal enum indices, actual result, reachable/unknown/domain/witness/"
		"expectation rejection and exact source-free zero/half/last replay passed")
