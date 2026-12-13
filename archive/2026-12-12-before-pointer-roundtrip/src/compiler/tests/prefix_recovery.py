#!/usr/bin/env python3
"""Check inferred Pi prefixes, original scopes and independent native proofs."""

import pathlib
import re
import subprocess
import sys
import tempfile
from artifact import artifact_bytes

compiler, solver, checker, reader = [pathlib.Path(a).resolve() for a in sys.argv[1:]]
nat = "Nat:=@{zero:*;succ:*->*;};"
boolean = "Bool:=@{false:*;true:*;};"
vec = nat + "Vec:=\\A:@=>@\\n:Nat=>{nil:* Nat.zero;cons:A->* n->* (Nat.succ n);};"
required = vec + "main:=(Vec Nat).cons Nat.zero (Vec Nat).nil;main::Vec Nat (Nat.succ Nat.zero);"

with tempfile.TemporaryDirectory(prefix="ir-prefix-recovery-") as directory:
	work = pathlib.Path(directory)

	def run(args, code=0):
		r = subprocess.run(list(map(str, args)), capture_output=True, timeout=120)
		assert r.returncode == code, (args, r.returncode, r.stdout, r.stderr)
		return r

	def compile_text(name, text):
		source, native = work / (name + ".p"), work / (name + ".a")
		source.write_text(text); run([compiler, source, native]); source.unlink()
		run([checker, native, "main"])
		assert not any(marker in artifact_bytes(native) for marker in [b"#elaboration_recover_", b"#elaborate_application_", b"#data_declaration_"])
		return native

	compile_text("required", required)
	compile_text("scoped", vec + "main:=\\A:@=>\\x:A=>\\n:Nat=>\\v:Vec A n=>(Vec A).cons x v;"
		"main::(A:@)->A->(n:Nat)->Vec A n->Vec A (Nat.succ n);")
	compile_text("alias", vec + "cons:=(Vec Nat).cons;empty:=(Vec Nat).nil;main:=cons Nat.zero empty;main::Vec Nat (Nat.succ Nat.zero);")
	compile_text("partial", vec + "head:=(Vec Nat).cons Nat.zero;main:=head Nat.zero (Vec Nat).nil;main::Vec Nat (Nat.succ Nat.zero);")
	id_source = nat + "id:=\\A:@=>\\x:A=>x;"
	compile_text("generic", id_source + "main:=id Nat.zero;main::Nat;")
	compile_text("explicit", id_source + "main:=id Nat Nat.zero;main::Nat;")
	compile_text("explicit-first", id_source + "main:=id Nat;main::Nat->Nat;")
	compile_text("variable", nat + "main:=\\f:((A:@)->A->A)=>f Nat.zero;main::((A:@)->A->A)->Nat;")
	compile_text("thunk", nat + "id:=#THUNK (\\A:@=>\\x:A=>x);main:=id Nat.zero;main::Nat;")
	compile_text("returning", nat + "id:=\\A:@=>#THUNK (\\x:A=>x);main:=id Nat.zero;main::Nat;")
	# A returned function may omit its own prefix after an earlier explicit
	# application has succeeded. Reuse that checked callee during recovery.
	later = nat + "f:=\\n:Nat=>\\A:@=>\\x:A=>x;"
	compile_text("later-prefix", later + "main:=f Nat.zero Nat.zero;main::Nat;")
	compile_text("later-explicit", later + "main:=f Nat.zero Nat Nat.zero;main::Nat;")
	compile_text("later-explicit-first", later + "main:=f Nat.zero Nat;main::Nat->Nat;")
	compile_text("two", nat + boolean + "first:=\\A:@=>\\B:@=>\\x:A=>\\y:B=>x;main:=first Nat.zero Bool.true;main::Nat;")
	compile_text("dependent", nat + "D:=@\\A:@=>@\\x:A=>{point:* A x;};"
		"get:=\\A:@=>\\x:A=>\\v:D A x=>v;main:=get (D.point Nat Nat.zero);main::D Nat Nat.zero;")
	lambda_case = nat + boolean + "apply:=\\A:@=>\\f:Nat->A=>\\n:Nat=>f n;main:=apply (\\x:Nat=>Bool.true) Nat.zero;main::Bool;"
	compile_text("lambda", lambda_case)
	invalid = [
		id_source + "main:=id Nat;main::@;",
		nat + boolean + "same:=\\A:@=>\\x:A=>\\y:A=>x;main:=same Nat.zero Bool.true;",
		"D:=@{one:*;};E:=@{one:*;};same:=\\A:@=>\\x:A=>\\y:A=>x;main:=same D.one E.one;",
		nat + "unused:=\\n:Nat=>\\x:Nat=>x;main:=unused Nat.zero;main::Nat;",
		vec + "Bool:=@{true:*;};main:=(Vec Nat).cons Bool.true (Vec Nat).nil;",
		vec + "Other:=\\A:@=>@\\n:Nat=>{nil:* Nat.zero;};main:=(Vec Nat).cons Nat.zero (Other Nat).nil;",
		nat + "bad:=\\A:#U3=>\\x:A=>x;main:=bad @;",
		nat + "D:=@\\n:Nat=>{point:* n;};get:=\\n:Nat=>\\v:D n=>v;"
		"main:=\\x:Nat=>\\y:Nat=>\\p:x==y=>\\v:D x=>get v;"
		"main::(x:Nat)->(y:Nat)->(p:x==y)->D x->D y;",
	]
	for number, text in enumerate(invalid):
		source, native = work / "bad.p", work / "bad.a"; source.write_text(text); native.write_bytes(b"previous output\n")
		run([compiler, source, native], 1); assert native.read_bytes() == b"previous output\n", number

	def advance(source, target, fuel, validation=1000000):
		r = run([compiler, "--fuel", validation, fuel, source, target])
		match = re.search(rb"(compiled|pending|validating): validation=(\d+) work=(\d+); artifact saved\n$", r.stdout)
		assert match, r.stdout
		return match[1].decode(), int(match[2]), int(match[3])

	source, whole, pending, final = [work / n for n in ["replay.p", "whole.a", "pending.a", "final.a"]]
	source.write_text(required)
	state, _, total = advance(source, whole, 3000000); assert state == "compiled"
	for cut in sorted({0, 17, total // 2, total - 1}):
		assert advance(source, pending, cut) == ("pending", 3, cut)
		before = pending.read_bytes(); run([reader, pending, final]); assert final.read_bytes() == before
		assert advance(pending, final, 0, 0) == ("validating", 0, 0) and final.read_bytes() == before
		assert advance(pending, final, total - cut)[0] == "compiled" and final.read_bytes() == whole.read_bytes()
	assert advance(source, pending, total // 2)[0] == "pending"; source.unlink()
	assert advance(pending, final, total - total // 2)[0] == "compiled" and final.read_bytes() == whole.read_bytes()
	# A second replay includes matching below alpha-renamed Pi binders.
	source.write_text(lambda_case); state, _, total = advance(source, whole, 1000000); assert state == "compiled"
	assert advance(source, pending, total // 2)[0] == "pending"; source.unlink()
	assert advance(pending, final, total - total // 2)[0] == "compiled" and final.read_bytes() == whole.read_bytes()
	provider = compile_text("provider", vec + "cons:=(Vec Nat).cons;main:=(Vec Nat).nil;")
	source.write_text("#import Nat;#import Vec;#import cons;main:=cons Nat.zero (Vec Nat).nil;main::Vec Nat (Nat.succ Nat.zero);")
	run([compiler, "--imports", provider, source, final]); provider.unlink(); source.unlink()
	run([checker, final, "main"]); run([solver, final, "main", whole, 1000000, 1000000]); run([checker, whole, "main"])
	print("prefix-recovery: inferred/dependent/scoped constructor and function prefixes, explicit priority, alpha matching, no expectation feedback/reflection, nominal conflicts, exact saved replay and deleted-provider native proofs passed")
