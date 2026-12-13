#!/usr/bin/env python3
"""Audit preserved graph fixtures through current public source operations."""

import argparse
import datetime
import hashlib
import json
import pathlib
import re
import subprocess
import time


def digest(path):
	return hashlib.sha256(path.read_bytes()).hexdigest()


parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("compiler", type=pathlib.Path)
parser.add_argument("checker", type=pathlib.Path)
parser.add_argument("inventory", type=pathlib.Path)
parser.add_argument("pins", type=pathlib.Path)
parser.add_argument("work", type=pathlib.Path)
parser.add_argument("--fuel", type=int, default=1000000)
args = parser.parse_args()
assert args.fuel > 0
args.work.mkdir(parents=True, exist_ok=False)
pins = json.loads(args.pins.read_text())["production_sha256"]
assert all(digest(pathlib.Path(path)) == value for path, value in pins.items())
inventory = json.loads(args.inventory.read_text())
groups = {}
for row in inventory["rows"]:
	groups.setdefault(row["source"], []).append(row)
report = {
	"date": datetime.datetime.now(datetime.timezone.utc).isoformat(),
	"revision": subprocess.check_output(["git", "rev-parse", "HEAD"], text=True).strip(),
	"production_sha256": pins,
	"binary_sha256": {str(p): digest(p) for p in [args.compiler, args.checker]},
	"inventory": str(args.inventory), "inventory_sha256": digest(args.inventory),
	"scope": "Original fixture prefix plus public @f producer and #Act result equality controls. This does not execute the archived optional packet API.",
	"status": "running", "fixtures": [],
}


def save():
	(args.work / "result.json").write_text(json.dumps(report, indent=2) + "\n")


def run(command, log):
	start = time.monotonic()
	result = subprocess.run(list(map(str, command)), capture_output=True)
	log.write_bytes(result.stdout + result.stderr)
	return {"command": list(map(str, command)), "exit_code": result.returncode,
		"seconds": time.monotonic() - start, "log": str(log),
		"stdout": result.stdout.decode(), "stderr": result.stderr.decode()}


save()
for source, rows in groups.items():
	fixture = pathlib.Path(source)
	assert all(digest(fixture) == row["source_sha256"] for row in rows)
	original = fixture.read_text()
	assert "archive_audit_" not in original
	functions = list(dict.fromkeys(row["function"] for row in rows))
	text = original + "\n// Current public graph producers and result controls.\n"
	for i, function in enumerate(functions):
		text += f"archive_audit_graph_{i} := @{function};\n"
	for i, row in enumerate(rows):
		application = " ".join([row["function"], *(f"({a})" for a in row["arguments"])])
		text += f"archive_audit_result_{i} := #Act ({application});\n"
		text += f"archive_audit_result_{i} :: ({application}) == ({row['expected']});\n"
	directory = args.work / fixture.stem
	directory.mkdir()
	input_path, artifact = directory / "input.p", directory / "output.a"
	input_path.write_text(text)
	state = {"source": source, "source_sha256": digest(fixture),
		"input": str(input_path), "input_sha256": digest(input_path),
		"result_rows": len(rows), "graph_requests": functions, "status": "running"}
	report["fixtures"].append(state)
	save()
	state["compile"] = run([args.compiler, "--fuel", args.fuel * 4, args.fuel,
		input_path, artifact], directory / "compile.log")
	output = state["compile"]["stdout"]
	match = re.search(r"(compiled|pending|validating|failed|blocked): validation=(\d+) work=(\d+);", output)
	state["status"] = match[1] if match else "parse_or_operational_failure"
	if match:
		state["validation_work"], state["source_work"] = int(match[2]), int(match[3])
	if artifact.exists():
		state["artifact_sha256"], state["artifact_bytes"] = digest(artifact), artifact.stat().st_size
	if state["status"] == "compiled":
		assert state["compile"]["exit_code"] == 0
		state["native"] = run([args.checker, artifact, "archive_audit_result_0"], directory / "native.log")
		state["status"] = "native_admitted" if state["native"]["exit_code"] == 0 else "native_rejected"
	assert digest(fixture) == state["source_sha256"]
	print(fixture.stem, state["status"], state.get("source_work", "-"), flush=True)
	save()
assert all(digest(pathlib.Path(path)) == value for path, value in pins.items())
report["status"] = "complete"
report["counts"] = {status: sum(row["status"] == status for row in report["fixtures"])
	for status in sorted({row["status"] for row in report["fixtures"]})}
save()
print(json.dumps(report["counts"]), flush=True)
