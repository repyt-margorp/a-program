#!/usr/bin/env python3
"""Check expectation/assurance meaning, provenance and fresh native admission."""

import pathlib
import re
import subprocess
import sys
import tempfile
from artifact import artifact_text


compiler, checker, reader = [pathlib.Path(arg).resolve() for arg in sys.argv[1:]]
base = "#artifact v1; e := #proof_context_empty_v1; u := #proof_universe_v1 e @; "
value = (base + "v := #proof_type_value_v1 u; "
	"d := #inferred_v1 v (#sequent_v1 #value_judgement_v1 #context_empty_v1 @ #U1); #root main d; ")
formation = base + "d := #inferred_v1 u (#sequent_v1 #value_type_judgement_v1 #context_empty_v1 @ #U1); #root main d; "

with tempfile.TemporaryDirectory(prefix="ir-rewrite-statements-") as directory:
	work = pathlib.Path(directory)

	def run(command, valid=True):
		result = subprocess.run([str(arg) for arg in command], capture_output=True)
		assert (result.returncode == 0) == valid, (command, result.returncode, result.stdout, result.stderr)
		return result

	def compile_file(source, target, valid=True, providers=()):
		target.write_bytes(b"previous artifact\n")
		arguments = [compiler]
		for provider in providers:
			arguments += ["--imports", provider]
		result = run([*arguments, source, target], valid)
		if not valid:
			assert target.read_bytes() == b"previous artifact\n"
		return result

	def statements(artifact):
		return re.findall(r"^(\w+) (::|:::) (\w+);$", artifact_text(artifact), re.MULTILINE)

	def verify(artifact, valid=True, root="main"):
		before = artifact.read_bytes()
		run([checker, artifact, root], valid)
		assert artifact.read_bytes() == before

	source, artifact = work / "source.p", work / "output.a"
	source.write_text("main := (\\A:#U1 => A) @; main :: #U1;")
	compile_file(source, artifact)
	source.unlink()
	pairs = statements(artifact)
	expectations = [(term, classifier) for term, kind, classifier in pairs if kind == "::"]
	assurances = [(term, classifier) for term, kind, classifier in pairs if kind == ":::"]
	assert len(expectations) == 1 and expectations[0] in assurances
	assert len(assurances) == len(set(assurances))
	verify(artifact)
	resaved, recompiled = work / "resaved.a", work / "recompiled.a"
	run([reader, artifact, resaved])
	assert resaved.read_bytes() == artifact.read_bytes()
	compile_file(artifact, recompiled)
	assert recompiled.read_bytes() == artifact.read_bytes(), "native rechecking changed statement provenance or duplicated assurances"
	verify(recompiled)

	# Definitions can be assured without inventing an authored expectation.
	source.write_text("main := @;")
	compile_file(source, artifact)
	assert statements(artifact) and all(kind == ":::" for _, kind, _ in statements(artifact))
	verify(artifact)

	# Statement punctuation does not confer authority or aid source synthesis.
	for text in ["main := @; main ::: #U1;", "main := @; main :::: #U1;", "main := @; main :: @;", "main := (\\A:@ => A) @; main :: #U1;"]:
		source.write_text(text)
		compile_file(source, artifact, False)

	for name, text, valid in [
		("honest-value", value + "d ::: #U1;", True),
		("honest-formation", formation + "d ::: #U1;", True),
		("formation-expectation", formation + "d :: #U1;", False),
		("wrong-assurance", value + "d ::: @;", False),
		("wrong-expectation", value + "d :: @;", False),
		("changed-kind", value + "d :: #U1; d ::: @;", False),
		("raw-assurance", "#artifact v1; #root main @; @ ::: #U1;", False),
		("raw-expectation", "#artifact v1; #root main @; @ :: #U1;", False),
		("forged-proof", value.replace("#inferred_v1 v", "#inferred_v1 (#sequent_v1 #value_judgement_v1 #context_empty_v1 @ #U1)") + "d ::: #U1;", False),
		("wrong-context", value.replace("#value_judgement_v1 #context_empty_v1", "#value_judgement_v1 @") + "d ::: #U1;", False),
		("wrong-subject", value.replace("#context_empty_v1 @ #U1", "#context_empty_v1 #U1 #U1") + "d ::: #U1;", False),
		("forged-normal", "#artifact v1; d := #normal_form_v1 @; #root main d; d ::: #U1;", False),
	]:
		native = work / (name + ".a")
		native.write_text(text)
		verify(native, valid)
		# Inert I/O retains false claims too, without generating assurances.
		run([reader, native, resaved])
		assert len(statements(resaved)) == text.count(" :: ") + text.count(" ::: ")
		verify(resaved, valid)
		compile_file(native, recompiled, valid)
		if valid:
			verify(recompiled)

	# An unused provider assurance remains an admission obligation.
	provider = work / "provider.a"
	provider.write_text(value + "d ::: @;")
	source.write_text("#import main; out := main;")
	compile_file(source, artifact, False, (provider,))
	# Imported expectations must be checked as term judgements before becoming
	# dependency facts; formation is not a term merely because it can be assured.
	provider.write_text(formation + "d :: #U1;")
	compile_file(source, artifact, False, (provider,))
	# A provider's checked expectation becomes a native dependency assurance.
	provider.write_text(value + "d :: #U1; d ::: #U1;")
	compile_file(source, artifact, True, (provider,))
	assert statements(artifact) and all(kind == ":::" for _, kind, _ in statements(artifact))
	# Only the consumer's own authored assertion remains a source expectation.
	source.write_text("#import main; out := main; out :: #U1;")
	compile_file(source, artifact, True, (provider,))
	provider.unlink()
	source.unlink()
	pairs = statements(artifact)
	assert sum(kind == "::" for _, kind, _ in pairs) == 1
	for term, kind, classifier in pairs:
		if kind == "::":
			assert (term, ":::", classifier) in pairs
	verify(artifact, root="out")
	run([reader, artifact, resaved])
	assert artifact.read_bytes() == resaved.read_bytes()

print("statements: distinct ::/:::, shared evidence, native rechecking, untrusted claims, atomic failures and required assurances passed")
