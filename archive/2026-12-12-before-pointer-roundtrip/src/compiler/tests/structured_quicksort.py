#!/usr/bin/env python3
"""Exercise actual QuickSort equality through compiled artifact/source cycles."""

import argparse
import hashlib
import json
import pathlib
import subprocess
import tempfile
from artifact import artifact_bytes


parser = argparse.ArgumentParser(description=__doc__)
for name in ["compiler", "checker", "reader"]:
	parser.add_argument(name, type=lambda value: pathlib.Path(value).resolve())
parser.add_argument("--work", type=lambda value: pathlib.Path(value).resolve())
args = parser.parse_args()
fixtures = pathlib.Path(__file__).with_name("fixtures")
original = (fixtures / "acc_quicksort.p").read_bytes()
case = b"""
le:=\\x:Bool=>\\y:Bool=>x @false=>Bool.true @true=>y;
actual:=quickSort Bool (&le) ((List Bool).cons Bool.true ((List Bool).cons Bool.false ((List Bool).cons Bool.true (List Bool).nil)));
actual::List Bool;
expected:=(List Bool).cons Bool.false ((List Bool).cons Bool.true ((List Bool).cons Bool.true (List Bool).nil));
confirmation:=#Act actual;
confirmation::actual==expected;
"""

with tempfile.TemporaryDirectory(prefix="a-program-structured-quicksort-") as directory:
	work = args.work or pathlib.Path(directory)
	work.mkdir(parents=True, exist_ok=True)
	log = work / "commands.log"

	def run(command, code=0):
		result = subprocess.run(list(map(str, command)), capture_output=True, timeout=600)
		with log.open("ab") as output:
			output.write((" ".join(map(str, command)) + "\n").encode())
			output.write(result.stdout + result.stderr)
		assert result.returncode == code, (command, result.returncode, result.stdout, result.stderr)
		return result

	source, current = work / "source.p", work / "compiled.a"
	source.write_bytes(original + case)
	run([args.compiler, source, current]); source.unlink()
	run([args.checker, current, "confirmation"])
	canonical = None
	# A completed native artifact already carries checked assurances. Rechecking
	# it must preserve those exact rows even when classifier binders differ.
	rechecked = work / "native-rechecked.a"
	run([args.compiler, current, rechecked])
	assert rechecked.read_bytes() == current.read_bytes()
	run([args.checker, rechecked, "confirmation"])
	for cycle in range(3):
		run([args.reader, "--source", current, source])
		text = source.read_bytes()
		assert b"confirmation :: actual == expected" in artifact_bytes(text) and b"quickSort :=" in artifact_bytes(text)
		assert all(token not in artifact_bytes(text) for token in [b"#artifact", b"#binder", b"#object", b"::: "])
		if canonical is not None:
			assert canonical == text
		canonical = text
		following = work / f"readback-{cycle}.a"
		run([args.compiler, source, following]); source.unlink()
		run([args.checker, following, "confirmation"])
		current = following
	assert canonical
	wrong = b"\n".join(b"expected := ( List Bool ) . nil ;" if artifact_bytes(line).startswith(b"expected := ") else line
		for line in canonical.splitlines())
	assert wrong != canonical
	source.write_bytes(wrong)
	rejected = work / "wrong.a"; rejected.write_bytes(b"previous output\n")
	run([args.compiler, source, rejected], 1)
	assert rejected.read_bytes() == b"previous output\n"; source.unlink()
	record = {
		"scope": "Concrete actual QuickSort result equality and three compiled artifact/source cycles; not the general Sorted theorem",
		"original_library_sha256": hashlib.sha256(original).hexdigest(),
		"final_artifact_sha256": hashlib.sha256(current.read_bytes()).hexdigest(),
		"final_artifact_bytes": current.stat().st_size,
		"cycles": 3,
		"native_recompilation_exact": True,
		"native_confirmation": True,
		"source_deleted": True,
		"wrong_actual_result_rejected": True,
		"previous_output_preserved": True,
	}
	(work / "results.json").write_text(json.dumps(record, indent=2) + "\n")
	print("structured-quicksort: actual [true,false,true] result equality, three source-free compiled readback cycles, "
		"native admission and wrong-result output preservation passed")
