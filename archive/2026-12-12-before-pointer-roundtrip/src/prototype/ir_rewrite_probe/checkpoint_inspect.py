#!/usr/bin/env python3
"""Locate a pending compiler statement; exported prefixes remain untrusted."""

import argparse
import json
import pathlib
import re
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2] / "compiler" / "tests"))
from artifact import graph, compilation_state

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("artifact", type=pathlib.Path)
parser.add_argument("--prefix", type=pathlib.Path)
parser.add_argument("--probe", type=pathlib.Path)
args = parser.parse_args()
parsed = graph(args.artifact)
text, definitions, roots, spine, _ = parsed
record = compilation_state(args.artifact, parsed)
assert record, "No pending compiler statement"
admitted = record.pop("admitted_rows")
if args.prefix or args.probe:
	body = "\n".join(line for line in text.splitlines()
		if not line.startswith("#root ") and not re.search(r"\s:::{0,1}\s", line)) + "\n"
if args.probe:
	args.probe.write_text(body + f"#root probe {record['pending_work']};\n")
	record["untrusted_probe"] = str(args.probe)
if args.prefix:
	output = body
	for row in reversed(admitted):
		kind, name = spine(row[0])[0], spine(row[1])[0]
		if kind == "#u64_0":
			assert name.startswith("#compile_label_v1_")
			output += f"#root {name[len('#compile_label_v1_'):]} {row[2]};\n"
		if kind == "#u64_1":
			output += f"{row[2]} :: {row[3]};\n"
		output += f"{row[2]} ::: {row[3]};\n"
	args.prefix.write_text(output)
	record["untrusted_prefix"] = str(args.prefix)
print(json.dumps(record, indent=2))
