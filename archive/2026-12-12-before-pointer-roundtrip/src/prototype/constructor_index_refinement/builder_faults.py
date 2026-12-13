#!/usr/bin/env python3
"""Inject every allocation in each reached real context/hint builder call."""

import argparse
import hashlib
import json
import pathlib
import re
import subprocess

parser = argparse.ArgumentParser(description=__doc__)
for name in ["compiler", "fault", "checker", "source", "work"]:
	parser.add_argument(name, type=lambda p: pathlib.Path(p).resolve())
parser.add_argument("--phases", nargs="+", choices=["refine", "refine-code", "hint"],
	default=["refine", "refine-code", "hint"])
args = parser.parse_args()
args.work.mkdir(parents=True, exist_ok=False)
source_hash = hashlib.sha256(args.source.read_bytes()).hexdigest()
output, expected = args.work / "output.a", args.work / "expected.a"
report = {"passed": False, "records": [], "source_sha256": source_hash,
	"expected_phases": args.phases}
pattern = rb"builder-fault: phase=([a-z-]+) invocation=(\d+) failed=(\d+) attempts=(\d+) status=(-?\d+)"


def run(command):
	r = subprocess.run(list(map(str, command)), capture_output=True, timeout=240)
	assert not any(s in r.stderr for s in [b"ERROR: AddressSanitizer", b"ERROR: LeakSanitizer", b"runtime error:"]), r.stderr
	return r


r = run([args.compiler, args.source, expected])
assert r.returncode == 0, (r.stdout, r.stderr)
r = run([args.fault, "all", 0, 2**64 - 1, args.source, output])
assert r.returncode == 0 and output.read_bytes() == expected.read_bytes(), (r.stdout, r.stderr)
calls = [tuple(x.decode() for x in row) for row in re.findall(pattern, r.stderr) if int(row[3])]
assert calls and {row[0] for row in calls} == set(args.phases), calls
report["nominal_calls"] = calls
(args.work / "nominal.log").write_bytes(r.stdout + r.stderr)
for phase, ordinal, failed, count, status in calls:
	assert failed == "0"
	for cut in range(int(count)):
		previous = b"previous output\n"
		output.write_bytes(previous)
		r = run([args.fault, phase, ordinal, cut, args.source, output])
		selected = [row for row in re.findall(pattern, r.stderr)
			if row[0].decode() == phase and row[1].decode() == ordinal]
		assert selected and selected[0][2] == b"1", (phase, ordinal, cut, r.stderr)
		assert r.returncode and output.read_bytes() == previous, (phase, ordinal, cut, r.returncode, r.stderr)
		report["records"].append({"phase": phase, "invocation": int(ordinal), "cut": cut,
			"exit_code": r.returncode})
	print(phase, ordinal, count, "allocation failures preserve the previous output", flush=True)
	(args.work / "result.json").write_text(json.dumps(report, indent=2) + "\n")
r = run([args.fault, "all", 0, 2**64 - 1, args.source, output])
assert r.returncode == 0 and output.read_bytes() == expected.read_bytes(), (r.stdout, r.stderr)
assert hashlib.sha256(args.source.read_bytes()).hexdigest() == source_hash
r = run([args.checker, output, "verified"])
assert r.returncode == 0, (r.stdout, r.stderr)
report["passed"] = True
report["failures"] = len(report["records"])
report["retry_exact_bytes"] = True
report["native_stdout"] = r.stdout.decode()
(args.work / "result.json").write_text(json.dumps(report, indent=2) + "\n")
print("context/hint builder faults:", len(report["records"]), "failures and exact natively admitted retry passed", flush=True)
