#!/usr/bin/env python3
"""Verify compiled source round-trips through the pointer artifact CLI."""

import pathlib
import struct
import subprocess
import sys
import tempfile


binary = pathlib.Path(sys.argv[1]).resolve()
seed_test = pathlib.Path(sys.argv[2]).resolve()
tests = pathlib.Path(__file__).resolve().parent


def run(*args, code=0, source=None):
	result = subprocess.run((binary, *args), input=source, capture_output=True, timeout=180)
	assert result.returncode == code, (args, result.stdout, result.stderr)
	return result.stdout


def roundtrip(directory, source, flags=(), save="--save"):
	input_path = directory / "original.p"
	original = directory / "original.a"
	recovered = directory / "recovered.p"
	rebuilt = directory / "rebuilt.a"
	input_path.write_bytes(source)
	status = run(*flags, save, original, input_path)
	assert status.startswith(b"done steps=")
	input_path.unlink()
	recovered.write_bytes(run("--source", original))
	assert recovered.read_bytes() == source
	assert run(*flags, save, rebuilt, recovered) == status
	assert rebuilt.read_bytes() == original.read_bytes()
	assert run("--source", rebuilt) == source
	assert run("--load", "--steps", "10000000", rebuilt).startswith(b"done steps=")
	return original


with tempfile.TemporaryDirectory(prefix="pointer-source-roundtrip-") as temporary:
	work = pathlib.Path(temporary)
	sorted_dir = work / "sorted"
	sorted_dir.mkdir()
	proof = (tests / "acceptance/generic-quick-sorted.p").read_bytes()
	provider = tests / "fixtures/sorted-proof-provider.p"
	roundtrip(sorted_dir, proof, ("--steps", "10000000", "--legacy-intrinsic-dot", "--imports", provider))

	nominal_dir = work / "nominal"
	nominal_dir.mkdir()
	nominal = b"""// Distinct declarations with the same constructor names.
T1 := @{ zero : *; one : *; };
T2 := @{ zero : *; one : *; };
Alias := T1;
left := Alias.one;
right := T2.one;
left :: T1;
right :: T2;
"""
	image = roundtrip(nominal_dir, nominal)
	assert run("--source", "-", source=image.read_bytes()) == nominal
	assert run("-", code=1, source=nominal + b"left :: T2;\n").startswith(b"rejected steps=")
	materialized = work / "materialized"
	materialized.mkdir()
	roundtrip(materialized, nominal, save="--save-materialized")

	multiple = work / "multiple.a"
	first = nominal_dir / "recovered.p"
	second = b"extra := Alias.zero; extra :: T1;\n"
	commands = second + b":save " + bytes(multiple) + b"\n:quit\n"
	assert run("--repl", first, source=commands).endswith(b"saved\n")
	assert run("--source", "--root", "1", multiple) == nominal
	assert run("--source", "--root", "2", multiple) == second

	wrapped = image.read_bytes()
	assert wrapped.startswith(b"APGSRCV1")
	count, ordinal, spelling, length = struct.unpack_from("<QQQQ", wrapped, 8)
	assert (count, ordinal, spelling, length) == (1, 0, 0, len(nominal))
	start = 8 + struct.calcsize("<QQQQ")
	end = start + length
	assert wrapped[start:end] == nominal

	legacy = work / "legacy.a"
	subprocess.run((seed_test, "write", legacy), check=True, timeout=180)
	assert legacy.read_bytes().startswith(b"APGSRC\x46\x00")
	assert run("--load", legacy).startswith(b"done steps=")
	assert run("--source", legacy, code=2) == b""

	tampered = work / "tampered.a"
	wrong_source = nominal.replace(b"left :: T1;", b"left :: T2;")
	tampered.write_bytes(wrapped[:start] + wrong_source + wrapped[end:])
	assert run("--source", tampered, code=2) == b""
	assert run("--load", tampered).startswith(b"done steps=")

	broken = work / "broken.a"
	for cut in (8, start - 1, end - 1, len(wrapped) - 1):
		broken.write_bytes(wrapped[:cut])
		assert run("--source", broken, code=2) == b""
	broken.write_bytes(wrapped[:start - 8] + struct.pack("<Q", 2**64 - 1) + wrapped[start:])
	assert run("--source", broken, code=2) == b""

print("source round-trip: generic Sorted, both save modes, multiple roots, exact images, nominal origins, tampered views and legacy loading passed")
