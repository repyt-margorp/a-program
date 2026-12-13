"""Inspect artifact graph dumps; raw byte replay comparisons stay separate."""

import pathlib
import re
import subprocess
import sys
import tempfile


def artifact_text(path, reader=None):
	"""Use the production graph inspector; this view admits no proof or claim."""
	data = bytes(path) if isinstance(path, (bytes, bytearray)) else None
	if data is not None:
		structured = data.startswith(b"APGART\x01\x00")
	else:
		with path.open("rb") as source:
			structured = source.read(8) == b"APGART\x01\x00"
	if not structured:
		return data.decode() if data is not None else path.read_text()
	if reader is None:
		for argument in sys.argv[1:]:
			candidate = pathlib.Path(argument).resolve().with_name("ir-tool")
			if candidate.is_file():
				reader = candidate
				break
	if reader is None:
		raise ValueError("Structured inspection requires the matching ir-tool executable")
	with tempfile.TemporaryDirectory(prefix="a-program-graph-inspection-") as directory:
		output = pathlib.Path(directory) / "graph.txt"
		if data is not None:
			path = pathlib.Path(directory) / "snapshot.a"
			path.write_bytes(data)
		result = subprocess.run([str(reader), "--dump", str(path), str(output)], capture_output=True, timeout=600)
		assert result.returncode == 0, (path, result.returncode, result.stdout, result.stderr)
		return output.read_text()


def artifact_bytes(path):
	"""Text-graph assertions/mutations only; never replace raw file comparisons."""
	return artifact_text(path).encode()


def descriptor_fields(spine, reference):
	head, fields = spine(reference)
	assert (head, len(fields)) in [("#inferred_v1", 2), ("#inferred_v2", 3)]
	return fields[:2]


def graph(path):
	text = artifact_text(path)
	definitions = dict(re.findall(r"^(\w+) := (.*);$", text, re.MULTILINE))
	roots = dict(re.findall(r"^#root (\w+) (\w+);$", text, re.MULTILINE))

	def spine(reference):
		args = []
		while reference in definitions:
			tokens = definitions[reference].split()
			if len(tokens) != 2 or not all(re.fullmatch(r"#?\w+", word) for word in tokens):
				break
			args.append(tokens[1]); reference = tokens[0]
		return definitions.get(reference, reference), list(reversed(args))

	def subject(name):
		fields = descriptor_fields(spine, roots[name])
		head, fields = spine(fields[1]); assert head == "#sequent_v1" and len(fields) == 4
		return spine(fields[2])[0]

	return text, definitions, roots, spine, subject


def compilation_state(path, parsed=None):
	"""Untrusted structural view of a pending module computation, not admission."""
	_, definitions, roots, spine, _ = parsed or graph(path)
	if "compilation" not in roots:
		return None
	head, fields = spine(roots["compilation"])
	if head != "#verification_request_v1" or len(fields) != 5:
		return None
	stack, seen, current = [fields[4]], set(), None
	while stack:
		key = stack.pop()
		if key in seen:
			continue
		seen.add(key)
		head, fields = spine(key)
		if (head, len(fields)) in [("#compile_synth_v1", 5), ("#compile_admit_v1", 6)]:
			current = head, fields
			break
		if key in definitions:
			stack.extend(token for token in re.findall(r"\b\w+\b", definitions[key]) if token in definitions)
	if current is None:
		return None
	stage, fields = current
	pending = fields[5] if stage == "#compile_admit_v1" else fields[4]
	_, entry = spine(fields[1]); _, statement = spine(entry[0])
	# Expectations have no name. Recover a preceding source binding of the
	# exact same term instead of displaying the empty-environment intrinsic.
	associated = None
	if spine(statement[1])[0] == "#elaboration_empty_v1":
		cursor = fields[0]
		while cursor != fields[1]:
			head, prior = spine(cursor)
			if head != "#compilation_entry_v1" or len(prior) != 2:
				break
			head, row = spine(prior[0])
			if (head, len(row)) not in [("#compilation_statement_v1", 5), ("#compilation_statement_v2", 6)]:
				break
			if spine(row[0])[0] == "#u64_0" and row[3] == statement[3]:
				associated = spine(row[1])[0]
			cursor = prior[1]
	rows, admitted = fields[3], []
	while True:
		head, entry = spine(rows)
		if head != "#compilation_entry_v1" or len(entry) != 2:
			break
		head, row = spine(entry[0])
		assert head == "#compiled_statement_v1" and len(row) == 4
		admitted.append(row); rows = entry[1]
	return {
		"artifact": str(path), "active_stage": stage,
		"pending_statement": dict(zip(["kind", "name", "flags"], (spine(x)[0] for x in statement[:3]))),
		"associated_definition": associated,
		"pending_work": pending, "pending_work_head": spine(pending)[0],
		"admitted_count": len(admitted),
		"admitted_named": [spine(row[1])[0] for row in reversed(admitted) if spine(row[0])[0] == "#u64_0"],
		"admitted_rows": admitted,
	}


def statements(path, native_descriptors=False):
	# Aliases and authored expectations can have different proof provenance
	# even when they describe the same subject. Retain the full graph structure.
	text, definitions, _, spine, _ = graph(path)
	if native_descriptors:
		projected = {}
		for key in definitions:
			head, fields = spine(key)
			if (head, len(fields)) in [("#inferred_v1", 2), ("#inferred_v2", 3)]:
				projected[key] = "native_descriptor " + " ".join(fields[:2])
		definitions.update(projected)

	def expand(name):
		# Intern exact structural nodes in deterministic postorder. The flat
		# table compares without Python recursion, regardless of proof depth;
		# equal subgraphs have one entry even when the file duplicates them.
		memo, intern, nodes, active = {}, {}, [], set()
		stack = [(name, False)]
		while stack:
			key, ready = stack.pop()
			if key in memo:
				continue
			if key in definitions:
				children = re.findall(r"#?\w+|[^\s\w]", definitions[key])
				if not ready:
					assert key not in active, "cyclic artifact definition"
					active.add(key); stack.append((key, True))
					stack.extend((child, False) for child in reversed(children))
					continue
				active.remove(key)
				node = tuple(memo[child] for child in children)
			else:
				node = key
			if node not in intern:
				intern[node] = len(nodes); nodes.append(node)
			memo[key] = intern[node]
		return memo[name], tuple(nodes)

	return [(kind, expand(term), expand(type_)) for term, kind, type_ in
		re.findall(r"^(\w+) (::|:::) (\w+);$", text, re.MULTILINE)]
