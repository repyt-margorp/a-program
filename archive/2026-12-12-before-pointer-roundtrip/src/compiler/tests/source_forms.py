#!/usr/bin/env python3
"""Check source quotation, dependent binding and checked function phase adapters."""

import pathlib
import re
import subprocess
import sys
import tempfile

from artifact import graph
from artifact import artifact_bytes

compiler, solver, checker, reader = [pathlib.Path(a).resolve() for a in sys.argv[1:]]
nat = "Nat:=@{zero:*;succ:*->*;};"
boolean = "Bool:=@{false:*;true:*;};"

with tempfile.TemporaryDirectory(prefix="ir-source-forms-") as directory:
	work = pathlib.Path(directory)

	def run(args, code=0):
		r = subprocess.run(list(map(str, args)), capture_output=True, timeout=120)
		assert r.returncode == code, (args, r.returncode, r.stdout, r.stderr)
		return r

	def same_result(native):
		text, _, roots, spine, _ = graph(native)
		for label in ["main", "expected"]:
			text += f"#root {label}_nf (#proof_reduce_v1 {spine(roots[label])[1][0]});\n"
		request, left, both = [work / n for n in ["request.a", "left.a", "both.a"]]
		request.write_text(text)
		run([solver, request, "main_nf", left, 1000000, 1000000])
		run([solver, left, "expected_nf", both, 1000000, 1000000])
		text, _, roots, spine, _ = graph(both)
		proof = spine(roots["main_nf"])[1][0]
		sequent = spine(spine(roots["expected_nf"])[1][1])[1]
		both.write_text(text + f"#root same (#proof_claim_v1 {proof} {' '.join(sequent)});\n")
		run([checker, both, "same"])

	cases = {
		"local": nat + "main:={x:=Nat.zero;y:=Nat.succ x;Nat.succ y;};main::Nat;expected:=Nat.succ (Nat.succ Nat.zero);",
		"shadow": nat + "x:=Nat.zero;main:={x:=Nat.succ x;x:=Nat.succ x;x;};main::Nat;expected:=Nat.succ (Nat.succ Nat.zero);",
		"sequence": nat + "main:={Nat.zero;Nat.succ Nat.zero;};main::Nat;expected:=Nat.succ Nat.zero;",
		"function": nat + "main:={f:=\\n:Nat=>Nat.succ n;f Nat.zero;};main::Nat;expected:=Nat.succ Nat.zero;",
		"nested": nat + "main:={x:=Nat.zero;{y:=Nat.succ x;y;};};main::Nat;expected:=Nat.succ Nat.zero;",
		"dependent": nat + "D:=@\\n:Nat=>{point:(k:Nat)->* k;};main:={n:=Nat.zero;D.point n;};main::D Nat.zero;expected:=D.point Nat.zero;",
		"quotation": nat + "call:=\\f:Nat->Nat=>f Nat.zero;main:=call (&(\\n:Nat=>Nat.succ n));main::Nat;expected:=Nat.succ Nat.zero;",
		"quoted-variable": nat + "call:=\\f:Nat->Nat=>(&f) Nat.zero;main:=call (&(\\n:Nat=>n));main::Nat;expected:=Nat.zero;",
		"phase": nat + "D:=@\\x:Nat=>@\\y:Nat=>{point:* x y;};use:=\\f:Nat->Nat->@=>f Nat.zero Nat.zero;main:=use D;expected:=D Nat.zero Nat.zero;",
		"captured-phase": nat + "D:=@\\x:Nat=>@\\y:Nat=>{point:* x y;};Box:=\\R:Nat->Nat->@=>@{box:*;};pick:=\\b:Box D=>b @box=>Nat.zero;main:=pick (Box D).box;main::Nat;expected:=Nat.zero;",
		"same-capture": nat + "Box:=\\A:@=>@{box:*;};take:=\\b:Box Nat=>b @box=>Nat.zero;main:=take (Box Nat).box;main::Nat;expected:=Nat.zero;",
		"captured-field": nat + "Box:=\\A:@=>@{box:A->*;};take:=\\A:@=>\\b:Box A=>b @box x=>x;main:=take Nat ((Box Nat).box Nat.zero);main::Nat;expected:=Nat.zero;",
		"captured-reflexivity": nat + "Box:=\\A:@=>@{box:*;};main:=#Act (Box Nat);main::(Box Nat)==(Box Nat);expected:=#Act (Box Nat);",
	}
	for name, text in cases.items():
		source, native = work / (name + ".p"), work / (name + ".a")
		source.write_text(text); run([compiler, source, native]); source.unlink()
		run([checker, native, "main"]); run([checker, native, "expected"]); same_result(native)

	bad = ["main:={};", "main:={x:=@;};", "main:={x:=y;x;};",
		nat + boolean + "Box:=\\A:@=>@{box:*;};take:=\\b:Box Nat=>b @box=>Nat.zero;main:=take (Box Bool).box;",
		nat + boolean + "Box:=\\A:@=>@{box:A->*;};take:=\\A:@=>\\b:Box A=>b @box x=>x;main:=take Nat ((Box Bool).box Bool.true);",
		nat + boolean + "Box:=\\A:@=>@{box:*;};main:=#Act (Box Nat);main::(Box Nat)==(Box Bool);",
		nat + "main:=\\x:Nat=>&x;",
		nat + "main:=\\m:#U (#F #UNSPECIFIED #empty_effects Nat)=>{x:=#FORCE m;Nat.zero;};",
		nat + boolean + "D:=@\\x:Nat=>{point:* x;};use:=\\f:Bool->@=>f Bool.true;main:=use D;",
		nat + "D:=@\\x:Nat=>{point:* x;};E:=@\\x:Nat=>{point:* x;};main:=D.point Nat.zero;main::E Nat.zero;",
		"main:=" + "&" * 600 + "@;", "main:={" + "@;" * 600 + "@;};"]
	for i, text in enumerate(bad):
		source, native = work / "bad.p", work / "bad.a"
		source.write_text(text); native.write_bytes(b"previous output\n")
		run([compiler, source, native], 1); assert native.read_bytes() == b"previous output\n", i

	for replay in ["dependent", "phase"]:
		source, whole, pending, final = [work / n for n in ["replay.p", "whole.a", "pending.a", "final.a"]]
		source.write_text(cases[replay])
		r = run([compiler, "--fuel", 1000000, 1000000, source, whole])
		total = int(re.search(rb"compiled: validation=\d+ work=(\d+);", r.stdout)[1])
		for cut in sorted({0, 17, total // 2, total - 1}):
			run([compiler, "--fuel", 1000000, cut, source, pending])
			run([reader, pending, final]); assert pending.read_bytes() == final.read_bytes()
			run([compiler, "--fuel", 1000000, total - cut, final, final]); assert final.read_bytes() == whole.read_bytes()
		run([compiler, "--fuel", 1000000, total // 2, source, pending]); source.unlink()
		run([compiler, "--fuel", 1000000, total - total // 2, pending, final])
		assert final.read_bytes() == whole.read_bytes(); same_result(final)
	print("source-forms: quotation, local/dependent BIND, lexical scope, checked phase adaptation, native results, malformed/quality/nominal controls and exact source-free replay passed")
