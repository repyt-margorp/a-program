#!/usr/bin/env python3
"""Check observed product cases through native evidence and source-free replay."""

import pathlib
import re
import subprocess
import sys
import tempfile
from artifact import artifact_bytes

compiler, checker, reader = [pathlib.Path(p).resolve() for p in sys.argv[1:]]
with tempfile.TemporaryDirectory(prefix="ir-observed-case-") as directory:
	work = pathlib.Path(directory)
	code = r"""Bool := @{ false:*; true:*; };
Pair := @{ pair:Bool->Bool->*; };
T := (m:#U (#F #TOTAL #empty_effects Bool))->Pair->Bool;
before := \m:#U (#F #TOTAL #empty_effects Bool) => \p:Pair =>
 #EXTRACT (p @pair x y => #BIND (#FORCE m) (\z:Bool => #RETURN y));
after := \m:#U (#F #TOTAL #empty_effects Bool) => \p:Pair =>
 #EXTRACT (p @pair x y => #RETURN y);
before :: T; after :: T;
witness := #Act before; witness :: before == after;
"""

	def run(command, expected=0):
		p = subprocess.run(list(map(str, command)), capture_output=True, timeout=120)
		assert p.returncode == expected, (command, p.returncode, p.stdout, p.stderr)
		return p

	source, native, pending, inert, resumed = [work / name for name in ["original.p", "native.a", "pending.a", "inert.a", "resumed.a"]]
	source.write_text(code)
	p = run([compiler, "--fuel", 1000000, 200000, source, native])
	steps = int(re.search(rb"compiled: validation=\d+ work=(\d+);", p.stdout)[1])
	run([checker, native, "witness"])
	cut = steps // 2
	run([compiler, "--fuel", 1000000, cut, source, pending]); source.unlink()
	run([compiler, "--fuel", 0, 0, pending, inert]); assert inert.read_bytes() == pending.read_bytes()
	run([compiler, "--fuel", 1000000, steps - cut, pending, resumed]); assert resumed.read_bytes() == native.read_bytes()
	run([checker, resumed, "witness"])
	run([reader, resumed, inert]); assert inert.read_bytes() == resumed.read_bytes()
	for name, text in [("wrong-output", code.replace("p @pair x y => #RETURN y", "p @pair x y => #RETURN x")),
		("partial", code.replace("#TOTAL", "#UNSPECIFIED"))]:
		source.write_text(text)
		p = run([compiler, "--fuel", 1000000, 200000, source, pending], 2)
		assert b"failed:" in p.stdout
		source.unlink()
		run([compiler, "--fuel", 1000000, 0, pending, inert], 2)
		assert inert.read_bytes() == pending.read_bytes()
	print("observation: checked scoped equality, wrong-value/grade rejection and exact source-free valid/invalid replay passed")
