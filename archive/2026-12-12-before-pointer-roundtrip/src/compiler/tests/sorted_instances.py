#!/usr/bin/env python3
"""Consume the universal Sorted theorem and reject changed indices/assumptions."""

import argparse
import hashlib
import json
import pathlib
import shutil
import subprocess
import tempfile
import time
from artifact import artifact_text


parser = argparse.ArgumentParser(description=__doc__)
for name in ["compiler", "checker", "provider"]:
	parser.add_argument(name, type=lambda text: pathlib.Path(text).resolve())
parser.add_argument("--work", type=lambda text: pathlib.Path(text).resolve())
parser.add_argument("--positive-checkpoint", type=lambda text: pathlib.Path(text).resolve())
args = parser.parse_args()
fixture = pathlib.Path(__file__).parent / "fixtures" / "quicksort_sorted_instances.p"

with tempfile.TemporaryDirectory(prefix="ir-sorted-instances-") as directory:
	work = args.work or pathlib.Path(directory)
	work.mkdir(parents=True, exist_ok=True)
	report = {"passed": False, "cases": {}, "fixture_sha256": hashlib.sha256(fixture.read_bytes()).hexdigest(),
		"provider_sha256": hashlib.sha256(args.provider.read_bytes()).hexdigest(),
		"positive_mode": "resume original positive request" if args.positive_checkpoint else "fresh original positive source"}

	def record():
		(work / "result.json").write_text(json.dumps(report, indent=2) + "\n")

	def run(command, expected):
		start = time.monotonic()
		result = subprocess.run(list(map(str, command)), capture_output=True)
		with (work / "commands.log").open("ab") as output:
			output.write((" ".join(map(str, command)) + "\n").encode() + result.stdout + result.stderr)
		with (work / "commands.jsonl").open("a") as output:
			output.write(json.dumps({"command": list(map(str, command)), "exit_code": result.returncode,
				"elapsed_seconds": time.monotonic() - start}) + "\n")
		allowed = expected if isinstance(expected, tuple) else (expected,)
		assert result.returncode in allowed, (command, result.returncode, result.stdout, result.stderr)
		return result

	def check(name, text, valid, checkpoint=None):
		source, provider, artifact = [work / (name + suffix) for suffix in [".p", "-provider.a", ".a"]]
		if checkpoint:
			# These checks locate the previous test input; native replay supplies
			# all proof authority and verifies the complete saved creation trace.
			assert artifact_text(source) == text
			assert hashlib.sha256(provider.read_bytes()).hexdigest() == report["provider_sha256"]
			source.unlink(); provider.unlink()
			report["positive_checkpoint_sha256"] = hashlib.sha256(checkpoint.read_bytes()).hexdigest()
			current, imports = checkpoint, []
			artifact = work / (name + "-resumed.a")
		else:
			source.write_text(text); shutil.copyfile(args.provider, provider)
			current, imports = source, ["--imports", provider]
		result = run([args.compiler, "--fuel", 100001000, 64000000, *imports, current, artifact], (0, 2))
		if b"pending:" in result.stdout or b"validating:" in result.stdout:
			report["cases"][name] = {"valid": valid, "outcome": "pending", "artifact": str(artifact)}; record()
		assert result.returncode == (0 if valid else 2), result.stdout
		assert (b"compiled:" if valid else b"failed:") in result.stdout, result.stdout
		if not checkpoint:
			source.unlink(); provider.unlink()
		if valid:
			run([args.checker, artifact, "bool_case"], 0)
		report["cases"][name] = {"valid": valid, "outcome": "verified" if valid else "rejected",
			"source_provider_copies_absent": True}
		record(); print("sorted instance", name, "verified" if valid else "rejected", flush=True)

	record()
	try:
		positive = artifact_text(fixture)
		check("bool_nat", positive, True, args.positive_checkpoint)
		prefix = positive[:positive.index("bool_case :=")]
		for name, decision, extra, values in [
			("wrong_comparator", "general_decision Bool R x y Bool.true", "", "bool_input"),
			("wrong_index", "general_decision Bool R y x (le x y)", "", "bool_input"),
			("wrong_scope", "general_decision Bool S x y (le x y)", "\\S:Bool->Bool->@ => ", "bool_input"),
			("wrong_nominal", "general_decision Bool R x y (le x y)", "", "((List Twin).cons Twin.true (List Twin).nil)"),
		]:
			declaration = "Twin := @{false:*;true:*;};\n" if name == "wrong_nominal" else ""
			body = ("bad := \\R:Bool->Bool->@ => " + extra + "\\le:Bool->Bool->Bool => "
				"\\trans:(x:Bool)->(y:Bool)->R x y->(z:Bool)->R y z->R x z => \\refl:(x:Bool)->R x x => "
				"\\decide:(x:Bool)->(y:Bool)->" + decision + " => "
				"quick_correct_existing Bool R (&le) trans refl decide " + values + ";\n")
			check(name, prefix + declaration + body, False)
		wrong = positive.replace("general_sorted Bool R (quickSort Bool (&le) bool_input)",
			"general_sorted Bool R (List Bool).nil")
		assert wrong != positive
		check("wrong_result", wrong, False)
		report["passed"] = True; record()
	except BaseException as error:
		report["error"] = str(error); record(); raise
