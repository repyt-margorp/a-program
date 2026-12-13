#!/usr/bin/env python3
"""Recover authored source through checked native reductions and fresh reloads."""

import pathlib
import re
import subprocess
import sys
import tempfile

compiler, solver, checker, reader, builder = [pathlib.Path(a).resolve() for a in sys.argv[1:]]

with tempfile.TemporaryDirectory(prefix="ir-source-result-") as directory:
	work = pathlib.Path(directory)

	def run(args, code=0):
		r = subprocess.run(list(map(str, args)), capture_output=True, timeout=180)
		assert r.returncode == code, (args, r.returncode, r.stdout, r.stderr)
		return r

	def compile_text(name, text, providers=()):
		source, target = work / (name + ".p"), work / (name + ".a")
		source.write_text(text)
		args = [compiler]
		for provider in providers:
			args += ["--imports", provider]
		run([*args, source, target]); source.unlink()
		return target

	def advance(input_, output, fuel=1000000):
		r = run([solver, "--reduce", "T", input_, "main", output, 1000000, fuel])
		m = re.fullmatch(rb"(reduced|pending|validating): validation=(\d+) work=(\d+); artifact saved\n", r.stdout)
		assert m, r.stdout
		return m[1], int(m[3])

	def source_of(native, destination):
		run([reader, "--source", native, destination])
		text = destination.read_bytes()
		assert all(x not in text for x in [b"#binder", b"#object", b"#artifact", b"proof_rewrite", b"rewrite_result", b":::"])
		return text

	cases = [
		"T:=#U2;main:=#EXTRACT ((\\A:#U2=>A) #U1);alias:=main;main::T;",
		"T:=(A:#U1)->A->A;main:=\\A:#U1=>\\x:A=>#EXTRACT ((\\y:A=>y) x);alias:=main;main::T;",
		"Nat:=@{zero:*;succ:*->*;};T:=Nat->Nat;main:=\\x:Nat=>#EXTRACT ((\\y:Nat=>y) x);alias:=main;main::T;",
		"T:=#U2;main:=#EXTRACT ((\\A:#U2=>A) #U1);alias:=main;main::T;_reduction0:=@;",
		"T:=#U2;main:=@;main:=#EXTRACT ((\\A:#U2=>A) #U1);alias:=main;main::T;",
	]
	for number, text in enumerate(cases):
		initial = compile_text(f"case-{number}", text)
		original, recovered, whole, pending, resumed, repacked = [work / f"{number}-{name}" for name in
			["original.p", "recovered.p", "whole.a", "pending.a", "resumed.a", "repacked.a"]]
		canonical = source_of(initial, original); original.unlink()
		state, total = advance(initial, whole); assert state == b"reduced"
		run([checker, whole, "main"]); run([checker, whole, "_reduction1" if "_reduction0:=" in text else "_reduction0"])
		assert source_of(whole, recovered) == canonical
		assert b"main :: T" in canonical and b"alias := main" in canonical
		run([reader, whole, repacked]); assert repacked.read_bytes() == whole.read_bytes()
		run([compiler, repacked, resumed]); assert source_of(resumed, recovered) == canonical
		run([compiler, recovered, repacked]); recovered.unlink(); run([checker, repacked, "main"])
		for cut in sorted({0, total // 2, total - 1}):
			assert advance(initial, pending, cut)[0] == b"pending"
			run([solver, "--reduce", "T", pending, "main", resumed, 0, 0])
			assert resumed.read_bytes() == pending.read_bytes()
			assert advance(pending, resumed, total - cut)[0] == b"reduced"
			assert resumed.read_bytes() == whole.read_bytes()
			assert source_of(resumed, recovered) == canonical
		assert advance(whole, resumed)[0] == b"reduced" and resumed.read_bytes() == whole.read_bytes()
		initial.unlink(); whole.unlink(); pending.unlink(); repacked.unlink()
		run([checker, resumed, "main"])
		assert source_of(resumed, recovered) == canonical
		recovered.unlink()

	# A provider may already carry reduction facts when its exports are imported.
	provider = compile_text("provider", "T:=#U2;main:=#EXTRACT ((\\A:#U2=>A) #U1);main::T;")
	provider_done = work / "provider-done.a"; advance(provider, provider_done); provider.unlink()
	consumer = compile_text("consumer", "#import T;#import main;#import _reduction0;"
		"copied:=main;copied::T;w:=_reduction0;", [provider_done])
	provider_done.unlink(); recovered = work / "consumer-readback.p"
	source_of(consumer, recovered); assert b"#import _reduction0" in recovered.read_bytes(); recovered.unlink()
	run([checker, consumer, "copied"]); run([checker, consumer, "w"])

	# A separate producer writes binary artifacts retaining their real source
	# metadata. Fresh consumers distinguish native truth from source origin.
	fixtures = work / "fixtures"; fixtures.mkdir()
	run([builder, "--fixtures", fixtures])
	for name, native_valid, source_valid in [
		("good", True, True),
		("unknown-root", True, False),
		("prefix-expectation", True, True),
		("false-prefix", False, False),
		("missing-record", True, False),
		("unrelated-value", True, False),
		("wrong-selector", True, False),
		("forged-record", False, False),
		("wrong-phase", True, False),
		("foreign-nominal", True, False),
	]:
		input_ = fixtures / (name + ".a"); inert = work / "fixture-copy.a"
		run([reader, input_, inert]); assert input_.read_bytes() == inert.read_bytes()
		run([checker, inert, "main"], 0 if native_valid else 1)
		recovered.write_bytes(b"previous source\n")
		r = run([reader, "--source", inert, recovered], 0 if source_valid else 1)
		if source_valid:
			assert b"main :: T" in recovered.read_bytes()
		else:
			assert recovered.read_bytes() == b"previous source\n"
			assert b"unavailable" not in r.stderr, r.stderr
			if name == "unknown-root":
				assert b"generated_unknown" in r.stderr, r.stderr
		# Native recompilation must preserve the source anchors; it cannot
		# turn an unrelated but typed edit into asserted source provenance.
		compiled = work / "fixture-compiled.a"; compiled.write_bytes(b"previous artifact\n")
		run([compiler, inert, compiled], 0 if native_valid else 1)
		if native_valid:
			recovered.write_bytes(b"previous source\n")
			run([reader, "--source", compiled, recovered], 0 if source_valid else 1)
			if not source_valid:
				assert recovered.read_bytes() == b"previous source\n"
		else:
			assert compiled.read_bytes() == b"previous artifact\n"

	print("source-result: native universe/Pi/nominal reductions, original aliases/expectations, "
		"source-deleted reload and recompilation, exact zero/half/last replay, imported facts "
		"idempotence, checked/missing/forged evidence, unrelated values, selector/phase/nominal rejection "
		"and native-recompilation provenance guards passed")
