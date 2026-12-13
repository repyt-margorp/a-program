#!/usr/bin/env python3
"""Check source compilation and independent native admission across processes."""

import pathlib
import subprocess
import sys
import tempfile
from artifact import artifact_text
from artifact import artifact_bytes


compiler, checker, reader, seeds = [pathlib.Path(arg).resolve() for arg in sys.argv[1:]]

with tempfile.TemporaryDirectory(prefix="ir-rewrite-source-") as directory:
	work = pathlib.Path(directory)

	def run(command, valid=True):
		result = subprocess.run([str(arg) for arg in command], capture_output=True)
		assert (result.returncode == 0) == valid, (command, result.returncode, result.stdout, result.stderr)
		return result

	def verify(artifact, valid=True, root="main"):
		before = artifact.read_bytes()
		result = run([checker, artifact, root], valid)
		assert artifact.read_bytes() == before
		if valid:
			assert b"empty context; all certificate obligations checked" in result.stdout, result.stdout
		return result

	def compile_text(text, name, valid=True, providers=(), diagnostic=None):
		source, artifact = work / (name + ".p"), work / (name + ".a")
		source.write_text(text)
		artifact.write_bytes(b"previous output\n")
		arguments = [compiler]
		for provider in providers:
			arguments += ["--imports", provider]
		result = run([*arguments, source, artifact], valid)
		if diagnostic:
			assert diagnostic in result.stderr, result.stderr
		source.unlink()
		if valid:
			assert result.stdout.startswith(b"compilation IR:"), result.stdout
		else:
			assert artifact.read_bytes() == b"previous output\n", "failed compilation replaced output"
		return artifact

	for i, filename in enumerate(["00_universe.p", "01_function.p", "02_dependent.p"]):
		artifact = compile_text(artifact_text(seeds / filename), "seed" + str(i))
		assert b"#inferred_v2" in artifact_bytes(artifact)
		assert b"#elaborate_v1" not in artifact_bytes(artifact), "source work leaked into the native result"
		verify(artifact)
		resaved = work / ("resaved" + str(i) + ".a")
		result = run([reader, artifact, resaved])
		assert result.stdout.startswith(b"unverified IR:") and artifact.read_bytes() == resaved.read_bytes()
		verify(resaved)

	verify(compile_text("import := \\A:@ => A; main := import; main :: @->@;", "import-name"))
	verify(compile_text("main := (\\A:#U1 => A) @; main :: #U1;", "application"))
	verify(compile_text("main := \\u:(#U (#F #TOTAL #empty_effects @)) => #EXTRACT (#FORCE u);", "extract"))
	family = "family := \\A:#U1 => A; "
	verify(compile_text(family + "main := \\x:(family @) => x; main :: @->@;", "computed-domain"))
	verify(compile_text(family + "id := \\A:#U1 => \\x:(family A) => x; main := id @; main :: @->@;", "computed-dependent"))
	verify(compile_text(family + "main := \\A:#U1 => \\x:(family A) => x; main :: (A:#U1)->(family A)->(family A);", "computed-annotation"))
	verify(compile_text("main := \\u:(#U (#F #TOTAL #empty_effects #U1)) => \\x:(#EXTRACT (#FORCE u)) => x;", "neutral-dependent-type"))
	hott_cases = {
		"refl": "main := #Act @; main :: @ == @;",
		"family": "R := #Act #U1; main := R @ @; main :: #U2;",
		"partial-family": "R := #Act #U1; left := R @; main := left @; main :: #U2;",
		"diagonal": "main := #trr (#Act #U1) @; main :: #U1;",
		"chosen": "main := \\A:#U1 => \\B:#U1 => \\R:(A==B) => \\x:A => #trr R x; main :: (A:#U1)->(B:#U1)->(R:(A==B))->A->B;",
		"lift": "main := \\A:#U1 => \\B:#U1 => \\R:(A==B) => \\x:A => #liftr R x; main :: (A:#U1)->(B:#U1)->(R:(A==B))->(x:A)->R x (#trr R x);",
		"computation": "main := #Act (#RETURN @); main :: (#RETURN @) == (#RETURN @);",
		"f-identity": "main := #Act (#RETURN @); main :: #F #TOTAL #empty_effects (@ == @);",
		"extract-proof": "main := #EXTRACT (#Act (#RETURN @)); main :: @ == @;",
		"confirmation": "id := \\A:#U1 => A; main := #Act @; main :: @ == (id @);",
		"computation-confirmation": "id := \\A:#U1 => A; main := #Act (id @); main :: (id @) == @;",
		"iterated": "p := #Act @; main := #Act p; main :: p == p;",
		"partial-computation-reflexivity": "main := \\u:(#U (#F #UNSPECIFIED #empty_effects #U1)) => #Act (#FORCE u);",
		"formation": "main := \\A:#U1 => \\B:#U1 => A==B; main :: (A:#U1)->(B:#U1)->#U2;",
	}
	for name, text in hott_cases.items():
		artifact = compile_text(text, "hott-" + name)
		verify(artifact)
		resaved = work / ("hott-resaved-" + name + ".a")
		run([reader, artifact, resaved])
		assert artifact.read_bytes() == resaved.read_bytes()
		assert b"#source_hott_" not in artifact_bytes(artifact) and b"#elaboration_" not in artifact_bytes(artifact) and b"#elaborate_" not in artifact_bytes(artifact)
		assert b"#equal_v1" not in artifact_bytes(artifact)
	for i, text in enumerate([
		"main := #Act @; main :: @ == #U1;",
		"main := @ == @ == @;",
		"main := (#Act @) @ @;",
		"f := \\A:#U1 => \\B:#U1 => @; main := #trr f @;",
		"main := \\A:#U1 => \\B:#U1 => \\R:(A==B) => \\x:A => #trl R x;",
		"main := \\A:#U1 => \\B:#U1 => \\R:(A==B) => \\S:(A==B) => \\x:A => #Act (#trr R x); main :: (A:#U1)->(B:#U1)->(R:(A==B))->(S:(A==B))->(x:A)->(#trr R x)==(#trr S x);",
		"main := \\u:(#U (#F #UNSPECIFIED #empty_effects #U1)) => #EXTRACT (#Act (#FORCE u));",
		"main := \\A:#U1 => \\B:#U1 => #Act A; main :: (A:#U1)->(B:#U1)->A==B;",
		"main := \\u:(#U (#F #UNSPECIFIED #empty_effects #U1)) => @ == (#FORCE u);",
	]):
		compile_text(text, "hott-invalid" + str(i), False, diagnostic=b"non-associative" if i == 1 else b"source compilation/check rejected")
	provider = compile_text("main := (#Act #U1) @;", "hott-partial-provider")
	artifact = compile_text("#import main; out := main @; out :: #U2;", "hott-partial-consumer", providers=(provider,))
	provider.unlink()
	verify(artifact, root="out")
	provider = compile_text("main := \\A:#U1 => A;", "native-function-provider")
	artifact = compile_text("#import main; out := main @; out :: #U1;", "native-function-consumer", providers=(provider,))
	provider.unlink()
	verify(artifact, root="out")
	for i, text in enumerate([
		"main := @; main :: @;",
		"main := @ @;",
		"main := (\\A:@ => A) @;",
		"main := \\x:@ => x; main :: @;",
		"main := \\u:(#U (#F #UNSPECIFIED #empty_effects @)) => #EXTRACT (#FORCE u);",
		family + "main := @; main :: family @;",
	]):
		compile_text(text, "invalid" + str(i), False)

	provider = work / "provider.p"
	provider.write_text("good := \\A:@ => A; bad := @; bad :: @;")
	compile_text("#import good; main := good;", "bad-provider", False, (provider,))
	provider.write_text("good := \\A:@ => A; good :: @->@;")
	artifact = compile_text("#import good; main := good; main :: @->@;", "good-provider", providers=(provider,))
	provider.unlink()
	assert b"#require " in artifact_bytes(artifact)
	verify(artifact)

	# A compiled provider can be reused without its source or source-adapter state.
	provider = compile_text("main := \\A:@ => A;", "native-provider")
	artifact = compile_text("#import main; alias := main;", "native-consumer", providers=(provider,))
	provider.unlink()
	verify(artifact, root="alias")

	base = "#artifact v1; e := #proof_context_empty_v1; u := #proof_universe_v1 e @;\n"
	def descriptor(classifier="#U1", subject="@", context="#context_empty_v1", proof="u"):
		return f"#inferred_v1 {proof} (#sequent_v1 #value_type_judgement_v1 {context} {subject} {classifier})"

	for name, text, valid in [
		("honest", base + "d := " + descriptor() + "; #root main d;", True),
		("wrong-type", base + "d := " + descriptor(classifier="@") + "; #root main d;", False),
		("wrong-subject", base + "d := " + descriptor(subject="#U1") + "; #root main d;", False),
		("wrong-context", base + "d := " + descriptor(context="@") + "; #root main d;", False),
		("false-sibling", base + "good := " + descriptor() + "; bad := " + descriptor(classifier="@") + "; #root main good; #require bad;", False),
		("forged-proof", base + "s := #sequent_v1 #value_type_judgement_v1 #context_empty_v1 @ #U1; d := " + descriptor(proof="s") + "; #root main d;", False),
		("bad-check", base + "v := #proof_type_value_v1 u; d := #inferred_v1 v (#sequent_v1 #value_judgement_v1 #context_empty_v1 @ #U1); #root main d; d :: @;", False),
		("good-check", base + "v := #proof_type_value_v1 u; d := #inferred_v1 v (#sequent_v1 #value_judgement_v1 #context_empty_v1 @ #U1); #root main d; d :: #U1;", True),
		("forged-normal", base + "#root main (#normal_form_v1 @);", False),
		("forged-computation", base + "s := #sequent_v1 #value_type_judgement_v1 #context_empty_v1 @ @; main := #fixed_equal_v1 s (#normal_form_v1 @) (#normal_form_v1 @); #root main main;", False),
	]:
		artifact = work / (name + ".a")
		artifact.write_text(text)
		verify(artifact, valid)

print("source-cli: existing seeds, independent checks, atomic failures, source/native providers and forged descriptor rejection passed")
