#!/usr/bin/env python3
"""Compare ordinary compilation with periodic checkpoint publication."""

from pathlib import Path
import re
import select
import subprocess
import sys
from tempfile import TemporaryDirectory


def run(*args, success=True):
	result = subprocess.run(list(map(str, args)), capture_output=True, timeout=30, text=True)
	assert (result.returncode == 0) == success, result
	return result


def steps(result, status):
	match = re.search(rf"^{status}: validation=(\d+) work=(\d+); artifact saved$", result.stdout, re.M)
	assert match, result
	return tuple(map(int, match.groups()))


ordinary, periodic, checker = [Path(path).resolve() for path in sys.argv[1:]]
with TemporaryDirectory(prefix="a-program-periodic-checkpoints-") as directory:
	work = Path(directory)
	provider_source, provider = work / "provider.p", work / "provider.a"
	source, complete = work / "theorem.p", work / "ordinary.a"
	provider_source.write_text("T := @{ one : *; }; sample := T.one; sample :: T;\n")
	source.write_text("#import T; #import sample; main := sample; main :: T;\n")
	run(ordinary, provider_source, provider)

	imports = ["--imports", provider]
	fuel = 1000000
	result = run(ordinary, "--fuel", fuel, fuel, *imports, source, complete)
	fresh_validation, total = steps(result, "compiled")
	run(checker, complete, "main")
	interval = total // 3
	assert interval > 1

	first, latest = work / "first.a", work / "latest.a"
	short, output = work / "short.a", work / "periodic.a"
	save = ["--save-every", interval, latest]
	run(ordinary, "--fuel", fuel, interval, *imports, source, first)
	result = run(periodic, *save, "--fuel", fuel, interval + 1, *imports, source, short)
	assert steps(result, "pending") == (fresh_validation + 1, interval + 1)
	assert latest.read_bytes() == first.read_bytes()

	result = run(periodic, *save, "--fuel", fresh_validation, interval + 1, *imports, source, short)
	assert steps(result, "pending") == (fresh_validation, interval)
	assert short.read_bytes() == latest.read_bytes() == first.read_bytes()

	result = run(periodic, *save, "--fuel", fuel, fuel, first, output)
	validation, new_work = steps(result, "compiled")
	checkpoints = result.stderr.count("checkpoint:")
	assert checkpoints and new_work == total - interval
	assert validation == interval + fresh_validation + checkpoints
	assert output.read_bytes() == complete.read_bytes()
	run(checker, output, "main")

	resumed = work / "resumed.a"
	run(ordinary, "--fuel", fuel, fuel, latest, resumed)
	assert resumed.read_bytes() == complete.read_bytes()

	interrupted = work / "interrupted.a"
	recovery = work / "interrupted-checkpoint.a"
	command = [periodic, "--save-every", 1, recovery, "--fuel", fuel, fuel,
		*imports, source, interrupted]
	with subprocess.Popen(list(map(str, command)), stdout=subprocess.DEVNULL,
			stderr=subprocess.PIPE, text=True) as process:
		try:
			ready, _, _ = select.select([process.stderr], [], [], 30)
			assert ready and process.stderr.readline().startswith("checkpoint:")
		finally:
			process.terminate()
			assert process.wait(timeout=5) != 0
	assert recovery.is_file() and not interrupted.exists()
	run(ordinary, "--fuel", fuel, fuel, recovery, resumed)
	assert resumed.read_bytes() == complete.read_bytes()
	run(checker, resumed, "main")

	rejected = work / "missing" / "checkpoint.a"
	run(periodic, "--save-every", interval, rejected, "--fuel", fuel, fuel,
		*imports, source, output, success=False)
	assert not rejected.exists() and output.read_bytes() == complete.read_bytes()
	run(periodic, "--save-every", 0, latest, *imports, source, output, success=False)
	assert output.read_bytes() == complete.read_bytes()

print("periodic checkpoints: exact artifacts, one replay, process interruption and failed publication rollback passed")
