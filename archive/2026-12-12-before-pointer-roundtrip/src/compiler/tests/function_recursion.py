#!/usr/bin/env python3
"""Check positive function recursion, native results and source-free replay."""

import pathlib
import re
import subprocess
import sys
import tempfile

from artifact import graph
from artifact import artifact_text
from artifact import artifact_bytes

compiler, solver, checker, reader = [pathlib.Path(a).resolve() for a in sys.argv[1:]]
nat = "Nat:=@{zero:*;succ:*->*;};"
tree = nat + "W:=@{leaf:*;node:(Nat->*)->*;};"
count = "count:=\\w:W=>w @leaf=>Nat.zero @node f=>Nat.succ (*f Nat.zero);"
acc = "Acc:=\\A:@=>\\R:A->A->@=>@\\x:A=>{acc:(z:A)->((y:A)->R y z->* y)->* z;};"

with tempfile.TemporaryDirectory(prefix="ir-function-recursion-") as directory:
	work = pathlib.Path(directory)

	def run(args, code=0):
		r = subprocess.run(list(map(str, args)), capture_output=True, timeout=120)
		assert r.returncode == code, (args, r.returncode, r.stdout, r.stderr)
		return r

	def compare(native):
		text, _, roots, spine, _ = graph(native)
		for label in ["main", "expected"]:
			proof = spine(roots[label])[1][0]
			text += f"#root {label}_nf (#proof_reduce_v1 {proof});\n"
		request, left, both = [work / n for n in ["request.a", "left.a", "both.a"]]
		request.write_text(text)
		run([solver, request, "main_nf", left, 1000000, 1000000])
		run([solver, left, "expected_nf", both, 1000000, 1000000])
		text, _, roots, spine, _ = graph(both)
		proof = spine(roots["main_nf"])[1][0]
		sequent = spine(spine(roots["expected_nf"])[1][1])[1]
		both.write_text(text + f"#root same (#proof_claim_v1 {proof} {' '.join(sequent)});\n")
		run([checker, both, "same"])

	def compile_text(name, text, result=True):
		source, native = work / (name + ".p"), work / (name + ".a")
		source.write_text(text); run([compiler, source, native]); source.unlink()
		run([checker, native, "main"])
		if result:
			run([checker, native, "expected"]); compare(native)
		return native

	compile_text("acc", nat + acc + "main:=\\n:Nat=>\\r:Nat->Nat->@=>\\p:Acc Nat r n=>p;", False)
	compile_text("acc-ih", nat + acc +
		"main:=\\A:@=>\\R:A->A->@=>\\x:A=>\\a:Acc A R x=>"
		"a @(z self=>Nat) @acc z down=>(\\rec:(y:A)->R y z->Nat=>Nat.zero) *down;", False)
	# Use the exact generic Acc declaration from the original algorithm.
	# Reversing an arbitrary relation cannot preserve the chosen descent/IH.
	original = artifact_text(pathlib.Path(__file__).with_name("fixtures") / "acc_quicksort.p")
	original_acc = original[original.index("Acc :="):original.index("accessibleSucc :=")]
	descent = ("main:=\\A:@=>\\R:A->A->@=>\\x:A=>\\a:Acc A R x=>"
		"a @(z self=>(y:A)->R y z->Acc A R y) @acc z down=>(\\y:A=>\\p:R y z=>down y p);")
	ih = ("main:=\\A:@=>\\R:A->A->@=>\\x:A=>\\a:Acc A R x=>"
		"a @(z self=>Nat) @acc z down=>(\\rec:(y:A)->R y z->Nat=>Nat.zero) *down;")
	extraction = ("main:=\\A:@=>\\R:A->A->@=>\\x:A=>"
		"\\q:#U (#F #TOTAL #empty_effects (Acc A R x))=>#EXTRACT (#FORCE q);")
	for name, body, valid in [
		("descent", descent, True),
		("ih", ih, True),
		("total-extraction", extraction, True),
		("wrong-descent", descent.replace("R y z", "R z y"), False),
		("wrong-ih-index", ih.replace("R y z", "R z y"), False),
		("wrong-ih-classifier", ih.replace("rec:(y:A)->R y z->Nat", "rec:Nat"), False),
		("partial-extraction", extraction.replace("#TOTAL", "#UNSPECIFIED"), False),
	]:
		source, target, inert, resumed = [work / (name + suffix) for suffix in
			[".p", ".a", "-inert.a", "-resumed.a"]]
		source.write_text(nat + original_acc + body)
		r = run([compiler, "--fuel", 1000000, 1000000, source, target], 0 if valid else 2)
		source.unlink()
		if valid:
			assert b"compiled:" in r.stdout
			run([checker, target, "main"])
		else:
			assert b"failed:" in r.stdout, (name, r.stdout)
			run([reader, target, inert]); assert target.read_bytes() == inert.read_bytes()
			r = run([compiler, "--fuel", 1000000, 0, inert, resumed], 2)
			assert b"failed:" in r.stdout and target.read_bytes() == resumed.read_bytes(), name
	print("acc-guards: chosen descent/IH relation indices and classifiers, total/partial extraction, "
		"independent positive checks and exact source-free terminal-failure replay passed")
	compile_text("acc-compute", artifact_text(pathlib.Path(__file__).resolve().parent / "fixtures/acc_compute.p"))
	for depth in [1, 2, 3]:
		value = "W.leaf"
		for i in range(depth):
			value = f"(W.node (\\n{i}:Nat=>{value}))"
		expected = "Nat.zero"
		for _ in range(depth):
			expected = f"(Nat.succ {expected})"
		compile_text(f"count-{depth}", tree + count + f"main:=count {value};main::Nat;expected:={expected};")

	dependent = nat + "D:=@\\n:Nat=>{leaf:(k:Nat)->* k;node:((k:Nat)->* k)->* Nat.zero;};"
	compile_text("dependent-function", dependent +
		"count:=\\n:Nat=>\\d:D n=>d @(size self=>Nat) @leaf k=>Nat.zero @node f=>Nat.succ (*f Nat.zero);"
		"main:=count Nat.zero (D.node (\\n:Nat=>D.leaf n));main::Nat;expected:=Nat.succ Nat.zero;")
	compile_text("dependent-domains", nat + "W:=@{leaf:*;node:((A:@)->A->*)->*;};" +
		"count:=\\w:W=>w @leaf=>Nat.zero @node f=>Nat.succ (*f Nat Nat.zero);"
		"main:=count (W.node (\\A:@=>\\x:A=>W.leaf));main::Nat;expected:=Nat.succ Nat.zero;")

	for i, body in enumerate(["(*->@)->*", "((*->@)->@)->*",
		"(#U (#F #UNSPECIFIED #empty_effects *))->*"]):
		source, native = work / "invalid.p", work / "invalid.a"
		source.write_text("D:=@{bad:" + body + ";};"); native.write_bytes(b"previous output\n")
		run([compiler, source, native], 1); assert native.read_bytes() == b"previous output\n", i

	for replay in [tree + count + "main:=count (W.node (\\n:Nat=>W.leaf));main::Nat;expected:=Nat.succ Nat.zero;",
		artifact_text(pathlib.Path(__file__).resolve().parent / "fixtures/acc_compute.p")]:
		source, whole, pending, resumed = [work / n for n in ["replay.p", "whole.a", "pending.a", "resumed.a"]]
		source.write_text(replay)
		r = run([compiler, "--fuel", 1000000, 1000000, source, whole])
		total = int(re.search(rb"compiled: validation=\d+ work=(\d+);", r.stdout)[1])
		for cut in sorted({0, 17, total // 2, total - 1}):
			run([compiler, "--fuel", 1000000, cut, source, pending])
			run([reader, pending, resumed]); assert pending.read_bytes() == resumed.read_bytes()
			run([compiler, "--fuel", 1000000, total - cut, resumed, resumed])
			assert resumed.read_bytes() == whole.read_bytes()
		run([compiler, "--fuel", 1000000, total // 2, source, pending]); source.unlink()
		run([compiler, "--fuel", 1000000, total - total // 2, pending, resumed])
		assert resumed.read_bytes() == whole.read_bytes(); compare(resumed)
	print("function-recursion: Acc formation, pointwise/dependent IH computation, strict positivity/quality rejection, native checking and exact source-free replay passed")
