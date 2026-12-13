#!/usr/bin/env python3
"""Check fixed-family Equality observation and witness-dependent induction."""

import pathlib
import re
import shutil
import subprocess
import sys
import tempfile

from artifact import graph
from artifact import artifact_bytes

compiler, solver, checker, reader = [pathlib.Path(a).resolve() for a in sys.argv[1:]]
nat = "Nat:=@{zero:*;succ:*->*;};"
boolean = "Bool:=@{false:*;true:*;};"
branches = " @zero=>Nat.zero @succ x y p=>*p"
data = nat + boolean + "D:=@\\A:@=>{box:(B:@)->* B;node:(B:@)->* B->* B;shift:(B:@)->* B->* Nat;};"
data_branches = " @box A B R=>Nat.zero @node A B R x y p=>*p @shift A B R x y p=>*p"

with tempfile.TemporaryDirectory(prefix="ir-datatype-equality-") as directory:
	work = pathlib.Path(directory)

	def run(args, code=0):
		try:
			r = subprocess.run(list(map(str, args)), capture_output=True, timeout=240)
		except subprocess.TimeoutExpired:
			evidence = pathlib.Path(tempfile.mkdtemp(prefix="ir-datatype-equality-timeout-"))
			for path in work.iterdir():
				if path.is_file():
					shutil.copy2(path, evidence / path.name)
			print("Retained timed-out work:", evidence, flush=True)
			raise
		if r.returncode != code:
			evidence = pathlib.Path(tempfile.mkdtemp(prefix="ir-datatype-equality-failure-"))
			for path in work.iterdir():
				if path.is_file():
					shutil.copy2(path, evidence / path.name)
			print("Retained failed comparison:", evidence, flush=True)
		assert r.returncode == code, (args, r.returncode, r.stdout, r.stderr)
		return r

	def same_result(native, second="expected", equal=True):
		text, _, roots, spine, _ = graph(native)
		for name in ["main", second]:
			proof = spine(roots[name])[1][0]
			text += f"#root {name}_nf (#proof_reduce_v1 {proof});\n"
		request, left, both = [work / name for name in ["request.a", "left.a", "both.a"]]
		request.write_text(text)
		run([solver, request, "main_nf", left, 1000000, 3000000])
		run([solver, left, second + "_nf", both, 1000000, 3000000])
		text, _, roots, spine, _ = graph(both)
		actual = spine(roots["main_nf"])[1][0]
		sequent = spine(spine(roots[second + "_nf"])[1][1])[1]
		both.write_text(text + f"#root same_image (#proof_claim_v1 {actual} {' '.join(sequent)});\n")
		run([checker, both, "same_image"], 0 if equal else 1)

	def compile_text(name, text, compare=False, windowed=False):
		print("datatype Equality case:", name, flush=True)
		source, native = work / (name + ".p"), work / (name + ".a")
		source.write_text(text)
		if windowed:
			validation, current, total = 1000000, source, 0
			while True:
				target = native if current == source else work / (name + "-next.a")
				r = run([compiler, "--fuel", validation, 100000, current, target])
				m = re.search(rb"(compiled|pending|validating): validation=(\d+) work=(\d+); artifact saved\n$", r.stdout)
				assert m, r.stdout
				state, spent = m[1].decode(), int(m[3]); total += spent
				if current == source:
					source.unlink()
				else:
					target.replace(native)
				print(name, state, "cumulative work", total, flush=True)
				if state == "compiled":
					break
				if state == "validating":
					validation *= 2
				current = native
		else:
			run([compiler, source, native]); source.unlink()
		run([checker, native, "main"])
		if compare:
			same_result(native)
		return native

	compile_text("neutral-canonical", nat + "main:=\\n:Nat=>(#Act n)" + branches + ";main::Nat->Nat;")
	closed = compile_text("closed-canonical", nat + "n:=#EXTRACT (Nat.succ Nat.zero);main:=(#Act n)" + branches +
		";main::Nat;expected:=Nat.zero;", True)
	bind = "\\x:Nat=>\\y:Nat=>\\p:x==y=>\\q:x==y=>"
	selected = compile_text("selected-recursive", nat + "main:=" + bind + "((#Act Nat.succ) x y p)" + branches +
		";expected:=" + bind + "p" + branches + ";wrong:=" + bind + "q" + branches + ";", True)
	same_result(selected, "wrong", False)
	# The motive depends on the path itself, not only its two endpoints.
	proof_branches = " @false=>#Act (#EXTRACT (#Act Bool.false)) @true=>#Act (#EXTRACT (#Act Bool.true));"
	compile_text("witness-dependent", boolean + "main:=\\b:Bool=>(#Act b) @(l r self=>self==self)" +
		proof_branches + "main::(b:Bool)->(#Act b)==(#Act b);"
		"expected:=\\b:Bool=>b @(z=>(#Act z)==(#Act z))" + proof_branches, True)
	partial = "#F #UNSPECIFIED #empty_effects Nat"
	partial_program = nat + f"main:=\\q:#U ({partial})=>\\n:Nat=>(#Act n) @(l r self=>{partial}) "
	partial_program += "@zero=>#FORCE q @succ x y p=>*p;"
	compile_text("partial-motive", partial_program +
		f"expected:=\\q:#U ({partial})=>\\n:Nat=>n @(z=>{partial}) @zero=>#FORCE q @succ k=>*k;", True)
	compile_text("changed-result", data + "size:=\\A:@=>\\v:D A=>(#Act v) "
		"@box A B R=>Nat.zero @node A B R x y p=>Nat.succ *p @shift A B R x y p=>Nat.succ *p;"
		"main:=size Nat (D.shift Bool (D.node Bool (D.box Bool)));main::Nat;"
		"expected:=Nat.succ (Nat.succ Nat.zero);", True)
	fiber = "fiber:=\\A:@=>\\B:@=>\\R:A==B=>#EXTRACT ((#FORCE (#Act D)) A B R);"
	bind = ("\\A:@=>\\B:@=>\\R:A==B=>\\S:A==B=>\\x:D A=>\\y:D B=>"
		"\\p:(fiber A B R) x y=>\\q:(fiber A B S) x y=>")
	selected = compile_text("selected-index-and-recursive-path", data + fiber + "main:=" + bind +
		"((#Act D.node) A B R x y p)" + data_branches + ";expected:=" + bind + "p" + data_branches +
		";wrong:=" + bind + "q" + data_branches + ";", True, True)
	same_result(selected, "wrong", False)
	bad_programs = [
		nat + "Other:=@{zero:*;};main:=(#Act Nat.zero) "
		"@zero=>(\\x:Nat=>Nat.zero) Other.zero @succ x y p=>*p;",
		nat + "Other:=@{zero:*;};main:=(#Act Nat.zero) @(l r self=>Nat) "
		"@zero=>(\\x:Nat=>Nat.zero) Other.zero @succ x y p=>*p;",
		nat + "Other:=@{zero:*;};main:=(#Act Nat.zero) @(l r self=>"
		"#EXTRACT ((\\x:Nat=>Nat) Other.zero)) @zero=>Nat.zero @succ x y p=>*p;",
		partial_program + f"bad:=\\q:#U ({partial})=>#EXTRACT (main q Nat.zero);",
		nat + "Other:=@{zero:*;succ:*->*;};main:=\\n:Nat=>#Act n;main::(n:Nat)->Other.zero==Other.zero;",
		nat + "main:=\\x:Nat=>\\y:Nat=>\\p:x==y=>\\q:x==y=>p;"
		"main::(x:Nat)->(y:Nat)->(p:x==y)->(q:x==y)->Nat;",
	]
	for number, text in enumerate(bad_programs):
		source, target = work / f"bad-{number}.p", work / "protected.a"
		source.write_text(text); target.write_bytes(b"previous output\n")
		run([compiler, source, target], 1); assert target.read_bytes() == b"previous output\n"

	def advance(source, target, fuel, validation=1000000):
		r = run([solver, source, "main", target, validation, fuel])
		m = re.search(rb"(verified|pending|validating): validation=(\d+) work=(\d+); artifact saved\n$", r.stdout)
		assert m, r.stdout
		return m[1].decode(), int(m[3])

	whole, pending, final, inert = [work / name for name in ["whole.a", "pending.a", "final.a", "inert.a"]]
	state, total = advance(closed, whole, 3000000); assert state == "verified"
	for cut in sorted({0, 17, total // 2, total - 1}):
		assert advance(closed, pending, cut) == ("pending", cut)
		before = pending.read_bytes(); run([reader, pending, inert]); assert inert.read_bytes() == before
		assert advance(pending, final, 0, 0) == ("validating", 0) and final.read_bytes() == before
		assert advance(pending, final, total - cut)[0] == "verified"
		assert final.read_bytes() == whole.read_bytes()
	assert advance(closed, pending, total // 2)[0] == "pending"; closed.unlink()
	assert advance(pending, final, total - total // 2)[0] == "verified"
	assert final.read_bytes() == whole.read_bytes(); run([checker, final, "main"])
	print("datatype-equality-cli: canonical/stored/selected-index path elimination, witness-dependent and partial motives, nominal/phase guards and exact source-free replay passed")
