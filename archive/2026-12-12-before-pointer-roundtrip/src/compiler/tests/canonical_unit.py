#!/usr/bin/env python3
"""Check typed canonical units, retained choices and source-free continuation."""

import pathlib
import re
import subprocess
import sys
import tempfile

from artifact import graph
from artifact import artifact_bytes

compiler, solver, checker, reader = [pathlib.Path(a).resolve() for a in sys.argv[1:]]
nat = "Nat:=@{zero:*;succ:*->*;};"
data = "D:=@\\A:@=>{box:(B:@)->* B;};"
fiber = "fiber:=\\A:@=>\\B:@=>\\R:A==B=>#EXTRACT ((#FORCE (#Act D)) A B R);"
required = data + fiber + "main:=\\A:@=>\\d:D A=>#Act d;main::(A:@)->(d:D A)->(fiber A A (#Act A)) d d;"

with tempfile.TemporaryDirectory(prefix="ir-canonical-unit-") as directory:
	work = pathlib.Path(directory)

	def run(args, code=0):
		r = subprocess.run(list(map(str, args)), capture_output=True, timeout=180)
		assert r.returncode == code, (args, r.returncode, r.stdout, r.stderr)
		return r

	def compile_text(name, text, providers=()):
		source, target = work / (name + ".p"), work / (name + ".a")
		source.write_text(text); args = [compiler]
		for provider in providers:
			args += ["--imports", provider]
		run([*args, source, target]); source.unlink(); run([checker, target, "main"])
		assert not any(s in artifact_bytes(target) for s in [b"#elaborate_", b"#elaboration_", b"#proof_compile_"])
		return target

	compile_text("required", required)
	nat_data = nat + "D:=@\\n:Nat=>{point:(m:Nat)->* m;};"
	nat_fiber = "fiber:=\\n:Nat=>\\m:Nat=>\\R:n==m=>#EXTRACT ((#FORCE (#Act D)) n m R);"
	compile_text("value-index", nat_data + nat_fiber + "main:=\\n:Nat=>\\d:D n=>#Act d;"
		"main::(n:Nat)->(d:D n)->(fiber n n (#Act n)) d d;")
	compile_text("closed-value-index", nat_data + nat_fiber + "d:=#EXTRACT (D.point Nat.zero);main:=#Act d;"
		"main::(fiber Nat.zero Nat.zero (#Act Nat.zero)) d d;")
	function = "main:=\\f:#U ((A:@)->A->A)=>\\A:@=>\\x:A=>"
	compile_text("neutral-function", function + "#EXTRACT ((#FORCE (#Act f)) A A (#Act A) x x (#Act x));"
		"main::(f:#U ((A:@)->A->A))->(A:@)->(x:A)->"
		"(#EXTRACT ((#FORCE f) A x))==(#EXTRACT ((#FORCE f) A x));")
	partial = nat + "main:=\\f:#U (Nat->#F #UNSPECIFIED #empty_effects Nat)=>\\x:Nat=>"
	compile_text("partial-unit", partial + "(#FORCE (#Act f)) x x (#Act x);"
		"main::(f:#U (Nat->#F #UNSPECIFIED #empty_effects Nat))->(x:Nat)->"
		"((#FORCE f) x)==((#FORCE f) x);")
	# The first index is canonical while the second correspondence stays chosen.
	two = "D:=@\\A:@=>@\\B:@=>{box:(X:@)->(Y:@)->* X Y;};"
	two += "fiber:=\\A:@=>\\B:@=>\\C:@=>\\S:B==C=>#EXTRACT ((#FORCE (#Act D)) A A (#Act A) B C S);"
	chosen = two + "main:=\\A:@=>\\B:@=>\\C:@=>\\S:B==C=>\\T:B==C=>"
	chosen += "#EXTRACT ((#Act D.box) A A (#Act A) B C S);"
	chosen += "main::(A:@)->(B:@)->(C:@)->(S:B==C)->(T:B==C)->"
	chosen += "(fiber A B C S) (#EXTRACT (D.box A B)) (#EXTRACT (D.box A C));"
	native = compile_text("chosen-second-index", chosen)
	interior = nat + "D:=@\\A:@=>@\\n:Nat=>{box:(X:@)->(m:Nat)->* X m;};"
	interior += "fiber:=\\A:@=>\\B:@=>\\R:A==B=>\\n:Nat=>#EXTRACT ((#FORCE (#Act D)) A B R n n (#Act n));"
	interior += "main:=\\A:@=>\\B:@=>\\R:A==B=>\\n:Nat=>#EXTRACT ((#Act D.box) A B R n n (#Act n));"
	interior += "main::(A:@)->(B:@)->(R:A==B)->(n:Nat)->"
	interior += "(fiber A B R n) (#EXTRACT (D.box A n)) (#EXTRACT (D.box B n));"
	compile_text("canonical-interior-index", interior)
	text, _, roots, spine, _ = graph(native); proof = spine(roots["main"])[1][0]
	raw, normal = work / "raw.a", work / "normal.a"
	raw.write_text(text + f"#root nf (#proof_reduce_v1 {proof});\n")
	run([solver, raw, "nf", normal, 1000000, 1000000]); run([checker, normal, "nf"])
	_, definitions, roots, spine, _ = graph(normal)
	term = spine(spine(roots["nf"])[1][1])[1][2]; keys = []
	for _ in range(5):
		head, args = spine(term); assert head == "#lambda"
		m = re.fullmatch(r"\\(\w+) => (\w+)", definitions[args[1]]); assert m
		keys.append(m[1]); term = m[2]
	head, args = spine(term); assert head == "#RETURN"
	head, args = spine(args[0]); assert head == "#data_value_v1" and len(args) == 3
	head, family = spine(args[0]); assert head == "#data_family_v1" and len(family) == 4
	head, recipe = spine(family[3]); assert head == "#data_relation_schemas_v1" and len(recipe) == 1
	head, original = spine(recipe[0]); assert head == "#data_family_v1" and len(original) == 4
	assert family[0] == original[0]
	cursor, triples = args[2], []
	while spine(cursor)[0] != "#data_arguments_empty_v1":
		head, args = spine(cursor); assert head == "#data_arguments_push_v1"
		triples.append(args[0]); cursor = args[1]
	assert [spine(v)[0] for v in triples[:2]] == keys[:1] * 2
	assert spine(triples[2]) == ("#Act", [triples[0]])
	assert [spine(v)[0] for v in triples[3:]] == [keys[1], keys[2], keys[3]]
	# No chosen same-endpoint witness or partial computation becomes canonical.
	bad = [
		data + fiber + "main:=\\A:@=>\\R:A==A=>\\d:D A=>#Act d;"
		"main::(A:@)->(R:A==A)->(d:D A)->(fiber A A R) d d;",
		partial + "#EXTRACT ((#FORCE (#Act f)) x x (#Act x));",
		chosen.replace("(fiber A B C S) (#EXTRACT", "(fiber A B C T) (#EXTRACT"),
	]
	for i, text in enumerate(bad):
		source, target = work / "bad.p", work / "bad.a"
		source.write_text(text); target.write_bytes(b"previous output\n")
		run([compiler, source, target], 1); assert target.read_bytes() == b"previous output\n", i

	def advance(source, target, fuel, validation=1000000):
		r = run([compiler, "--fuel", validation, fuel, source, target])
		m = re.search(rb"(compiled|pending|validating): validation=(\d+) work=(\d+); artifact saved\n$", r.stdout)
		assert m, r.stdout
		return m[1].decode(), int(m[3])

	source, whole, pending, final = [work / n for n in ["replay.p", "whole.a", "pending.a", "final.a"]]
	source.write_text(required)
	state, total = advance(source, whole, 1000000); assert state == "compiled"
	for cut in sorted({0, 17, total // 2, total - 1}):
		assert advance(source, pending, cut) == ("pending", cut)
		before = pending.read_bytes(); run([reader, pending, final]); assert final.read_bytes() == before
		assert advance(pending, final, 0, 0) == ("validating", 0) and final.read_bytes() == before
		assert advance(pending, final, total - cut)[0] == "compiled" and final.read_bytes() == whole.read_bytes()
	assert advance(source, pending, total // 2)[0] == "pending"; source.unlink()
	assert advance(pending, final, total - total // 2)[0] == "compiled" and final.read_bytes() == whole.read_bytes()
	provider = compile_text("provider", data + "main:=#Act D;")
	consumer = compile_text("consumer", "#import D;" + fiber + required[len(data + fiber):], providers=(provider,))
	provider.unlink(); run([checker, consumer, "main"])
	print("canonical-unit-cli: typed code/value indices, neutral/partial functions, selected second-index witness, rejected loop/phase changes and exact source/provider-free replay passed")
