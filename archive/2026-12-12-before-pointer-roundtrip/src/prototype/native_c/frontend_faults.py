#!/usr/bin/env python3
"""Probe real frontend allocation failures without modifying its evaluator."""

import argparse
import hashlib
import json
import pathlib
import re
import subprocess

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("frontend", type=lambda s: pathlib.Path(s).resolve())
parser.add_argument("artifact", type=lambda s: pathlib.Path(s).resolve())
parser.add_argument("expected_c", type=lambda s: pathlib.Path(s).resolve())
parser.add_argument("--work", required=True, type=lambda s: pathlib.Path(s).resolve())
args = parser.parse_args()
args.work.mkdir(parents=True, exist_ok=True)
output = args.work / "output.c"
records = []
prior = b"previous output\n"
input_hash = hashlib.sha256(args.artifact.read_bytes()).hexdigest()


def probe(cut):
	output.write_bytes(prior)
	result = subprocess.run([str(args.frontend), str(cut), str(args.artifact), "sort", str(output)],
		capture_output=True, timeout=120)
	assert not any(token in result.stderr for token in [b"ERROR: AddressSanitizer", b"ERROR: LeakSanitizer", b"runtime error:"]), result.stderr
	match = re.search(rb"allocation-test: failed=(\d+) attempts=(\d+) status=(\d+)", result.stderr)
	assert match, result.stderr
	failed, attempts, status = map(int, match.groups())
	assert result.returncode == status, (cut, result.returncode, status)
	if failed:
		assert status and output.read_bytes() == prior, (cut, status)
	else:
		assert not status and output.read_bytes() == args.expected_c.read_bytes(), (cut, status)
	records.append({"cut": cut, "failed": failed, "attempts": attempts, "status": status})
	return attempts


total = probe(2**64 - 1)
cuts = sorted(set(range(min(total, 256))) | set(range(max(0, total - 128), total)) |
	{total * i // 16 for i in range(1, 16)})
for cut in cuts:
	probe(cut)
assert probe(2**64 - 1) == total
assert hashlib.sha256(args.artifact.read_bytes()).hexdigest() == input_hash
(args.work / "result.json").write_text(json.dumps({"passed": True, "total_allocations": total,
	"failure_probes": len(cuts), "scope": "first256, last128 and evenly spaced frontend cuts; not exhaustive native-engine injection",
	"input_unchanged": True, "records": records}, indent=2) + "\n")
print("native C frontend:", len(cuts), "allocation failures, exact prior-output preservation and successful retry passed", flush=True)
