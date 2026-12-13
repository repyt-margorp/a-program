#!/usr/bin/env python3
"""Replay indexed constructor evidence and import its checked fiber."""

import pathlib
import re
import subprocess
import sys
import tempfile
from artifact import artifact_bytes

builder, compiler, checker, reader, solver = [pathlib.Path(a).resolve() for a in sys.argv[1:]]
with tempfile.TemporaryDirectory(prefix="ir-datatype-indexed-") as directory:
	work = pathlib.Path(directory)

	def run(args, code=0):
		r = subprocess.run(list(map(str, args)), capture_output=True, timeout=60)
		assert r.returncode == code, (args, r.returncode, r.stdout, r.stderr)
		return r

	def advance(source, target, fuel):
		r = run([solver, source, "main", target, 100000, fuel])
		match = re.fullmatch(rb"(verified|pending): validation=(\d+) work=(\d+); artifact saved\n", r.stdout)
		assert match, r.stdout
		return match[1], int(match[3])

	raw, inert, whole, partial, resumed = [work / n for n in ["raw.a", "inert.a", "whole.a", "partial.a", "resumed.a"]]
	run([builder, raw]); run([reader, raw, inert]); raw.unlink()
	for name in ["main", "T", "code"]:
		run([checker, inert, name])
	state, total = advance(inert, whole, 1000000); assert state == b"verified" and total > 17
	assert advance(inert, partial, 17) == (b"pending", 17)
	inert.unlink()
	run([reader, partial, resumed]); assert partial.read_bytes() == resumed.read_bytes()
	run([checker, partial, "main"], 1)
	state, rest = advance(resumed, partial, total - 17)
	assert state == b"verified" and rest == total - 17 and partial.read_bytes() == whole.read_bytes()
	run([checker, partial, "main"])
	provider = work / "provider.a"
	run([solver, whole, "T", provider, 100000, 1000000])
	run([solver, provider, "code", whole, 100000, 1000000])
	consumer, native = work / "consumer.p", work / "consumer.a"
	consumer.write_text("#import T; main := \\x:T => x; main :: T -> T;")
	run([compiler, "--imports", whole, consumer, native]); provider.unlink(); whole.unlink(); consumer.unlink()
	run([checker, native, "main"])
	print("datatype-indexed-cli: native indexed fibers/constructors, inert I/O, exact source-free split replay and checked fiber import passed")
