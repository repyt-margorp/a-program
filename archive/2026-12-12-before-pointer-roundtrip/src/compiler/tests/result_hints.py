#!/usr/bin/env python3
"""Check owner-local result discovery without treating a hint as a body proof."""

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
boolean = "Bool:=@{false:*;true:*;};"
loop = nat + "Loop:=@{node:*->*;};"
count = loop + "count:=\\x:Loop=>x @node child=>Nat.succ *child;count::Loop->Nat;main:=count;"
lambda_count = loop + "count:=\\x:Loop=>x @node child=>(\\n:Nat=>Nat.succ (*child n));count::Loop->Nat->Nat;main:=count;"
nested = loop + boolean + "count:=\\x:Loop=>x @node child=>(\\b:Bool=>b @false=>Nat.zero @true=>Nat.succ (*child b));count::Loop->Bool->Nat;main:=count;"
implicit = nat + "V:=\\A:@=>@\\n:Nat=>{node:A->* n->* (Nat.succ n);};" + (
	"count:=\\A:@=>\\n:Nat=>\\v:V A n=>v @node h t=>Nat.succ *t;"
	"count::(A:@)->(n:Nat)->V A n->Nat;main:=count;")
acc = "Acc:=\\A:@=>\\R:A->A->@=>@\\x:A=>{acc:(z:A)->((y:A)->R y z->* y)->* z;};"
rebuild = "rebuild:=\\A:@=>\\R:A->A->@=>\\x:A=>\\a:Acc A R x=>a @acc z down=>(Acc A R).acc z down;"
rebuild += "rebuild::(A:@)->(R:A->A->@)->(x:A)->Acc A R x->Acc A R x;"
local = loop + "combine:=\\a:Nat=>\\b:Nat=>Nat.succ b;count:=\\x:Loop=>x @node child=>{a:=*child;b:=*child;combine a b;};count::Loop->Nat;main:=count;"
quoted_local = local.replace("combine:=\\a:Nat=>\\b:Nat=>Nat.succ b;", "combine:=&(\\a:Nat=>\\b:Nat=>Nat.succ b);")
native_bind = loop + "count:=\\x:Loop=>x @node child=>#BIND Nat.zero (\\n:Nat=>Nat.succ *child);count::Loop->Nat;main:=count;"
dependent_local = nat + "Vec:=@\\n:Nat=>{nil:* Nat.zero;cons:(k:Nat)->Nat->* k->* (Nat.succ k);};" + (
	"replicate:=\\n:Nat=>n @(at=>Vec at) @zero=>Vec.nil @succ k=>Vec.cons k Nat.zero *k;"
	"Loop:=@{node:*->*;};count:=\\x:Loop=>x @node child=>{n:=Nat.zero;(\\v:Vec Nat.zero=>replicate n) *child;};count::Loop->Vec Nat.zero;main:=count;")

with tempfile.TemporaryDirectory(prefix="ir-result-hints-") as directory:
	work = pathlib.Path(directory)

	def run(args, code=0):
		r = subprocess.run(list(map(str, args)), capture_output=True, timeout=240)
		assert r.returncode == code, (args, r.returncode, r.stdout, r.stderr)
		return r

	def compile_text(name, text):
		source, native = work / (name + ".p"), work / (name + ".a")
		source.write_text(text)
		r = run([compiler, "--fuel", 2000000, 1000000, source, native]); source.unlink()
		match = re.search(rb"compiled: validation=\d+ work=(\d+);", r.stdout)
		assert match, r.stdout
		run([checker, native, "main"])
		assert b"#elaboration_result_" not in artifact_bytes(native)
		return native, int(match[1])

	def same_result(native, left="main", right="expected"):
		text, _, roots, spine, _ = graph(native)
		for name, label in [("actual_nf", left), ("expected_nf", right)]:
			text += f"#root {name} (#proof_reduce_v1 {spine(roots[label])[1][0]});\n"
		request, first, both = [work / n for n in ["request.a", "first.a", "both.a"]]
		request.write_text(text)
		run([solver, request, "actual_nf", first, 2000000, 1000000])
		run([solver, first, "expected_nf", both, 2000000, 1000000])
		text, _, roots, spine, _ = graph(both)
		proof = spine(roots["actual_nf"])[1][0]
		sequent = spine(spine(roots["expected_nf"])[1][1])[1]
		both.write_text(text + f"#root same (#proof_claim_v1 {proof} {' '.join(sequent)});\n")
		run([checker, both, "same"])

	compile_text("count", count)
	compile_text("lambda", lambda_count)
	compile_text("nested", nested)
	compile_text("implicit-index", implicit)
	compile_text("local-bindings", local)
	compile_text("quoted-local-callee", quoted_local)
	compile_text("native-bind", native_bind)
	compile_text("dependent-local-family", dependent_local)
	compile_text("unasserted", count.replace("count::Loop->Nat;", ""))
	compile_text("generic-rebuild", acc + rebuild + "main:=rebuild;")
	compute = artifact_text(pathlib.Path(__file__).with_name("fixtures") / "acc_compute.p")
	assert "a @(at self=>Nat) @acc" in compute
	compute = compute.replace("a @(at self=>Nat) @acc", "a @acc")
	compute += rebuild + "rebuilt:=rebuild Bool Edge Bool.true top;rebuilt_expected:=top;"
	native, _ = compile_text("acc-compute", compute)
	same_result(native); same_result(native, "rebuilt", "rebuilt_expected")

	# These all have a plausible result hint; the actual native body must fail.
	bad = [
		count.replace("count::Loop->Nat;", "count::Loop->Bool;").replace(loop, loop + boolean),
		loop + boolean + "bad:=\\x:Loop=>x @node child=>Nat.succ Bool.true;",
		loop + "bad:=\\x:Loop=>x @node child=>Nat.succ ((\\f:Nat->Nat=>Nat.zero) *child);",
		loop + "bad:=\\q:#U (#F #UNSPECIFIED #empty_effects Nat)=>\\x:Loop=>x @node child=>Nat.succ (#FORCE q);",
		lambda_count.replace("Nat.succ (*child n)", "Nat.succ child"),
		nested.replace("@false=>Nat.zero", "@false=>Bool.true"),
		count.replace("@node child=>Nat.succ *child", "@node child=>Nat.succ *child @unknown=>Nat.zero"),
		count.replace("count::Loop->Nat;", "Other:=@{zero:*;succ:*->*;};count::Loop->Other;"),
		loop + boolean + "bad:=\\x:Loop=>x @node child=>{n:=Nat.succ Bool.true;Nat.succ *child;};",
		loop + "bad:=\\q:#U (#F #UNSPECIFIED #empty_effects Nat)=>\\x:Loop=>x @node child=>{n:=#FORCE q;Nat.succ *child;};",
		local.replace("count::Loop->Nat;", "Other:=@{zero:*;succ:*->*;};count::Loop->Other;"),
	]
	for number, text in enumerate(bad):
		source, target = work / "bad.p", work / "bad.a"
		source.write_text(text); target.write_bytes(b"previous output\n")
		run([compiler, source, target], 1)
		assert target.read_bytes() == b"previous output\n", number

	for text in [lambda_count, nested, implicit, local, quoted_local, native_bind, dependent_local,
		acc + rebuild + "main:=rebuild;"]:
		source, whole, pending, inert, resumed = [work / n for n in ["replay.p", "whole.a", "pending.a", "inert.a", "resumed.a"]]
		source.write_text(text)
		r = run([compiler, "--fuel", 1000000, 1000000, source, whole])
		total = int(re.search(rb"compiled: validation=\d+ work=(\d+);", r.stdout)[1])
		for cut in sorted({0, total // 2, total - 1}):
			source.write_text(text)
			run([compiler, "--fuel", 1000000, cut, source, pending]); source.unlink()
			run([reader, pending, inert]); assert pending.read_bytes() == inert.read_bytes()
			run([compiler, "--fuel", 1000000, total - cut, inert, resumed])
			assert resumed.read_bytes() == whole.read_bytes(), cut
		run([checker, resumed, "main"])
	print("result-hints: recursive-IH motives, implicit index fields, Lambda/nested Match and chained local/BIND result types, dependent local families, generic Acc rebuild and actual Acc recursion, "
		"native evidence/results, unasserted discovery, false-body/quality/nominal rejection and exact source-free zero/half/last replay passed")
