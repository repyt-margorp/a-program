#!/usr/bin/env python3
"""Check indexed elimination, native evidence and exact cross-process replay."""

import pathlib
import re
import subprocess
import sys
import tempfile

from artifact import graph
from artifact import artifact_bytes

builder, compiler, solver, checker, reader = [pathlib.Path(a).resolve() for a in sys.argv[1:]]
nat = "Nat:=@{zero:*;succ:*->*;};"
boolean = "Bool:=@{false:*;true:*;};"
vec = nat + "Vec:=\\A:@=>@\\n:Nat=>{nil:* Nat.zero;cons:A->* n->* (Nat.succ n);};"
dependent = nat + "D:=@\\A:@=>@\\x:A=>{point:(B:@)->(b:B)->* B b;};"
symmetry = nat + "Eq:=\\A:@=>@\\x:A=>@\\y:A=>{refl:(z:A)->* z z;};" + (
	"sym:=\\A:@=>\\x:A=>\\y:A=>\\p:Eq A x y=>p @(left right self=>Eq A right left) "
	"@refl z=>(Eq A).refl z;main:=sym Nat Nat.zero Nat.zero ((Eq Nat).refl Nat.zero);"
	"main::Eq Nat Nat.zero Nat.zero;expected:=(Eq Nat).refl Nat.zero;")

with tempfile.TemporaryDirectory(prefix="ir-induction-indexed-") as directory:
	work = pathlib.Path(directory)

	def run(args, code=0):
		r = subprocess.run(list(map(str, args)), capture_output=True, timeout=240)
		assert r.returncode == code, (args, r.returncode, r.stdout, r.stderr)
		return r

	def same_result(native, first="main", second="expected", raw=False):
		text, _, roots, spine, _ = graph(native)
		for name, label in [("actual_nf", first), ("expected_nf", second)]:
			certificate = roots[label] if raw else spine(roots[label])[1][0]
			text += f"#root {name} (#proof_reduce_v1 {certificate});\n"
		request, left, both = [work / name for name in ["comparison.a", "left.a", "both.a"]]
		request.write_text(text)
		run([solver, request, "actual_nf", left, 1000000, 1000000])
		run([solver, left, "expected_nf", both, 1000000, 1000000])
		text, _, roots, spine, _ = graph(both)
		actual = spine(roots["actual_nf"])[1][0]
		sequent = spine(spine(roots["expected_nf"])[1][1])[1]
		text += f"#root same_image (#proof_claim_v1 {actual} {' '.join(sequent)});\n"
		both.write_text(text); run([checker, both, "same_image"])

	def compile_text(name, text, equal=True):
		source, native = work / (name + ".p"), work / (name + ".a")
		source.write_text(text); run([compiler, source, native]); source.unlink()
		run([checker, native, "main"])
		assert not any(marker in artifact_bytes(native) for marker in [b"#data_match_", b"#elaboration_induction_", b"#data_declaration_"])
		assert b"#proof_data_induction_v2" in artifact_bytes(native)
		if equal:
			run([checker, native, "expected"]); same_result(native)
		return native

	raw, inert = work / "raw.a", work / "inert.a"
	run([builder, raw]); run([reader, raw, inert]); raw.unlink()
	for label in ["main", "reduced", "expected"]:
		run([checker, inert, label])
	same_result(inert, raw=True)
	length = vec + ("length:=\\A:@=>\\n:Nat=>\\v:Vec A n=>v @nil=>Nat.zero @cons h t=>Nat.succ *t;"
		"main:=length Nat (Nat.succ Nat.zero) ((Vec Nat).cons Nat.zero (Vec Nat).nil);"
		"main::Nat;expected:=Nat.succ Nat.zero;")
	compile_text("length", length)
	copy = vec + ("copy:=\\A:@=>\\n:Nat=>\\v:Vec A n=>v @(size self=>Vec A size) "
		"@nil=>(Vec A).nil @cons h t=>(Vec A).cons h *t;"
		"main:=copy Nat (Nat.succ Nat.zero) ((Vec Nat).cons Nat.zero (Vec Nat).nil);"
		"main::Vec Nat (Nat.succ Nat.zero);expected:=(Vec Nat).cons Nat.zero (Vec Nat).nil;")
	compile_text("copy", copy)
	inferred_copy = copy.replace(" @(size self=>Vec A size) ", " ")
	inferred_copy += "copy::(A:@)->(n:Nat)->Vec A n->Vec A n;"
	compile_text("copy-inferred", inferred_copy)
	compile_text("symmetry", symmetry)
	compile_text("dependent", dependent + ("copy:=\\A:@=>\\x:A=>\\v:D A x=>v @(B y self=>D B y) "
		"@point B b=>D.point B b;main:=copy Nat Nat.zero (D.point Nat Nat.zero);"
		"main::D Nat Nat.zero;expected:=D.point Nat Nat.zero;"))
	compile_text("dependent-inferred", dependent + ("copy:=\\A:@=>\\x:A=>\\v:D A x=>v "
		"@point B b=>D.point B b;copy::(A:@)->(x:A)->D A x->D A x;"
		"main:=copy Nat Nat.zero (D.point Nat Nat.zero);"
		"main::D Nat Nat.zero;expected:=D.point Nat Nat.zero;"))
	changed = nat + boolean + "D:=@\\A:@=>{box:(B:@)->* B;node:(B:@)->* B->* B;shift:(B:@)->* B->* Nat;};"
	compile_text("changed-result", changed + ("copy:=\\A:@=>\\v:D A=>v @(B self=>D B) "
		"@box B=>D.box B @node B c=>D.node B *c @shift B c=>D.shift B *c;"
		"main:=copy Nat (D.shift Bool (D.node Bool (D.box Bool)));main::D Nat;"
		"expected:=D.shift Bool (D.node Bool (D.box Bool));"))
	bad_programs = [
		vec + "copy:=\\A:@=>\\n:Nat=>\\v:Vec A n=>v @nil=>Nat.zero @cons h t=>(Vec A).cons h *t;",
		inferred_copy + "copy::(A:@)->(n:Nat)->Vec A n->Vec A Nat.zero;",
		dependent + "main:=\\A:@=>\\x:A=>\\v:D A x=>v @(self=>Nat) @point B b=>Nat.zero;",
		dependent + "main:=\\A:@=>\\x:A=>\\v:D A x=>v @(B y self extra=>Nat) @point B b=>Nat.zero;",
		dependent + "main:=\\A:@=>\\x:A=>\\v:D A x=>v @(B y self=>D B y) @point B b=>Nat.zero;",
		dependent + "main:=\\A:@=>\\x:A=>\\v:D A x=>v @(B y self=>D B y);",
		dependent + "main:=\\A:@=>\\x:A=>\\v:D A x=>v @(B y self=>D B y) @point B b=>D.point Nat Nat.zero;",
	]
	for text in bad_programs:
		source, target = work / "bad.p", work / "bad.a"
		source.write_text(text); target.write_bytes(b"previous output\n")
		run([compiler, source, target], 1); assert target.read_bytes() == b"previous output\n"

	def advance(source, target, fuel, validation=1000000):
		r = run([compiler, "--fuel", validation, fuel, source, target])
		match = re.search(rb"(compiled|pending|validating): validation=(\d+) work=(\d+); artifact saved\n$", r.stdout)
		assert match, r.stdout
		return match[1].decode(), int(match[3])

	source, whole, pending, resumed = [work / name for name in ["replay.p", "whole.a", "pending.a", "resumed.a"]]
	source.write_text(symmetry); state, total = advance(source, whole, 1000000); assert state == "compiled"
	for cut in sorted({0, 17, total // 2, total - 1}):
		assert advance(source, pending, cut) == ("pending", cut)
		run([reader, pending, resumed]); assert pending.read_bytes() == resumed.read_bytes()
		assert advance(pending, resumed, 0, 0) == ("validating", 0) and pending.read_bytes() == resumed.read_bytes()
		assert advance(pending, resumed, total - cut) == ("compiled", total - cut)
		assert resumed.read_bytes() == whole.read_bytes()
	assert advance(source, pending, total // 2)[0] == "pending"; source.unlink()
	assert advance(pending, resumed, total - total // 2)[0] == "compiled" and resumed.read_bytes() == whole.read_bytes()
	run([checker, resumed, "main"])
	print("induction-indexed-cli: native indexed elimination, source Vec length/copy, multiple/dependent indices, changed result fibers, wrong motives/coverage/results, native images and exact source-free replay passed")
