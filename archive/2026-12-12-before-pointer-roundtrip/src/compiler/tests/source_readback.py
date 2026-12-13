#!/usr/bin/env python3
"""Check source presentation through independent compilation and admission.

This qualifies ordinary source recovery; compiled artifact-to-source transport
remains a separate gate until the structured artifact retains presentation.
"""

import pathlib
import subprocess
import sys
import tempfile
from artifact import artifact_bytes


compiler, checker, reader = [pathlib.Path(arg).resolve() for arg in sys.argv[1:]]

with tempfile.TemporaryDirectory(prefix="a-program-source-readback-") as directory:
	work = pathlib.Path(directory)

	def run(command, valid=True):
		result = subprocess.run(list(map(str, command)), capture_output=True, timeout=120)
		assert (result.returncode == 0) == valid, (command, result.returncode, result.stdout, result.stderr)
		return result

	provider_source, provider = work / "provider.p", work / "provider.a"
	provider_source.write_text("T:=@{zero:*;one:*;};")
	run([compiler, provider_source, provider])
	provider_source.unlink()
	programs = [
		("nominal", "T1:=@{zero:*;one:*;};T2:=@{zero:*;one:*;};alias:=T1;"
			"a:=T1.one;b:=T2.one;a::T1;b::T2;", "a", []),
		("shadow", "f:=\\A:@ => \\A:A => A;f::(A:@)->A->A;alias:=f;", "f", []),
		("import", "#import T;main:=T.one;main::T;", "main", ["--imports", provider]),
	]
	for name, program, root, imports in programs:
		current = work / (name + ".p")
		current.write_text(program)
		artifact = work / (name + ".a")
		run([compiler, *imports, current, artifact])
		run([checker, artifact, root])
		canonical = None
		for cycle in range(3):
			recovered = work / f"{name}-readback-{cycle}.p"
			run([reader, "--source", *imports, current, recovered])
			text = recovered.read_bytes()
			assert all(token not in artifact_bytes(text) for token in [b"#artifact", b"#binder", b"#object", b"::: "])
			if canonical is not None:
				assert text == canonical
			canonical = text
			run([compiler, *imports, recovered, artifact])
			run([checker, artifact, root])
			current.unlink()
			current = recovered
		if name == "nominal":
			current.write_bytes(artifact_bytes(current).replace(b"a :: T1", b"a :: T2"))
			artifact.write_bytes(b"previous output\n")
			run([compiler, current, artifact], valid=False)
			assert artifact.read_bytes() == b"previous output\n"
		current.unlink()

	print("source-readback: three ordinary-source cycles with native admission, nominal separation, "
		"alias/shadow scopes, native imports and wrong-family output preservation passed")
