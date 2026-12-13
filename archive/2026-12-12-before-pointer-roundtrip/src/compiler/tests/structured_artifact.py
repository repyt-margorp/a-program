#!/usr/bin/env python3
"""Check structured transport, ordinary source recovery and native clients.

Source presentation from completed compilation remains a separate publication
gate; packing an unverified source module is not compilation evidence.
"""

import pathlib
import re
import struct
import subprocess
import sys
import tempfile
from artifact import artifact_bytes


compiler, solver, checker, reader = [pathlib.Path(arg).resolve() for arg in sys.argv[1:]]
magic = b"APGART\x01\x00"

with tempfile.TemporaryDirectory(prefix="a-program-structured-") as directory:
	work = pathlib.Path(directory)

	def run(command, valid=True):
		result = subprocess.run(list(map(str, command)), capture_output=True, timeout=120)
		assert (result.returncode == 0) == valid, (command, result.returncode, result.stdout, result.stderr)
		return result

	source, packed, copy, recovered = [work / name for name in ["source.p", "packed.a", "copy.a", "recovered.p"]]
	program = "T1:=@{zero:*;one:*;};T2:=@{zero:*;one:*;};alias:=T1;"
	program += "a:=T1.one;b:=T2.one;a::T1;b::T2;id:=\\A:@ => \\A:A => A;"
	source.write_text(program)
	run([reader, source, packed]); source.unlink()
	assert packed.read_bytes().startswith(magic)
	run([reader, packed, copy]); assert copy.read_bytes() == packed.read_bytes()
	run([reader, "--source", copy, recovered])
	text = recovered.read_bytes()
	assert b"alias := T1" in artifact_bytes(text) and b"a :: T1" in artifact_bytes(text) and b"b :: T2" in artifact_bytes(text)
	assert all(token not in artifact_bytes(text) for token in [b"#artifact", b"#binder", b"#object", b"::: "])
	# Flat-valid spelling changes remain inert input, but cannot be published
	# as a source view of a different retained raw graph.
	label = struct.pack("<QQ", 256, 4) + b"zero"
	assert packed.read_bytes().count(label) == 2
	changed = work / "changed-presentation.a"
	changed.write_bytes(packed.read_bytes().replace(label, struct.pack("<QQ", 256, 4) + b"oops", 1))
	inert = work / "changed-inert.a"
	run([reader, changed, inert])
	recovered.write_bytes(b"previous source\n")
	run([reader, "--source", inert, recovered], valid=False)
	assert recovered.read_bytes() == b"previous source\n"
	recovered.write_bytes(text)
	native = work / "native.a"
	run([compiler, recovered, native]); recovered.unlink()
	assert native.read_bytes().startswith(magic)
	run([checker, native, "a"])
	run([checker, native, "b"])
	# Compiled results retain the original public source plus exact associations.
	for cycle in range(3):
		run([reader, "--source", native, recovered])
		assert recovered.read_bytes() == text
		run([compiler, recovered, copy])
		run([checker, copy, "a"]); run([checker, copy, "b"])
		native.write_bytes(copy.read_bytes()); recovered.unlink()
	run([compiler, native, copy]); run([reader, "--source", copy, recovered])
	assert recovered.read_bytes() == text

	# Native parse aliases are temporary labels, not retained program roots.
	source.write_text("#artifact v1;unused_transport_alias:=#elaborate_v1;"
		"e:=#proof_context_empty_v1;p:=#proof_universe_v1 e #U0;#root main p;")
	run([reader, source, copy]); source.unlink()
	assert b"unused_transport_alias" not in copy.read_bytes() and b"elaborate_v1" not in copy.read_bytes()
	run([checker, copy, "main"])

	# Compilation checkpoints retain presentation and exact native associations.
	source.write_text(program)
	whole, cut, resumed = [work / name for name in ["whole.a", "cut.a", "resumed.a"]]
	result = run([compiler, "--fuel", 1000000, 1000000, source, whole])
	match = re.search(rb"compiled: validation=\d+ work=(\d+);", result.stdout); assert match
	total = int(match[1])
	for prefix in sorted({0, total // 2, total - 1}):
		source.write_text(program)
		run([compiler, "--fuel", 1000000, prefix, source, cut]); source.unlink()
		run([compiler, "--fuel", 1000000, total - prefix, cut, resumed])
		assert resumed.read_bytes() == whole.read_bytes()
		run([reader, "--source", resumed, recovered]); assert recovered.read_bytes() == text

	# Binary dispatch cannot reserve an ordinary user identifier.
	source.write_text("APGART01:=@;APGART01::#U1;")
	run([reader, "--source", source, recovered])
	run([compiler, recovered, copy]); run([checker, copy, "APGART01"])

	provider_source, provider, consumer = [work / name for name in ["provider.p", "provider.a", "consumer.p"]]
	provider_source.write_text("T:=@{zero:*;one:*;};")
	run([compiler, provider_source, provider]); provider_source.unlink()
	consumer.write_text("#import T;main:=T.one;main::T;")
	run([reader, "--imports", provider, consumer, packed])
	run([reader, "--source", packed, recovered]); assert b"#import T" in artifact_bytes(recovered)
	run([compiler, "--imports", provider, recovered, native])
	run([reader, "--source", native, recovered]); assert b"#import T" in artifact_bytes(recovered)
	run([compiler, "--imports", provider, recovered, copy]); run([checker, copy, "main"])
	provider.unlink(); consumer.unlink(); recovered.unlink()
	run([checker, native, "main"])

	# Inert decoding does not promote descriptive claims to native truth.
	source.write_text("#artifact v1;e:=#proof_context_empty_v1;p:=#proof_universe_v1 e #U0;"
		"j:=#sequent_v1 #value_type_judgement_v1 #context_empty_v1 #U0 #U0;"
		"d:=#inferred_v1 p j;#root wrong d;d ::: #U0;")
	run([reader, source, packed]); source.unlink()
	run([checker, packed, "wrong"], valid=False)

	# Native suspension/resumption preserves the selected bundle format.
	source.write_text("#artifact v1;e:=#proof_context_empty_v1;p:=#proof_universe_v1 e #U0;#root main p;")
	run([reader, source, packed]); source.unlink()
	pending, zero, final = [work / name for name in ["pending.a", "zero.a", "final.a"]]
	result = run([solver, packed, "main", pending, 1000000, 1]); assert b"pending:" in result.stdout
	run([solver, pending, "main", zero, 0, 0]); assert zero.read_bytes() == pending.read_bytes()
	run([solver, zero, "main", final, 1000000, 1000000]); assert final.read_bytes().startswith(magic)
	run([checker, final, "main"])

	# Failed loading/publication preserves the previous destination.
	corrupt = work / "corrupt.a"; corrupt.write_bytes(final.read_bytes()[:-1])
	copy.write_bytes(b"previous output\n")
	run([reader, corrupt, copy], valid=False); assert copy.read_bytes() == b"previous output\n"
	run([reader, final, work / "missing" / "output.a"], valid=False)
	assert not list(work.glob("*.tmp*"))
	print("structured-artifact: source-free graph/source recovery, native imports and admission, "
		"three compiled readback cycles, false assurance rejection, exact source/native replay, binary/source dispatch and atomic output passed")
