#!/usr/bin/env python3
"""Check all induction allocation failures in isolated, disjoint ranges."""

import concurrent.futures
import os
import pathlib
import re
import subprocess
import sys
from artifact import artifact_bytes

binary = pathlib.Path(sys.argv[1]).resolve()
workers = int(os.environ.get("IR_TEST_WORKERS", min(8, os.cpu_count() or 1)))
assert workers > 0


def run(arguments):
	result = subprocess.run([str(binary), *arguments], capture_output=True)
	assert result.returncode == 0, (arguments, result.returncode, result.stdout, result.stderr)
	return result.stdout


match = re.fullmatch(rb"induction-native-cases: checked; allocations=(\d+)\n", artifact_bytes(run(["--cases-only"])))
assert match
count = int(match[1]); assert count > 0
workers = min(workers, count)
ranges = [(count * i // workers, count * (i + 1) // workers) for i in range(workers)]
assert ranges[0][0] == 0 and ranges[-1][1] == count
assert all(left[1] == right[0] for left, right in zip(ranges, ranges[1:]))


def check(bounds):
	begin, end = bounds
	output = run(["--fault-range", str(begin), str(end)])
	assert output == f"induction-native-range: {begin} {end} of {count} checked\n".encode(), output
	print(output.decode(), end="", flush=True)
	return end - begin


with concurrent.futures.ThreadPoolExecutor(max_workers=workers) as executor:
	assert sum(executor.map(check, ranges)) == count
print("induction-native: shared/native dependent motives, fields/Pi/partial quality, exact coverage, "
	"nominal choices, shadowing, lazy IHs, neutral preservation and "
	f"{count} reconstruction allocation faults passed")
