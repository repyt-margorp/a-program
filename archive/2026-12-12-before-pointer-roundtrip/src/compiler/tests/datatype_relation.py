#!/usr/bin/env python3
"""Consume checked relational recipes and preserve ordinary nominal relations."""

import pathlib
import re
import subprocess
import sys
import tempfile

from artifact import graph
from artifact import artifact_text
from artifact import artifact_bytes

builder, compiler, solver, checker, reader = [pathlib.Path(a).resolve() for a in sys.argv[1:6]]
reflexivity = len(sys.argv) == 8 and sys.argv[6] == "--reflexivity"
assert len(sys.argv) == 6 or reflexivity
imports = "#import Original;#import Relation;"
unit = "Unit:=@{one:*;};"
point = "Relation.zero Unit Unit (#Act Unit) Unit.one Unit.one (#Act Unit.one)"
old_point = "#EXTRACT (Original.zero Unit Unit.one)"
node = "Relation.node Unit Unit (#Act Unit) Unit.one Unit.one (#Act Unit.one) x x p"
old_node = "#EXTRACT (Original.node Unit Unit.one x)"
closed = imports + unit + f"x:={old_point};p:=#EXTRACT ({point});y:={old_node};main:={node};"
closed += "main::#EXTRACT (Relation Unit Unit (#Act Unit) Unit.one Unit.one (#Act Unit.one) y y);"
chosen = imports + ("main:=\\A:@=>\\B:@=>\\R:A==B=>\\S:A==B=>\\a:A=>\\b:B=>\\p:R a b=>"
	"\\x:#EXTRACT (Original A a)=>\\y:#EXTRACT (Original B b)=>"
	"\\q:#EXTRACT (Relation A B R a b p x y)=>q;")

with tempfile.TemporaryDirectory(prefix="ir-datatype-relation-") as directory:
	work = pathlib.Path(directory)

	def run(args, code=0):
		r = subprocess.run(list(map(str, args)), capture_output=True, timeout=180)
		assert r.returncode == code, (args, r.returncode, r.stdout, r.stderr)
		return r

	raw, provider, whole, pending, final = [work / n for n in ["raw.a", "provider.a", "whole.a", "pending.a", "final.a"]]
	if reflexivity:
		run([reader, pathlib.Path(sys.argv[7]).resolve(), raw])
	else:
		run([builder, raw])
	run([reader, raw, provider]); assert artifact_text(raw) == artifact_text(provider); raw.unlink()
	run([reader, provider, final]); assert final.read_bytes() == provider.read_bytes()
	assert not any(s in artifact_bytes(provider) for s in [b"#elaboration_", b"#elaborate_", b"#data_relation_reflexivity_"])
	labels = ["Original", "Relation", "OrdinaryRelation", "Branch", *(["Reflexivity"] if reflexivity else [])]
	for name in labels:
		run([checker, provider, name])

	def compile_text(name, text):
		source, target = work / (name + ".p"), work / (name + ".a")
		source.write_text(text); run([compiler, "--imports", provider, source, target]); source.unlink()
		run([checker, target, "main"])
		return target

	compile_text("chosen", chosen)
	compile_text("recursive", closed)
	compile_text("canonical-equality", imports + unit + f"x:={old_point};main:={point};main::x==x;")
	if reflexivity:
		neutral = imports + "#import Reflexivity;" + (
			"main:=\\A:@=>\\a:A=>\\p:a==a=>\\q:a==a=>\\x:#EXTRACT (Original A a)=>Reflexivity A a x;"
			"main::(A:@)->(a:A)->(p:a==a)->(q:a==a)->(x:#EXTRACT (Original A a))->"
			"#EXTRACT (Relation A A (#Act A) a a (#Act a) x x);")
		compile_text("neutral-reflexivity", neutral)
		compile_text("reflexivity-equality", imports + "#import Reflexivity;" + unit +
			f"x:={old_point};main:=Reflexivity Unit Unit.one x;main::x==x;")
	# Existing induction consumes the ordinary relation and observes its recursive
	# IH. Its result is independent of the selected index/field correspondences.
	program = imports + unit + f"x:={old_point};p:=#EXTRACT ({point});q:=#EXTRACT ({node});"
	program += ("main:=q @zero A B R a b p=>Unit.one "
		"@node A B R a b p x y h=>*h;main::Unit;")
	computed = compile_text("induction", program)
	text, _, roots, spine, _ = graph(computed); proof = spine(roots["main"])[1][0]
	request = work / "reduce.a"; request.write_text(text + f"#root nf (#proof_reduce_v1 {proof});\n")
	run([solver, request, "nf", final, 1000000, 1000000]); run([checker, final, "nf"])
	_, _, roots, spine, _ = graph(final)
	_, descriptor = spine(roots["nf"]); _, sequent = spine(descriptor[1])
	head, args = spine(sequent[2]); assert head == "#RETURN" and len(args) == 1
	head, args = spine(args[0]); assert head == "#data_value_v1" and len(args) == 3
	assert spine(args[1])[0] == "#constructor_label_v1_one" and spine(args[2])[0] == "#data_arguments_empty_v1"
	if reflexivity:
		program = imports + "#import Reflexivity;" + unit + f"x:={old_point};y:={old_node};"
		program += "main:=Reflexivity Unit Unit.one y;"
		program += "main::#EXTRACT (Relation Unit Unit (#Act Unit) Unit.one Unit.one (#Act Unit.one) y y);"
		reflected = compile_text("computed-reflexivity", program)
		text, _, roots, spine, _ = graph(reflected); proof = spine(roots["main"])[1][0]
		request.write_text(text + f"#root nf (#proof_reduce_v1 {proof});\n")
		run([solver, request, "nf", final, 1000000, 1000000]); run([checker, final, "nf"])
		_, _, roots, spine, _ = graph(final)
		_, descriptor = spine(roots["nf"]); _, sequent = spine(descriptor[1])
		head, args = spine(sequent[2]); assert head == "#RETURN" and len(args) == 1
		head, args = spine(args[0]); assert head == "#Act" and len(args) == 1
		head, args = spine(args[0]); assert head == "#data_value_v1" and spine(args[1])[0] == "#constructor_label_v1_node"
		arguments = []
		cursor = args[2]
		while spine(cursor)[0] != "#data_arguments_empty_v1":
			head, fields = spine(cursor); assert head == "#data_arguments_push_v1"
			arguments.append(fields[0]); cursor = fields[1]
		assert len(arguments) == 3
		head, fields = spine(arguments[-1]); assert head == "#data_value_v1" and spine(fields[1])[0] == "#constructor_label_v1_zero"
	# Unwrapped ordinary rows grant no canonical Equality identity. Selected
	# correspondences cannot be exchanged merely because their endpoints agree.
	bad_programs = [
		chosen.replace("Relation A B R a b p x y", "Relation A B S a b p x y"),
		imports + "#import OrdinaryRelation;" + unit +
			f"x:={old_point};main:={point.replace('Relation.zero', 'OrdinaryRelation.zero')};main::x==x;",
	]
	for number, text in enumerate(bad_programs):
		source = work / f"bad-{number}.p"; source.write_text(text); final.write_bytes(b"previous output\n")
		run([compiler, "--imports", provider, source, final], 1); assert final.read_bytes() == b"previous output\n"

	def advance(source, target, fuel, validation=1000000):
		r = run([solver, source, "Reflexivity" if reflexivity else "Relation", target, validation, fuel])
		m = re.search(rb"(verified|pending|validating): validation=(\d+) work=(\d+); artifact saved\n$", r.stdout)
		assert m, r.stdout
		return m[1].decode(), int(m[3])

	state, total = advance(provider, whole, 1000000); assert state == "verified"
	for cut in sorted({0, 17, total // 2, total - 1}):
		assert advance(provider, pending, cut) == ("pending", cut)
		before = pending.read_bytes(); run([reader, pending, final]); assert final.read_bytes() == before
		assert advance(pending, final, 0, 0) == ("validating", 0) and final.read_bytes() == before
		assert advance(pending, final, total - cut)[0] == "verified" and final.read_bytes() == whole.read_bytes()
	assert advance(provider, pending, total // 2)[0] == "pending"; provider.unlink()
	assert advance(pending, final, total - total // 2)[0] == "verified" and final.read_bytes() == whole.read_bytes()
	for name in labels:
		run([checker, final, name])
	if reflexivity:
		print("relation-reflexivity-cli: native checked diagonal function, computed recursive Equality, rejected ordinary-row coercion/witness substitution, independent source/provider-free checking and exact replay passed")
	else:
		print("datatype-relation-cli: checked recipes, dependent chosen correspondences, recursive introduction/IHs, canonical Equality, rejected ordinary-row coercion/witness substitution, source/provider-free checking and exact replay passed")
