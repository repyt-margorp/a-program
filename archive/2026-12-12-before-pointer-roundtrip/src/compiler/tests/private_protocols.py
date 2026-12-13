#!/usr/bin/env python3
"""Retain inert legacy control decoding while reconstructing fresh source work."""

import pathlib
import shutil
import subprocess
import sys
import tempfile

from artifact import artifact_text, statements

compiler, checker, reader = [pathlib.Path(a).resolve() for a in sys.argv[1:]]
fixtures = pathlib.Path(__file__).with_name("fixtures")

# These are untrusted native50/source52 pending inputs generated from the
# adjacent source, at work cuts 1845 and 1435. The old let/callee signatures
# differ from current ones; no saved completion or displayed claim is trusted.
with tempfile.TemporaryDirectory(prefix="ir-private-protocols-") as directory:
	work = pathlib.Path(directory)

	def run(args, code=0):
		r = subprocess.run(list(map(str, args)), capture_output=True, timeout=240)
		assert r.returncode == code, (args, r.returncode, r.stdout, r.stderr)
		return r

	source, whole = work / "source.p", work / "whole.a"
	shutil.copyfile(fixtures / "profile50_let_source.p", source)
	run([compiler, source, whole]); source.unlink()
	for name, marker in [("let", b"#elaboration_let_"), ("callee", b"#elaboration_result_callee_v1")]:
		pending, inert, output = [work / n for n in ["old.a", "inert.a", "output.a"]]
		shutil.copyfile(fixtures / f"profile50_{name}_pending.txt", pending)
		assert marker in pending.read_bytes()
		run([reader, pending, inert]); assert artifact_text(inert) == artifact_text(pending)
		run([reader, inert, output]); assert output.read_bytes() == inert.read_bytes()
		output.write_bytes(b"previous output\n")
		r = run([compiler, inert, output], 1)
		assert output.read_bytes() == b"previous output\n", (r.stdout, r.stderr)
		run([compiler, "--fresh", inert, output])
		# Legacy text lacks the source presentation of a new compilation.
		# The old task has no retained declaration origins. Compare its exact
		# native certificates/sequents, independently of optional source lineage.
		assert statements(output, native_descriptors=True) == statements(whole, native_descriptors=True)
		run([checker, output, "main"])
	print("private-protocols: inert legacy let/callee transport, stale-work output preservation, "
		"source-deleted fresh reconstruction, exact native completion and independent native checking passed")
