#!/usr/bin/env python3
"""Check native premise reuse, recursive relations and exact source-free replay."""

import pathlib
import re
import subprocess
import sys
import tempfile

from artifact import graph
from artifact import artifact_bytes

compiler, solver, checker, reader = [pathlib.Path(a).resolve() for a in sys.argv[1:]]
base = ("Nat:=@{zero:*;succ:*->*;};"
	"Rel:=@\\a:Nat=>@\\b:Nat=>{zero:* Nat.zero Nat.zero;"
	"succ:(a:Nat)->(b:Nat)->* a b->* (Nat.succ a) (Nat.succ b);};")
value = "main:=Rel.succ Nat.zero Nat.zero Rel.zero;main::Rel (Nat.succ Nat.zero) (Nat.succ Nat.zero);"

with tempfile.TemporaryDirectory(prefix="ir-schema-dependency-") as directory:
	work = pathlib.Path(directory)

	def run(args, code=0):
		r = subprocess.run(list(map(str, args)), capture_output=True, timeout=120)
		assert r.returncode == code, (args, r.returncode, r.stdout, r.stderr)
		return r

	def advance(source, target, fuel, validation=1000000):
		r = run([compiler, "--fuel", validation, fuel, source, target])
		m = re.search(rb"(compiled|pending|validating): validation=(\d+) work=(\d+); artifact saved\n$", r.stdout)
		assert m, r.stdout
		return m[1].decode(), int(m[3])

	source, whole, pending, final = [work / n for n in ["input.p", "whole.a", "pending.a", "final.a"]]
	source.write_text(base + value)
	state, total = advance(source, whole, 1000000); assert state == "compiled"
	run([checker, whole, "main"])
	assert b"#proof_require_v1" in artifact_bytes(whole)
	assert not any(s in artifact_bytes(whole) for s in [b"#elaboration_", b"#elaborate_", b"#proof_compile_"])
	for cut in sorted({0, 17, total // 2, total - 1}):
		assert advance(source, pending, cut) == ("pending", cut)
		before = pending.read_bytes(); run([reader, pending, final]); assert final.read_bytes() == before
		assert advance(pending, final, 0, 0) == ("validating", 0) and final.read_bytes() == before
		assert advance(pending, final, total - cut)[0] == "compiled" and final.read_bytes() == whole.read_bytes()
	assert advance(source, pending, total // 2)[0] == "pending"; source.unlink()
	assert advance(pending, final, total - total // 2)[0] == "compiled" and final.read_bytes() == whole.read_bytes()
	run([checker, final, "main"])
	# Recursive user-declared relations are an existing indexed datatype use.
	# Their formation does not identify them with canonical HOTT Equality.
	for text in [base + "main:=Rel.zero;main::Nat.zero==Nat.zero;",
		base + "main:=Rel.zero;main::Rel Nat.zero (Nat.succ Nat.zero);"]:
		source.write_text(text); final.write_bytes(b"previous output\n")
		run([compiler, source, final], 1); assert final.read_bytes() == b"previous output\n"
	provider = work / "provider.a"
	source.write_text(base + "main:=Rel;"); run([compiler, source, provider]); source.unlink()
	source.write_text("#import Nat;#import Rel;" + value)
	run([compiler, "--imports", provider, source, final]); source.unlink(); provider.unlink()
	run([checker, final, "main"])
	# An inner Match discovers its family's formation from a field in Gamma.
	# Captures retain their exact values across the two constructor scopes.
	program = ("Nat:=@{zero:*;succ:*->*;};Bool:=@{false:*;true:*;};"
		"Box:=\\A:@=>@{box:A->*;};Wrap:=\\A:@=>@{wrap:Box A->*;};"
		"use:=\\A:@=>\\w:Wrap A=>w @wrap p=>(p @box v=>(Box A).box v);"
		"use::(A:@)->Wrap A->Box A;"
		"main:=use Nat ((Wrap Nat).wrap ((Box Nat).box (Nat.succ Nat.zero)));"
		"expected:=(Box Nat).box (Nat.succ Nat.zero);")
	source.write_text(program)
	state, total = advance(source, whole, 1000000); assert state == "compiled"
	run([checker, whole, "use"])
	assert advance(source, pending, total // 2)[0] == "pending"; source.unlink()
	assert advance(pending, final, total - total // 2)[0] == "compiled"
	assert final.read_bytes() == whole.read_bytes()
	text, _, roots, spine, _ = graph(final)
	for name in ["main", "expected"]:
		text += f"#root {name}_nf (#proof_reduce_v1 {spine(roots[name])[1][0]});\n"
	request, actual = work / "request.a", work / "actual.a"
	request.write_text(text)
	run([solver, request, "main_nf", actual, 1000000, 1000000])
	run([solver, actual, "expected_nf", final, 1000000, 1000000])
	text, _, roots, spine, _ = graph(final)
	proof = spine(roots["main_nf"])[1][0]
	sequent = spine(spine(roots["expected_nf"])[1][1])[1]
	final.write_text(text + f"#root same (#proof_claim_v1 {proof} {' '.join(sequent)});\n")
	run([checker, final, "same"])
	for suffix in ["main::Box Bool;", "Other:=\\A:@=>@{box:A->*;};main::Other Nat;"]:
		source.write_text(program + suffix); final.write_bytes(b"previous output\n")
		run([compiler, source, final], 1); assert final.read_bytes() == b"previous output\n"
	print("schema-dependency-cli: recursive indexed relations, retained native evidence, "
		"nested field scopes and actual result, distinct HOTT Equality, rejected wrong "
		"endpoints/captures/declarations, source/provider-free admission and exact replay passed")
