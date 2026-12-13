#!/usr/bin/env python3
"""Check varying-capture relations through ordinary native datatype rules."""

import pathlib
import re
import subprocess
import sys
import tempfile
from artifact import artifact_bytes
from artifact import artifact_text

provider, compiler, checker, reader = [pathlib.Path(a).resolve() for a in sys.argv[1:]]
imports = "#import Scoped;#import Original;"
closed = imports + (
	"Unit:=@{one:*;};T:=#EXTRACT (Original Unit);"
	"D:=#EXTRACT (Scoped Unit Unit (#Act Unit) (#Act Unit));"
	"x:=#EXTRACT (T.box Unit.one);main:=D.box Unit.one Unit.one (#Act Unit.one);"
	"main::#EXTRACT (D Unit.one Unit.one (#Act Unit.one) x x);")
prefix = imports + "main:=\\A:@=>\\B:@=>\\R:A==B=>\\S:A==B=>\\a:A=>\\b:B=>"
selected = prefix + "\\p:R a b=>(#EXTRACT (Scoped A B R S)).box a b p;"

with tempfile.TemporaryDirectory(prefix="ir-relation-scoped-") as directory:
	work = pathlib.Path(directory)

	def run(args, code=0):
		r = subprocess.run(list(map(str, args)), capture_output=True, timeout=180)
		assert r.returncode == code, (args, r.returncode, r.stdout, r.stderr)
		return r

	local = work / "provider.a"
	run([reader, provider, local])
	assert artifact_text(local) == artifact_text(provider)
	inert = work / "inert.a"
	run([reader, local, inert]); assert inert.read_bytes() == local.read_bytes()
	assert not any(marker in artifact_bytes(local) for marker in [b"#elaboration_", b"#elaborate_"])
	for label in ["Scoped", "Original"]:
		run([checker, local, label])
	for name, text, valid in [
		("closed", closed, True),
		("no-implicit-equality", closed + "main::x==x;", False),
		("selected", selected, True),
		("wrong-selected-field", prefix + "\\q:S a b=>(#EXTRACT (Scoped A B R S)).box a b q;", False),
		("wrong-right-field", prefix + "\\p:R a b=>(#EXTRACT (Scoped A B R S)).box a a p;", False),
		("foreign-seal", closed.replace("x:=#EXTRACT (T.box Unit.one);", "Foreign:=@\\i:Unit=>{box:(a:Unit)->* a;};x:=#EXTRACT (Foreign.box Unit.one);"), False),
	]:
		source, target = work / (name + ".p"), work / (name + ".a")
		source.write_text(text); target.write_bytes(b"previous output\n")
		run([compiler, "--imports", local, source, target], 0 if valid else 1)
		source.unlink()
		if valid:
			run([checker, target, "main"])
		else:
			assert target.read_bytes() == b"previous output\n"
	source, whole, pending, final = [work / name for name in ["split.p", "whole.a", "pending.a", "final.a"]]
	source.write_text(selected)

	def advance(input_, output, fuel, use_import=False):
		args = [compiler, "--fuel", 1000000, fuel]
		if use_import:
			args += ["--imports", local]
		r = run([*args, input_, output])
		m = re.search(rb"(compiled|pending|validating): validation=(\d+) work=(\d+); artifact saved\n$", r.stdout)
		assert m, r.stdout
		return m[1], int(m[3])

	state, total = advance(source, whole, 1000000, True)
	assert state == b"compiled"
	assert advance(source, pending, 17, True) == (b"pending", 17)
	source.unlink(); local.unlink()
	assert advance(pending, final, total - 17)[0] == b"compiled"
	assert final.read_bytes() == whole.read_bytes()
	run([checker, final, "main"])
	print("relation-scoped-cli: varying captures, chosen R/S, nominal/field rejection, source/provider-free native admission and exact replay passed")
