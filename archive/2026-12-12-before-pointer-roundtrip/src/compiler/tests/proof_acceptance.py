#!/usr/bin/env python3
"""Compile original common/Sorted proofs with independent admission and replay.

A supplied provider is checked, but its original-source provenance is not
claimed. Pending work never counts as a successful proof acceptance.
"""

import argparse
import hashlib
import json
import pathlib
import re
import shutil
import subprocess
import tempfile
import time

from artifact import graph, compilation_state
from artifact import artifact_text
from artifact import artifact_bytes


class StageStop(Exception):
	def __init__(self, message, status):
		super().__init__(message)
		self.status = status


def positive(text):
	value = int(text)
	if not 0 < value < 2**64 - 1000:
		raise argparse.ArgumentTypeError("expected a positive bounded work budget")
	return value


def digest(path):
	return hashlib.sha256(path.read_bytes()).hexdigest()


parser = argparse.ArgumentParser(description=__doc__)
for name in ["compiler", "checker"]:
	parser.add_argument(name, type=lambda s: pathlib.Path(s).resolve())
parser.add_argument("--stage", choices=["proof_helpers", "sorted"], required=True)
parser.add_argument("--provider", type=lambda s: pathlib.Path(s).resolve())
parser.add_argument("--work", type=lambda s: pathlib.Path(s).resolve())
parser.add_argument("--slice-work", type=positive, default=8000000)
parser.add_argument("--max-work", type=positive, default=16000000)
args = parser.parse_args()
fixtures = pathlib.Path(__file__).parent / "fixtures"
expected_sorted = """(A:@)->(R:A->A->@)->(le:A->A->Bool)->
(trans:(x:A)->(y:A)->R x y->(z:A)->R y z->R x z)->
(refl:(x:A)->R x x)->
(decide:(x:A)->(y:A)->general_decision A R x y (le x y))->
(xs:List A)->general_sorted A R (quickSort A (&le) xs)"""

with tempfile.TemporaryDirectory(prefix="ir-original-proofs-") as directory:
	work = args.work or pathlib.Path(directory)
	work.mkdir(parents=True, exist_ok=True)
	report = {"stage": args.stage, "passed": False, "status": "running", "modules": {},
		"mode": "original proof source with supplied provider" if args.provider else "original-source acceptance",
		"binary_sha256": {str(p): digest(p) for p in [args.compiler, args.checker]}}
	if args.provider:
		report["provider_sha256"] = digest(args.provider)

	def record():
		(work / "result.json").write_text(json.dumps(report, indent=2) + "\n")

	def run(command, allowed=(0,)):
		start = time.monotonic()
		result = subprocess.run(list(map(str, command)), capture_output=True)
		with (work / "commands.log").open("ab") as output:
			output.write((" ".join(map(str, command)) + "\n").encode())
			output.write(result.stdout + result.stderr)
		with (work / "commands.jsonl").open("a") as output:
			output.write(json.dumps({"command": list(map(str, command)), "exit_code": result.returncode,
				"elapsed_seconds": time.monotonic() - start}) + "\n")
		assert result.returncode in allowed, (command, result.returncode, result.stdout, result.stderr)
		return result

	def compile_original(label, filename, root, provider=None):
		fixture = fixtures / filename
		text = artifact_text(fixture)
		if label == "sorted":
			claim = re.search(r"^quick_correct_existing\s*::\s*(.*?);", text, re.M | re.S)
			assert claim and re.sub(r"\s+", "", claim[1]) == re.sub(r"\s+", "", expected_sorted)
		source = work / f"{label}-original.p"
		source.write_bytes(fixture.read_bytes())
		imports = []
		private_provider = work / f"{label}-provider.a"
		if provider:
			shutil.copyfile(provider, private_provider)
			imports = ["--imports", private_provider]
		state = {"fixture": str(fixture), "source_sha256": digest(fixture), "source_work": 0, "status": "pending"}
		report["modules"][label] = state; record()
		current, chunk = source, 0
		while state["source_work"] < args.max_work:
			native = work / f"{label}-compilation-{chunk}.a"
			budget = min(args.slice_work, args.max_work - state["source_work"])
			result = run([args.compiler, "--fuel", args.max_work + 1000, budget,
				*(imports if chunk == 0 else []), current, native], allowed=(0, 2))
			match = re.search(rb"(compiled|pending|validating|failed|blocked): validation=(\d+) work=(\d+);", result.stdout)
			assert match, result.stdout
			state["source_work"] += int(match[3]); state["status"] = match[1].decode()
			state["artifact"] = str(native); state["validation_work"] = int(match[2])
			if state["status"] == "compiled":
				break
			view = compilation_state(native)
			if view:
				view.pop("admitted_rows"); state["pending"] = view
			name = (view["associated_definition"] or view["pending_statement"]["name"]) if view else "checkpoint setup or retained-provider admission"
			print(label, state["status"], state["source_work"], name, flush=True)
			record()
			if state["status"] in ["failed", "blocked"]:
				raise StageStop(f"{label}: {state['status']} at {name}", "rejected" if state["status"] == "failed" else "blocked")
			assert int(match[3]) > 0, "validation budget exhausted without useful work"
			current = native; chunk += 1
		else:
			raise StageStop(f"{label} remains pending at {state['source_work']} source contractions", "pending")
		state.pop("pending", None)
		_, _, roots, _, _ = graph(native)
		expected = set(re.findall(r"^(\w+)\s*:=", text, re.M))
		assert expected <= roots.keys(), (label, sorted(expected - roots.keys()))
		state.update(status="compiled", artifact_sha256=digest(native), required_roots=sorted(expected))
		record()
		run([args.checker, native, root])
		state.update(status="checking_instances" if label == "sorted" else "replaying", native_checked=True); record()
		if label == "sorted":
			run(["python3", pathlib.Path(__file__).with_name("sorted_instances.py"),
				args.compiler, args.checker, native, "--work", work / "instances"])
			state.update(status="replaying", instances_checked=True); record()
		# Replay the identical original source; remove the exact source/provider
		# paths used by this run before advancing its pending artifact alone.
		cut = state["source_work"] // 2
		pending, inert, resumed = [work / f"{label}-{name}.a" for name in ["pending", "inert", "resumed"]]
		run([args.compiler, "--fuel", args.max_work + 1000, cut, *imports, source, pending])
		source.unlink()
		if provider:
			private_provider.unlink()
		run([args.compiler, "--fuel", 0, 0, pending, inert])
		assert inert.read_bytes() == pending.read_bytes(), label + " zero-budget replay"
		result = run([args.compiler, "--fuel", args.max_work + 1000, state["source_work"] - cut, pending, resumed])
		assert b"compiled:" in result.stdout and resumed.read_bytes() == native.read_bytes(), label + " source-free replay"
		run([args.checker, resumed, root])
		state.update(status="verified", artifact_sha256=digest(native), required_roots=sorted(expected),
			source_free_replay=True, zero_budget_replay=True)
		record(); print(label, "original source, all native obligations and exact replay passed", flush=True)
		return native

	record()
	try:
		provider = args.provider
		if provider:
			run([args.checker, provider, "quickSort" if args.stage == "proof_helpers" else "qsr_decision_connection"])
		else:
			provider = compile_original("quicksort", "acc_quicksort.p", "quickSort")
		if args.stage == "proof_helpers" or not args.provider:
			provider = compile_original("proof_helpers", "quicksort_proof_common.p", "qsr_decision_connection", provider)
		if args.stage == "sorted":
			compile_original("sorted", "quicksort_sorted_result.p", "quick_correct_existing", provider)
		report.update(status="verified", passed=True); record()
		print(args.stage, report["mode"], "passed", flush=True)
	except StageStop as error:
		report.update(status=error.status, error=str(error)); record()
		print(error, flush=True); raise SystemExit(2)
	except BaseException as error:
		report.update(status="failed", error=str(error)); record()
		raise
