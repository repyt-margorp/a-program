#!/usr/bin/env python3
"""Check authored expectation guidance without changing aliases or trust."""

import pathlib
import re
import subprocess
import sys
import tempfile

from artifact import graph
from artifact import artifact_bytes

compiler, solver, checker, reader = [pathlib.Path(a).resolve() for a in sys.argv[1:]]


def run(command, code=0):
	result = subprocess.run(list(map(str, command)), capture_output=True, timeout=240)
	assert result.returncode == code, (command, result.returncode, result.stdout, result.stderr)
	return result


def guided(path):
	_, definitions, roots, spine, _ = graph(path)
	if "compilation" not in roots:
		return False
	head, fields = spine(roots["compilation"])
	assert head == "#verification_request_v1" and len(fields) == 5
	stack, seen = [fields[4]], set()
	while stack:
		key = stack.pop()
		if key in seen:
			continue
		seen.add(key)
		head, fields = spine(key)
		if head == "#elaboration_definition_check_v1" and len(fields) == 4:
			return True
		if key in definitions:
			stack.extend(token for token in re.findall(r"\b\w+\b", definitions[key]) if token in definitions)
	return False


with tempfile.TemporaryDirectory(prefix="ir-definition-guidance-") as directory:
	work = pathlib.Path(directory)
	source, whole, pending, resumed = [work / name for name in ["input.p", "whole.a", "pending.a", "resumed.a"]]
	type_ = "(A:@)->@"
	program = f"identity:=\\A:@=>A;identity::{type_};alias:=identity;alias::{type_};"
	source.write_text(program)
	r = run([compiler, "--fuel", 1000000, 1000000, source, whole])
	total = int(re.search(rb"compiled: validation=\d+ work=(\d+);", r.stdout)[1])
	run([checker, whole, "identity"])
	text, _, roots, spine, _ = graph(whole)
	def subject(name):
		return spine(spine(roots[name])[1][1])[1][2]
	assert subject("identity") == subject("alias"), "aliases must retain the chosen subject"
	assert len(re.findall(r"^\w+ :: \w+;$", text, re.MULTILINE)) == 2
	assert any(guided(pending) for cut in [8, 16, 32, 64, 128]
		for _ in [run([compiler, "--fuel", 1000000, cut, source, pending])])
	for cut in [0, total // 2, total - 1]:
		source.write_text(program)
		run([compiler, "--fuel", 1000000, cut, source, pending]); source.unlink()
		run([reader, pending, resumed]); assert resumed.read_bytes() == pending.read_bytes()
		run([compiler, "--fuel", 1000000, total - cut, resumed, resumed])
		assert resumed.read_bytes() == whole.read_bytes(), cut
	# Neither a later wish nor a wish about an alpha-equal but distinct term
	# is associated with the intervening definition.
	for text in [f"identity:=\\A:@=>A;marker:=@;identity::{type_};",
		f"first:=\\A:@=>A;second:=\\B:@=>B;first::{type_};"]:
		source.write_text(text)
		r = run([compiler, "--fuel", 1000000, 1000000, source, whole])
		steps = int(re.search(rb"compiled: validation=\d+ work=(\d+);", r.stdout)[1])
		for cut in range(0, steps, 16):
			run([compiler, "--fuel", 1000000, cut, source, pending])
			assert not guided(pending), (text, cut)
	# A raw assurance is not an authored expectation or a typing axiom.
	for text in [f"identity:=\\A:@=>A;identity::(A:@)->(B:@)->@;",
		f"identity:=\\A:@=>A;identity::identity;",
		f"identity:=\\A:@=>A;identity:::{type_};"]:
		source.write_text(text); whole.write_bytes(b"previous output\n")
		run([compiler, source, whole], 1)
		assert whole.read_bytes() == b"previous output\n"
	# Imported facts and aliases are independently checked, never re-elaborated
	# from a new wish. The expected phase remains the original computation Pi.
	source.write_text(program); run([compiler, source, whole])
	client, imported = work / "client.p", work / "imported.a"
	client.write_text(f"#import identity;alias:=identity;alias::{type_};expected:=identity;")
	run([compiler, "--imports", whole, client, imported]); run([checker, imported, "alias"])
	_, _, roots, spine, _ = graph(imported)
	assert subject("alias") == subject("expected")
	print("definition-guidance: exact adjacent wishes, retained aliases/obligations, "
		"nonadjacent/distinct subjects, rejected wishes/assurances, imported facts and exact source-free replay passed")
