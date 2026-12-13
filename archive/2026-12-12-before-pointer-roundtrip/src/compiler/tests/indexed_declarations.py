#!/usr/bin/env python3
"""Check source indexed declarations through shared native formation."""

import pathlib
import re
import subprocess
import sys
import tempfile
from artifact import artifact_text
from artifact import artifact_bytes

compiler, solver, checker, reader = [pathlib.Path(a).resolve() for a in sys.argv[1:]]
repository = pathlib.Path(__file__).resolve().parents[3]
nat = "Nat := @{zero:*;succ:*->*;}; "
vec = nat + "Vec:=\\A:@ => @\\n:Nat => {nil:* Nat.zero;cons:(k:Nat)->A->* k->* (Nat.succ k);}; "

with tempfile.TemporaryDirectory(prefix="ir-indexed-declarations-") as directory:
	work = pathlib.Path(directory)

	def run(args, code=0):
		r = subprocess.run(list(map(str, args)), capture_output=True, timeout=120)
		assert r.returncode == code, (args, r.returncode, r.stdout, r.stderr)
		return r

	def compile_text(name, text):
		source, native = work / (name + ".p"), work / (name + ".a")
		source.write_text(text); run([compiler, source, native]); source.unlink()
		run([checker, native, "main"])
		assert not any(marker in artifact_bytes(native) for marker in [b"#data_declaration_", b"#data_member_", b"#elaboration_"])
		return native

	for name in ["00_vec.p", "01_fin.p", "02_eq.p", "03_matrix.p"]:
		source = repository / "examples/type-infer-and-check/level3" / name
		compile_text(name, artifact_text(source))
	compile_text("dependent-domains", nat + "D:=@\\A:@ => @\\x:A => {pack:(B:@)->(b:B)->* B b;}; "
		"main:=D.pack Nat Nat.zero; main::D Nat Nat.zero;")
	compile_text("generalized", nat + "D:=@\\n:Nat => {zero:* Nat.zero;step:* n->* (Nat.succ n);}; "
		"main:=D.step Nat.zero D.zero; main::D (Nat.succ Nat.zero);")
	compile_text("generalized-dependencies", nat + "D:=@\\A:@ => @\\x:A => {point:* A x;}; "
		"main:=D.point Nat Nat.zero; main::D Nat Nat.zero;")
	compile_text("shadow", nat + "D:=@\\n:Nat => {point:(n:Nat)->* n;}; main:=D.point Nat.zero; main::D Nat.zero;")
	compile_text("empty", nat + "D:=@\\n:Nat => {}; main:=\\x:D Nat.zero=>x;")
	compile_text("small-fiber", nat + "D:=@\\A:#U9 => {point:* #U8;}; main:=D.point; main::D #U8;")
	compile_text("computed-member", vec + "at:=\\n:Nat=>Vec Nat n; main:=(at Nat.zero).nil; main::Vec Nat Nat.zero;")
	compile_text("phantom-alias", nat + "Box:=\\A:@=>@\\n:Nat=>{box:* n;}; "
		"X:=Box Nat;Y:=Box Nat;main:=X.box Nat.zero;main::Y Nat.zero;")
	compile_text("family-code-action", nat + "D:=@\\n:Nat=>{point:* n;};main:=#Act D;main::D==D;")
	invalid = [
		vec + "main:=(Vec Nat).cons Nat.zero Nat.zero (Vec Nat).nil;main::Vec Nat Nat.zero;",
		vec + "main:=(Vec Nat).cons Nat.zero Nat.zero ((Vec Nat).cons Nat.zero Nat.zero (Vec Nat).nil);",
		nat + "D:=@\\n:Nat=>{point:* n;};E:=@\\n:Nat=>{point:* n;};main:=D.point Nat.zero;main::E Nat.zero;",
		nat + "D:=@\\n:Nat=>{point:* n;};main:=D.point @;",
		nat + "D:=@\\n:Nat=>{point:*;};main:=D;",
		nat + "D:=@\\n:Nat=>{bad:(* n->*)->* n;};main:=D;",
		nat + "D:=@\\n:Nat=>{point:* n;point:* n;};main:=D;",
		nat + "Bool:=@{false:*;true:*;};Box:=\\A:@=>@\\n:Nat=>{box:* n;};main:=(Box Nat).box Nat.zero;main::Box Bool Nat.zero;",
		nat + "F:=\\n:Nat=>@{box:*;};main:=F.box;",
		nat + "D:=@\\n:Nat=>{point:* n;};main:=D.point Nat.zero;main::Nat;",
	]
	for number, text in enumerate(invalid):
		source, native = work / "bad.p", work / "bad.a"; source.write_text(text); native.write_bytes(b"previous output\n")
		run([compiler, source, native], 1); assert native.read_bytes() == b"previous output\n", number

	def advance(source, native, fuel, validation=1000000):
		r = run([compiler, "--fuel", validation, fuel, source, native])
		match = re.search(rb"(compiled|pending|validating): validation=(\d+) work=(\d+); artifact saved\n$", r.stdout)
		assert match, r.stdout
		return match[1].decode(), int(match[2]), int(match[3])

	source, eager, whole, pending, final = [work / n for n in ["replay.p", "eager.a", "whole.a", "pending.a", "final.a"]]
	source.write_text(vec + "main:=(Vec Nat).cons Nat.zero Nat.zero (Vec Nat).nil;main::Vec Nat (Nat.succ Nat.zero);")
	run([compiler, source, eager]); state, _, total = advance(source, whole, 1000000)
	assert state == "compiled" and whole.read_bytes() == eager.read_bytes()
	for cut in sorted({0, 17, total // 2, total - 1}):
		assert advance(source, pending, cut) == ("pending", 3, cut)
		before = pending.read_bytes(); run([reader, pending, final]); assert final.read_bytes() == before
		assert advance(pending, final, 0, 0) == ("validating", 0, 0) and final.read_bytes() == before
		assert advance(pending, final, total - cut)[0] == "compiled" and final.read_bytes() == whole.read_bytes()
	assert advance(source, pending, total // 2)[0] == "pending"; source.unlink()
	assert advance(pending, final, total - total // 2)[0] == "compiled" and final.read_bytes() == whole.read_bytes()
	run([checker, final, "main"])
	provider = compile_text("provider", vec + "main:=(Vec Nat).nil;main::Vec Nat Nat.zero;")
	consumer = work / "consumer.p"; consumer.write_text("#import Nat;#import Vec;main:=(Vec Nat).cons Nat.zero Nat.zero (Vec Nat).nil;main::Vec Nat (Nat.succ Nat.zero);")
	run([compiler, "--imports", provider, consumer, final]); provider.unlink(); consumer.unlink()
	run([checker, final, "main"])
	# Both preceding literal formats remain inert; no compatibility interpreter
	# may discard the signature/captures introduced by the canonical recipe.
	for raw in ["#data_declaration_v1 seal #data_schemas_empty_v1",
		"#data_declaration_v2 seal #data_captures_empty_v1 #data_schemas_empty_v1"]:
		source.write_text("#artifact v1;#object seal #declaration_v1 v1;#root main (" + raw + ");")
		run([reader, source, pending]); final.write_bytes(b"previous output\n")
		run([compiler, pending, final], 1); assert final.read_bytes() == b"previous output\n"
	print("indexed-declarations: existing Vec/Fin/Eq/Matrix syntax, dependent/generalized indices, checked bounds/captures, namespace scope, exact source-free replay/imports and wrong fiber/seal/phase rejection passed")
