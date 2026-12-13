#!/usr/bin/env python3
"""Qualify a published theorem and its ordinary source projection."""

import argparse
import hashlib
import json
from pathlib import Path
import subprocess


def digest(path):
	with path.open("rb") as stream:
		return hashlib.file_digest(stream, "sha256").hexdigest()


parser = argparse.ArgumentParser(description=__doc__)
for name in ("compiler", "checker", "reader", "source", "artifact", "work"):
	parser.add_argument(name, type=lambda value: Path(value).resolve())
parser.add_argument("--provider", type=lambda value: Path(value).resolve())
parser.add_argument("--root", default="quick_sorted")
parser.add_argument("--rebuild-save-every", type=int, metavar="STEPS")
args = parser.parse_args()
if args.rebuild_save_every is not None and args.rebuild_save_every < 1:
	parser.error("--rebuild-save-every requires a positive work interval")
args.work.mkdir(parents=True)
report_path = args.work / "result.json"
report = {
	"status": "running",
	"root": args.root,
	"inputs": {str(path): digest(path) for path in (
		args.compiler, args.checker, args.reader, args.source, args.artifact, args.provider,
	) if path is not None},
	"commands": [],
}


def save():
	temporary = report_path.with_suffix(".tmp")
	temporary.write_text(json.dumps(report, indent=2) + "\n")
	temporary.replace(report_path)


def run(label, *command):
	argv = list(map(str, command))
	log = args.work / f"{label}.log"
	with log.open("x") as output:
		with subprocess.Popen(argv, stdout=output, stderr=subprocess.STDOUT) as process:
			entry = {"label": label, "command": argv, "pid": process.pid}
			report["commands"].append(entry)
			save()
			entry["exit_code"] = process.wait()
	save()
	if entry["exit_code"]:
		raise RuntimeError(f"{label} failed. See {log}")


provider = ["--imports", args.provider] if args.provider else []
rebuild_options = []
if args.rebuild_save_every is not None:
	rebuild_options = ["--save-every", args.rebuild_save_every, args.work / "rebuild-checkpoint.a"]
expected = args.work / "original-canonical.p"
projected = args.work / "recovered.p"
rebuilt = args.work / "rebuilt.a"
reprojected = args.work / "rebuilt.p"
save()
try:
	run("native", args.checker, args.artifact, args.root)
	run("canonical-original", args.reader, "--source", *provider, args.source, expected)
	run("recover", args.reader, "--source", args.artifact, projected)
	if projected.read_bytes() != expected.read_bytes():
		raise RuntimeError("Recovered source differs from the canonical original")
	run("rebuild", args.compiler, *rebuild_options, *provider, projected, rebuilt)
	run("rebuilt-native", args.checker, rebuilt, args.root)
	run("reproject", args.reader, "--source", rebuilt, reprojected)
	if reprojected.read_bytes() != projected.read_bytes():
		raise RuntimeError("The canonical source changed after recompilation")
	if any(digest(Path(path)) != sha for path, sha in report["inputs"].items()):
		raise RuntimeError("A pinned input changed during verification")
	report.update(status="passed", recovered_sha256=digest(projected), rebuilt_sha256=digest(rebuilt))
except (OSError, RuntimeError) as error:
	report.update(status="failed", error=str(error))
	raise SystemExit(str(error))
finally:
	save()
