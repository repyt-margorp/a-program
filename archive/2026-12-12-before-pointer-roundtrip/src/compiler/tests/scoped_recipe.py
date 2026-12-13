#!/usr/bin/env python3
"""Check native scoped recipes, exact continuation and selected-proof guards."""

import pathlib
import re
import subprocess
import sys
import tempfile

from artifact import graph, descriptor_fields
from artifact import artifact_text
from artifact import artifact_bytes

provider, solver, checker, reader = [pathlib.Path(a).resolve() for a in sys.argv[1:]]

with tempfile.TemporaryDirectory(prefix="ir-scoped-recipe-") as directory:
	work = pathlib.Path(directory)

	def run(args, code=0):
		r = subprocess.run(list(map(str, args)), capture_output=True, timeout=180)
		assert r.returncode == code, (args, r.returncode, r.stdout, r.stderr)
		return r

	initial, whole, pending, final = [work / name for name in ["initial.a", "whole.a", "pending.a", "final.a"]]
	run([reader, provider, initial]); assert artifact_text(initial) == artifact_text(provider)
	run([reader, initial, final]); assert final.read_bytes() == initial.read_bytes()
	for label in ["Recipe", "Relation", "Canonical", "Extended"]:
		run([checker, initial, label])

	def advance(input_, output, fuel, label="Recipe"):
		r = run([solver, input_, label, output, 1000000, fuel])
		m = re.search(rb"(verified|pending|validating): validation=(\d+) work=(\d+); artifact saved\n$", r.stdout)
		assert m, r.stdout
		return m[1], int(m[3])

	state, total = advance(initial, whole, 1000000)
	assert state == b"verified"
	for cut in sorted({0, 17, total - 1}):
		assert advance(initial, pending, cut) == (b"pending", cut)
		assert advance(pending, final, total - cut)[0] == b"verified"
		assert final.read_bytes() == whole.read_bytes()
	initial.unlink()
	assert advance(pending, final, total)[0] == b"verified"
	assert final.read_bytes() == whole.read_bytes()
	run([checker, final, "Recipe"])
	assert advance(provider, whole, 1000000, "Relation")[0] == b"verified"
	text, _, roots, spine, _ = graph(whole)
	descriptor = descriptor_fields(spine, roots["Relation"])
	head, sequent = spine(descriptor[1]); assert head == "#sequent_v1"
	kind, context, subject, classifier = sequent
	head, code = spine(subject); assert head == "#data_code_v1"
	head, family = spine(code[0]); assert head == "#data_family_v1"
	head, recipe = spine(family[3]); assert head == "#data_scoped_relation_schemas_v1"
	head, template = spine(recipe[0]); assert head == "#act_scope"
	head, boundary = spine(template[0]); assert head == "#boundary"
	head, gamma = spine(context); assert head == "#context_extend_v1"
	wrong_witness = gamma[2]
	assert wrong_witness != boundary[3]
	wrong_boundary = f"(#boundary {' '.join(boundary[:3])} {wrong_witness})"
	wrong_recipe = f"(#data_scoped_relation_schemas_v1 (#act_scope {wrong_boundary} {template[1]}))"
	wrong_family = f"(#data_family_v1 {' '.join(family[:3])} {wrong_recipe})"
	wrong_code = f"(#data_code_v1 {wrong_family} {code[1]})"
	forged = work / "forged.a"
	forged.write_text(text + f"#root forged (#proof_claim_v1 {descriptor[0]} {kind} {context} {wrong_code} {classifier});\n")
	run([checker, forged, "forged"], 1)
	print("scoped-recipe-cli: independent open-context recipes, canonical specialization, rejected selected-recipe forgery and exact source-free native replay passed")
