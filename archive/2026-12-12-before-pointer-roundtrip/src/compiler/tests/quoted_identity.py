#!/usr/bin/env python3
"""Check general quoted observations and selected indexed constructor paths."""

import pathlib
import re
import subprocess
import sys
import tempfile

from artifact import graph, statements
from artifact import artifact_bytes

builder, compiler, solver, checker, reader = [pathlib.Path(a).resolve() for a in sys.argv[1:]]
nat = "Nat:=@{zero:*;succ:*->*;};"
data = nat + "D:=@\\A:@=>{box:(B:@)->* B;node:(B:@)->* B->* B;shift:(B:@)->* B->* Nat;};"
fiber = "fiber:=\\A:@=>\\B:@=>\\R:A==B=>#EXTRACT ((#FORCE (#Act D)) A B R);"
bind = "\\A:@=>\\B:@=>\\R:A==B=>\\S:A==B=>\\d:D A=>\\e:D B=>\\p:(fiber A B R) d e=>"
typed = "(A:@)->(B:@)->(R:A==B)->(S:A==B)->(d:D A)->(e:D B)->(p:(fiber A B R) d e)->"
congruence = data + fiber + "main:=" + bind + "#EXTRACT ((#Act D.node) A B R d e p);"
congruence += "main::" + typed + "(fiber A B R) (#EXTRACT (D.node A d)) (#EXTRACT (D.node B e));"

with tempfile.TemporaryDirectory(prefix="ir-quoted-identity-") as directory:
	work = pathlib.Path(directory)

	def run(args, code=0):
		r = subprocess.run(list(map(str, args)), capture_output=True, timeout=180)
		assert r.returncode == code, (args, r.returncode, r.stdout, r.stderr)
		return r

	def compile_text(name, text, providers=()):
		source, native = work / (name + ".p"), work / (name + ".a")
		source.write_text(text); args = [compiler]
		for provider in providers:
			args += ["--imports", provider]
		run([*args, source, native]); source.unlink(); run([checker, native, "main"])
		assert not any(marker in artifact_bytes(native) for marker in [b"#elaborate_", b"#elaboration_", b"#proof_compile_"])
		return native

	def advance(source, label, target, fuel, validation=1000000):
		r = run([solver, source, label, target, validation, fuel])
		m = re.search(rb"(verified|pending|validating): validation=(\d+) work=(\d+); artifact saved\n$", r.stdout)
		assert m, r.stdout
		return m[1].decode(), int(m[3])

	raw, inert, whole, pending, final = [work / name for name in ["raw.a", "inert.a", "whole.a", "pending.a", "final.a"]]
	run([builder, raw]); run([reader, raw, inert]); raw.unlink()
	for label in ["main", "pi_reflexivity", "partial_observed", "partial_reflexivity", "pi_step", "partial_step", "value_step"]:
		run([checker, inert, label])
	state, total = advance(inert, "pi_step", whole, 1000000); assert state == "verified"
	assert advance(inert, "pi_step", pending, 17) == ("pending", 17); inert.unlink()
	run([reader, pending, final]); assert pending.read_bytes() == final.read_bytes()
	assert advance(pending, "pi_step", final, 0, 0) == ("validating", 0) and final.read_bytes() == pending.read_bytes()
	assert advance(pending, "pi_step", final, total - 17) == ("verified", total - 17) and final.read_bytes() == whole.read_bytes()
	run([checker, final, "pi_step"])
	compile_text("code-observation", data + "main:=#FORCE (#Act D);")
	compile_text("fiber-action", data + "main:=#EXTRACT ((#FORCE (#Act D)) Nat Nat (#Act Nat));"
		"main::(#EXTRACT (D Nat))==(#EXTRACT (D Nat));")
	compile_text("neutral-function", "main:=\\f:#U ((A:@)->A->A)=>#FORCE (#Act f);")
	compile_text("partial-observation", "main:=\\q:#U (#F #UNSPECIFIED #empty_effects @)=>#FORCE (#Act q);")
	compile_text("partial-reflexivity", "main:=\\q:#U (#F #UNSPECIFIED #empty_effects @)=>#Act (#FORCE q);")
	compile_text("constructor", data + "main:=#Act D.node;main::D.node==D.node;")
	native = compile_text("congruence", congruence)
	compile_text("changed-result-index", data + fiber + "main:=" + bind + "#EXTRACT ((#Act D.shift) A B R d e p);"
		"main::" + typed + "(#EXTRACT (D.shift A d))==(#EXTRACT (D.shift B e));")
	# Normalize the checked function and inspect the selected index/field triples.
	text, _, roots, spine, _ = graph(native); proof = spine(roots["main"])[1][0]
	raw.write_text(text + f"#root nf (#proof_reduce_v1 {proof});\n")
	run([solver, raw, "nf", final, 1000000, 1000000]); run([checker, final, "nf"])
	_, definitions, roots, spine, _ = graph(final); term = spine(spine(roots["nf"])[1][1])[1][2]; keys = []
	for _ in range(7):
		head, args = spine(term); assert head == "#lambda" and len(args) == 2
		m = re.fullmatch(r"\\(\w+) => (\w+)", definitions[args[1]]); assert m
		keys.append(m[1]); term = m[2]
	head, args = spine(term); assert head == "#RETURN"
	head, args = spine(args[0]); assert head == "#data_value_v1" and len(args) == 3
	head, family = spine(args[0]); assert head == "#data_family_v1" and len(family) == 4
	head, recipe = spine(family[3]); assert head == "#data_relation_schemas_v1" and len(recipe) == 1
	head, original = spine(recipe[0]); assert head == "#data_family_v1" and len(original) == 4
	assert family[0] == original[0]
	cursor, values = args[2], []
	while spine(cursor)[0] != "#data_arguments_empty_v1":
		head, args = spine(cursor); assert head == "#data_arguments_push_v1"
		values.append(spine(args[0])[0]); cursor = args[1]
	assert values == [keys[i] for i in [0, 1, 2, 4, 5, 6]], values
	# Canonical unary action of a closed indexed value must remain typed at its
	# homogeneous identity; it is distinct from the selected fiber congruence.
	diagonal = compile_text("canonical-value", data + "v:=#EXTRACT (D.box Nat);main:=#Act v;main::v==v;")
	text, _, roots, spine, _ = graph(diagonal); proof = spine(roots["main"])[1][0]
	raw.write_text(text + f"#root nf (#proof_reduce_v1 {proof});\n")
	run([solver, raw, "nf", final, 1000000, 1000000]); run([checker, final, "nf"])
	bad_programs = [
		"main:=\\q:#U (#F #UNSPECIFIED #empty_effects @)=>#EXTRACT (#FORCE (#Act q));",
		"main:=\\q:#U (#F #UNSPECIFIED #empty_effects @)=>#EXTRACT (#Act (#FORCE q));",
		data + "main:=#Act D;main::@;",
		congruence.replace("p:(fiber A B R) d e", "p:(fiber A B S) d e"),
		congruence.replace("(fiber A B R) (#EXTRACT (D.node A d))", "(fiber A B S) (#EXTRACT (D.node A d))"),
		congruence.replace("D.node) A B R d e p", "D.node) A A R d e p"),
	]
	for number, text in enumerate(bad_programs):
		source, target = work / "bad.p", work / "bad.a"; source.write_text(text); target.write_bytes(b"previous output\n")
		run([compiler, source, target], 1); assert target.read_bytes() == b"previous output\n", number

	def compile_advance(source, target, fuel, validation=1000000):
		r = run([compiler, "--fuel", validation, fuel, source, target])
		m = re.search(rb"(compiled|pending|validating): validation=(\d+) work=(\d+); artifact saved\n$", r.stdout)
		assert m, r.stdout
		return m[1].decode(), int(m[3])

	source = work / "replay.p"; source.write_text(congruence)
	state, total = compile_advance(source, whole, 1000000); assert state == "compiled"
	for cut in sorted({0, 17, total // 2, total - 1}):
		assert compile_advance(source, pending, cut) == ("pending", cut)
		run([reader, pending, final]); assert final.read_bytes() == pending.read_bytes()
		assert compile_advance(pending, final, 0, 0) == ("validating", 0) and final.read_bytes() == pending.read_bytes()
		assert compile_advance(pending, final, total - cut) == ("compiled", total - cut) and final.read_bytes() == whole.read_bytes()
	assert compile_advance(source, pending, total // 2)[0] == "pending"; source.unlink()
	assert compile_advance(pending, final, total - total // 2)[0] == "compiled" and final.read_bytes() == whole.read_bytes()
	assert any(kind == "::" for kind, _, _ in statements(final)); run([checker, final, "main"])
	provider = compile_text("provider", data + fiber + "main:=D;")
	consumer = compile_text("consumer", "#import D;#import fiber;main:=" + bind + "#EXTRACT ((#Act D.node) A B R d e p);", [provider])
	provider.unlink(); run([checker, consumer, "main"])
	print("quoted-identity-cli: native Pi/partial observations and typed steps, indexed code/constructor congruence, recursive and changed-result fibers, selected R/p, canonical value phases, negative quality/choice guards and exact source-free replay/imports passed")
