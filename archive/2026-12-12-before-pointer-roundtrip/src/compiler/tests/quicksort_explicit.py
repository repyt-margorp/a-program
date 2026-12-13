#!/usr/bin/env python3
"""Run the actual Acc QuickSort with explicit motives through public IR clients.

The optional library is untrusted native input, freshly checked before import.
Without it the complete annotated dependency closure is compiled from source.
Original omitted-motive inference and generic Sorted proofs have separate gates.
All thirteen cases share one source corpus and imported declaration world;
their actual results are independently normalized and compared below.
An explicit pending-corpus resume preserves that work after a harness stop;
the public compiler validates the stored prefix before advancing it.
"""

import argparse
import itertools
import pathlib
import re
import shutil
import subprocess
import tempfile

from artifact import graph
from artifact import artifact_text
from artifact import artifact_bytes

parser = argparse.ArgumentParser(description=__doc__)
for name in ["compiler", "solver", "checker", "reader"]:
	parser.add_argument(name, type=lambda s: pathlib.Path(s).resolve())
parser.add_argument("--library", type=lambda s: pathlib.Path(s).resolve())
parser.add_argument("--work", type=lambda s: pathlib.Path(s).resolve())
parser.add_argument("--resume-corpus", type=lambda s: pathlib.Path(s).resolve())
args = parser.parse_args()
if args.resume_corpus and (not args.library or not args.work):
	parser.error("--resume-corpus requires --library and --work")

with tempfile.TemporaryDirectory(prefix="ir-quicksort-") as directory:
	work = args.work or pathlib.Path(directory)
	work.mkdir(parents=True, exist_ok=True)
	log = work / "commands.log"

	def run(command, code=0):
		result = subprocess.run(list(map(str, command)), capture_output=True, timeout=600)
		with log.open("ab") as output:
			output.write((" ".join(map(str, command)) + "\n").encode())
			output.write(result.stdout + result.stderr)
		assert result.returncode == code, (command, result.returncode, result.stdout, result.stderr)
		return result

	def compile_source(source, native, imports=None, initial_work=0):
		original = source
		total = initial_work
		for chunk in range(16):
			# A fresh process replays the saved prefix. Its validation budget
			# must cover the cumulative prefix, not just this work slice.
			budget = min(1000000, 16000000 - total)
			assert budget > 0, "Compilation exceeded the recorded 16-million contraction bound"
			command = [args.compiler, "--fuel", 16001000, budget]
			if imports is not None and not chunk:
				command += ["--imports", imports]
			result = run(command + [source, native])
			match = re.search(rb"(compiled|pending|validating): validation=\d+ work=(\d+);", result.stdout)
			assert match, result.stdout
			total += int(match[2])
			print(native.name, chunk, match[1].decode(), int(match[2]), flush=True)
			if match[1] == b"compiled":
				if original != native and original.exists():
					original.unlink()
				return total
			if not chunk and original != native:
				original.unlink()
			source = native
		raise AssertionError("Compilation exceeded the recorded 16-million contraction bound")

	library = args.library
	if library is None:
		source, library = work / "library.p", work / "library.a"
		source.write_text(artifact_text(pathlib.Path(__file__).parent / "fixtures/acc_quicksort_explicit.p"))
		compile_source(source, library)
	run([args.checker, library, "quickSort"])

	def natural(value):
		term = "Nat.zero"
		for _ in range(value):
			term = f"(Nat.succ {term})"
		return term

	def list_term(type_, values):
		term = f"(List {type_}).nil"
		for value in reversed(values):
			element = ("Bool.true" if value else "Bool.false") if type_ == "Bool" else natural(value)
			term = f"((List {type_}).cons {element} {term})"
		return term

	corpus = [("Bool", values) for length in range(3) for values in itertools.product([0, 1], repeat=length)]
	corpus += [("Bool", (1, 0, 1))]
	corpus += [("Nat", values) for values in [(), (1,), (0, 1), (2, 0), (1, 0, 1)]]
	text = "".join(f"#import {name};\n" for name in
		["Bool", "Nat", "List", "quickSort", "natLessOrEqual"])
	text += "le:=\\x:Bool=>\\y:Bool=>x @false=>Bool.true @true=>y;\n"
	for index, (type_, values) in enumerate(corpus):
		comparison = "&le" if type_ == "Bool" else "&natLessOrEqual"
		text += f"actual_{index}:=quickSort {type_} {comparison} {list_term(type_, values)};\n"
		text += f"actual_{index}::List {type_};\nexpected_{index}:={list_term(type_, sorted(values))};\n"
	text += "wrong:=(List Bool).nil;\n"
	source, native = work / "corpus.p", work / "corpus.a"
	if args.resume_corpus:
		if args.resume_corpus != native:
			shutil.copyfile(args.resume_corpus, native)
		_, _, pending_roots, pending_spine, _ = graph(native)
		head, fields = pending_spine(pending_roots["compilation"])
		assert head == "#verification_request_v1" and len(fields) == 5
		count, fields = pending_spine(fields[3])
		assert re.fullmatch(r"#u64_\d+", count) and not fields
		prefix = int(count[len("#u64_"):])
		print("resuming pending corpus; prefix still requires compiler validation", prefix, flush=True)
		total = compile_source(native, native, initial_work=prefix)
	else:
		source.write_text(text)
		total = compile_source(source, native, library)
	# Check every source obligation in the combined module before selecting
	# individual evaluation closures. A displayed compiled flag grants no trust.
	run([args.checker, native, "actual_0"])
	native_text, _, roots, spine, _ = graph(native)
	for index, (type_, values) in enumerate(corpus):
		case = work / f"case-{index}"
		case.mkdir(exist_ok=True)
		false_control = type_ == "Bool" and values == (1, 0)
		if false_control:
			for cut in [0, total // 2, total - 1]:
				source.write_text(text)
				provider, pending, resumed = [case / name for name in ["provider.a", "pending.a", "resumed.a"]]
				shutil.copyfile(library, provider)
				run([args.compiler, "--fuel", 16001000, cut, "--imports", provider, source, pending])
				source.unlink(); provider.unlink()
				run([args.compiler, "--fuel", 16001000, total - cut, pending, resumed])
				assert resumed.read_bytes() == native.read_bytes(), ("compilation replay", cut)
		# Retain certificates and shared identities, then inertly serialize
		# only the selected native closure. Every result is freshly checked.
		definitions = "\n".join(line for line in native_text.splitlines()
			if not line.startswith("#root ") and not re.search(r"\s:::{0,1}\s", line)) + "\n"
		selected = {name: spine(roots[f"{name}_{index}"])[1][0] for name in ["actual", "expected"]}
		if false_control:
			selected["wrong"] = spine(roots["wrong"])[1][0]
		request, inert, left, both = [case / name for name in ["request.a", "inert.a", "left.a", "both.a"]]
		request.write_text(definitions + "".join(f"#root {name}_nf (#proof_reduce_v1 {proof});\n" for name, proof in selected.items()))
		if false_control:
			with request.open("a") as output:
				output.write(f"#root actual_head (#proof_head_v1 {selected['actual']});\n")
		run([args.reader, request, inert])
		if false_control:
			head = case / "head.a"
			run([args.solver, inert, "actual_head", head, 2000000, 2000000])
			_, _, head_roots, head_spine, _ = graph(head)
			sequent = head_spine(head_spine(head_roots["actual_head"])[1][1])[1]
			operation, payload = head_spine(sequent[2])
			assert operation == "#RETURN" and len(payload) == 1, (operation, payload)
			operation, fields = head_spine(payload[0])
			assert operation == "#data_value_v1" and len(fields) == 3
		reduction = run([args.solver, inert, "actual_nf", left, 2000000, 2000000])
		if false_control:
			steps = int(re.search(rb"verified: validation=\d+ work=(\d+);", reduction.stdout)[1])
			for cut in [0, steps // 2, steps - 1]:
				pending, resumed = case / "reduction-pending.a", case / "reduction-resumed.a"
				run([args.solver, inert, "actual_nf", pending, 2000000, cut])
				run([args.solver, pending, "actual_nf", resumed, 2000000, steps - cut])
				assert resumed.read_bytes() == left.read_bytes(), ("reduction replay", cut)
		run([args.solver, left, "expected_nf", both, 2000000, 2000000])
		if false_control:
			run([args.solver, both, "wrong_nf", both, 2000000, 2000000])
		result_text, _, result_roots, result_spine, _ = graph(both)
		proof = result_spine(result_roots["actual_nf"])[1][0]
		sequent = result_spine(result_spine(result_roots["expected_nf"])[1][1])[1]
		both.write_text(result_text + f"#root same (#proof_claim_v1 {proof} {' '.join(sequent)});\n")
		run([args.checker, both, "same"])
		print("quicksort", type_, values, "verified", flush=True)
		if false_control:
			wrong = result_spine(result_spine(result_roots["wrong_nf"])[1][1])[1]
			both.write_text(result_text + f"#root wrong (#proof_claim_v1 {proof} {' '.join(wrong)});\n")
			run([args.checker, both, "wrong"], 1)
	print("quicksort-explicit: 13 actual Boolean/Nat results, bounded Boolean corpus, duplicates, native comparisons, false result and source-free compilation passed")
