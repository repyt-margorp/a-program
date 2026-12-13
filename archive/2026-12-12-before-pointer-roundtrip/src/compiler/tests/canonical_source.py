#!/usr/bin/env python3
"""Check canonical source/native Act agreement without ambient action planning."""

import pathlib
import re
import subprocess
import sys
import tempfile

from artifact import graph
from artifact import artifact_bytes

compiler, solver, checker, reader = [pathlib.Path(a).resolve() for a in sys.argv[1:]]
quoted = "#U (#F #UNSPECIFIED #empty_effects #U1)"
base = f"T:=(u:{quoted})->{quoted};f:=\\u:{quoted}=>#THUNK (#FORCE u);"
program = base + "main:=#Act f;main::f==f;"

with tempfile.TemporaryDirectory(prefix="ir-canonical-source-") as directory:
	work = pathlib.Path(directory)

	def run(args, code=0):
		r = subprocess.run(list(map(str, args)), capture_output=True, timeout=120)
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

	def descriptor(native, label):
		text, _, roots, spine, _ = graph(native)
		_, fields = spine(roots[label]); _, seq = spine(fields[1])
		return text, fields[0], seq, spine

	native = compile_text("partial-function", program)
	_, _, main, spine = descriptor(native, "main"); _, _, fn, _ = descriptor(native, "f")
	assert spine(main[0])[0] == "#computation_judgement_v1" and spine(main[2]) == ("#Act", [fn[2]])
	# VALUE Act also retains the requested canonical term, with no quoted
	# substitute witness or source-directed thunk-eta conversion.
	value = compile_text("quoted-value", "u:=#THUNK (#RETURN @);main:=#Act u;main::u==u;")
	_, _, main, spine = descriptor(value, "main"); _, _, u, _ = descriptor(value, "u")
	assert spine(main[0])[0] == "#value_judgement_v1" and spine(main[2]) == ("#Act", [u[2]])
	# Observational Equality compares FORCE observations; its inhabitance does
	# not authorize a judgemental replacement of the endpoint programs.
	eta = compile_text("observational-eta", base + f"g:=\\u:{quoted}=>u;main:=#Act f;main::f==g;")
	text, pt, _, _ = descriptor(eta, "T"); _, pf, _, _ = descriptor(eta, "f"); _, pg, _, _ = descriptor(eta, "g")
	raw, normal = work / "raw.a", work / "normal.a"
	raw.write_text(text + f"#root bad (#proof_confirmation_v1 {pt} {pf} {pg});\n")
	run([checker, raw, "bad"], 1)
	observed = base + f"main:=\\u:{quoted}=>\\v:{quoted}=>\\p:u==v=>#FORCE (#EXTRACT ((#Act f) u v p));"
	observed += f"main::(u:{quoted})->(v:{quoted})->(p:u==v)->(#FORCE u)==(#FORCE v);"
	image = compile_text("selected-observation", observed)
	text, proof, _, _ = descriptor(image, "main")
	raw.write_text(text + f"#root nf (#proof_reduce_v1 {proof});\n")
	run([solver, raw, "nf", normal, 1000000, 1000000]); run([checker, normal, "nf"])
	_, definitions, _, spine, _ = graph(normal); _, _, seq, _ = descriptor(normal, "nf"); term = seq[2]; keys = []
	for _ in range(3):
		head, args = spine(term); assert head == "#lambda"
		m = re.fullmatch(r"\\(\w+) => (\w+)", definitions[args[1]]); assert m
		keys.append(m[1]); term = m[2]
	head, args = spine(term); assert head == "#FORCE" and len(args) == 1
	assert spine(args[0])[0] == keys[2]
	source, target = work / "bad.p", work / "bad.a"
	source.write_text(observed.replace("=>#FORCE (#EXTRACT ((#Act f) u v p));", "=>#EXTRACT (#FORCE (#EXTRACT ((#Act f) u v p)));").split("main::")[0])
	target.write_bytes(b"previous output\n"); run([compiler, source, target], 1); assert target.read_bytes() == b"previous output\n"

	def advance(source, target, fuel, validation=1000000):
		r = run([compiler, "--fuel", validation, fuel, source, target])
		m = re.search(rb"(compiled|pending|validating): validation=(\d+) work=(\d+); artifact saved\n$", r.stdout)
		assert m, r.stdout
		return m[1].decode(), int(m[3])

	source, whole, pending, final = [work / n for n in ["replay.p", "whole.a", "pending.a", "final.a"]]
	source.write_text(program); state, total = advance(source, whole, 1000000); assert state == "compiled"
	for cut in sorted({0, 17, total // 2, total - 1}):
		assert advance(source, pending, cut) == ("pending", cut)
		before = pending.read_bytes(); run([reader, pending, final]); assert final.read_bytes() == before
		assert advance(pending, final, 0, 0) == ("validating", 0) and final.read_bytes() == before
		assert advance(pending, final, total - cut)[0] == "compiled" and final.read_bytes() == whole.read_bytes()
	assert advance(source, pending, total // 2)[0] == "pending"; source.unlink()
	assert advance(pending, final, total - total // 2)[0] == "compiled" and final.read_bytes() == whole.read_bytes()
	provider = compile_text("provider", base + "main:=f;")
	consumer = compile_text("consumer", "#import f;main:=#Act f;main::f==f;", providers=(provider,))
	provider.unlink(); run([checker, consumer, "main"])
	print("canonical-source: exact native canonical subjects at VALUE/CF phases, partial quote function and chosen FORCE observation, observational equality without judgemental eta, rejected partial extraction and exact source/provider-free replay passed")
