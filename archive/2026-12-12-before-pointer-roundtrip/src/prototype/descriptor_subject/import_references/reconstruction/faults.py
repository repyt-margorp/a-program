#!/usr/bin/env python3
"""Inject every allocation in real source reconstruction; check atomic retry."""

import argparse
import hashlib
import json
import pathlib
import re
import subprocess

parser = argparse.ArgumentParser(description=__doc__)
for name in ["fault", "checker", "pending", "expected", "work"]:
	parser.add_argument(name, type=lambda p: pathlib.Path(p).resolve())
parser.add_argument("--root", default="observed")
args = parser.parse_args()
args.work.mkdir(parents=True, exist_ok=False)
report = {"passed": False, "phases": [], "failures": [],
	"input_sha256": {str(p): hashlib.sha256(p.read_bytes()).hexdigest()
		for p in [args.fault, args.checker, args.pending, args.expected]}}
output = args.work / "output.a"


def save():
	(args.work / "result.json").write_text(json.dumps(report, indent=2) + "\n")


def run(command):
	r = subprocess.run(list(map(str, command)), capture_output=True, timeout=180)
	assert not any(s in r.stderr for s in [b"ERROR: AddressSanitizer", b"ERROR: LeakSanitizer", b"runtime error:"]), r.stderr
	return r


for phase in ["parse", "restart"]:
	command = [args.fault, phase, 2**64 - 1, "--fresh", "--fuel", 1000000, 1000000, args.pending, output]
	r = run(command)
	assert not r.returncode and output.read_bytes() == args.expected.read_bytes(), (r.stdout, r.stderr)
	pattern = rb"rebuild-fault: phase=" + phase.encode() + rb" failed=(\d+) attempts=(\d+) result=(\d+)"
	match = re.search(pattern, r.stderr)
	assert match and match[1] == b"0" and match[3] == b"1", r.stderr
	count = int(match[2])
	assert count
	report["phases"].append(dict(name=phase, allocations=count))
	save()
	for cut in range(count):
		output.write_bytes(b"previous output\n")
		command[2] = cut
		r = run(command)
		match = re.search(pattern, r.stderr)
		assert match and match[1] == b"1" and match[3] == b"0", (phase, cut, r.returncode, r.stderr)
		assert r.returncode == 1 and output.read_bytes() == b"previous output\n", (phase, cut, r.returncode, r.stderr)
		report["failures"].append(dict(phase=phase, cut=cut, exit_code=r.returncode))
		if cut % 100 == 0:
			save()
	command[2] = 2**64 - 1
	r = run(command)
	assert not r.returncode and output.read_bytes() == args.expected.read_bytes(), (r.stdout, r.stderr)
	r = run([args.checker, output, args.root])
	assert not r.returncode, (r.stdout, r.stderr)
	report["phases"][-1]["native_stdout"] = r.stdout.decode()
	save()
	print(phase, count, "allocation cuts preserve output and exact Native-admitted retry", flush=True)

report["inputs_unchanged"] = all(hashlib.sha256(pathlib.Path(p).read_bytes()).hexdigest() == h
	for p, h in report["input_sha256"].items())
assert report["inputs_unchanged"]
report.update(passed=True, failure_count=len(report["failures"]), exact_retry=True)
save()
