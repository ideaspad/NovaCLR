"""NovaCLR documentation and reference checks. No NovaCLR binary is required."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
DOC = ROOT / "docs"
CONTRACT = DOC / "contracts"
EXAMPLES = DOC / "examples"
ABI_SAMPLES = ("consumer.c", "context_consumer.c")


def check(condition, message):
    if not condition:
        raise ValueError(message)


def read(path):
    return path.read_text(encoding="utf-8")


def links(path):
    body = re.sub(r"```.*?```", "", read(path), flags=re.S)
    for url in re.findall(r"\]\(([^)]+)\)", body):
        if url.startswith(("https://", "http://", "#")):
            continue
        target = (path.parent / url.split("#")[0]).resolve()
        check(target.is_relative_to(ROOT) and target.is_file(), f"{path}: {url}")
        yield target


def unique(pattern, path):
    values = re.findall(pattern, read(path), re.M)
    check(values and len(values) == len(set(values)), f"{path}: missing/duplicate IDs")
    return set(values)


def check_completion(task_file, ident, section):
    # Examples in code blocks cannot serve as evidence for the task.
    prose = re.sub(r"```.*?```|`[^`\n]*`", "", section, flags=re.S)
    refs = re.findall(r"\[复验证据\]\(([^)]+)\)", prose)
    check(refs, f"{ident}: missing local evidence link [复验证据](...)")
    for ref in refs:
        path = Path(ref.split("#", 1)[0])
        target = (task_file.parent / path).resolve()
        check(not path.anchor and target.is_relative_to(ROOT) and target != task_file.resolve()
              and target.is_file() and target.stat().st_size > 0,
              f"{ident}: invalid evidence file {ref}")
    pending = re.search(r"^\s*(?:[-+*]|\d+[.)])\s+\[ \]", prose, re.M)
    check(not pending, f"{ident}: DONE task has unchecked items")


def check_task_readiness(task_file):
    """Check implementation notes for open work and evidence links for completed work."""
    template = read(DOC / "templates/task-template.md")
    required = re.findall(r"^## (.+)$", template, re.M)
    check(len(required) == 7 and len(set(required)) == 7, "Task template: expected seven sections")
    body = read(task_file)
    statuses = {"TODO", "READY", "ACTIVE", "BLOCKED", "DONE"}
    rows = [row for row in body.splitlines() if row.startswith("| TASK-")]
    for row in rows:
        fields = [col.strip() for col in row.strip("|").split("|")]
        ident, status = fields[0], fields[2]
        check(status in statuses, f"{ident}: invalid status {status}")
        if status not in {"READY", "ACTIVE", "DONE"}:
            continue
        section = body.split("## " + ident + " ", 1)[1].split("\n## ", 1)[0]
        if status == "DONE":
            check_completion(task_file, ident, section)
            continue
        refs = re.findall(r"\[实施单\]\(([^)]+)\)", section)
        check(len(refs) <= 1, f"{ident}: multiple task briefs")
        if refs:
            brief = (task_file.parent / refs[0]).resolve()
            check(brief.is_relative_to(DOC) and brief.suffix == ".md", f"{ident}: invalid brief")
            section = read(brief)
            check(re.match(r"^# " + ident + r"\s", section), f"{ident}: wrong brief")
        for heading in required:
            match = re.search(r"^#{2,3} " + re.escape(heading) +
                              r"\n(.*?)(?=^#{2,3} |\Z)", section, re.M | re.S)
            check(match and match[1].strip(), f"{ident}: missing task brief section {heading}")
    print("Task readiness structure OK")


def documents():
    pages = [x for x in ROOT.glob("*.md") if x.is_file()]
    for folder in ("docs", "scripts", "tests", "src"):
        pages.extend((ROOT / folder).rglob("*.md"))
    for p in pages:
        s = read(p)
        check(s.startswith("# ") and s.count("```") % 2 == 0, f"{p}: heading/fence")
        width = 0
        for i, line in enumerate(re.sub(r"```.*?```", "", s, flags=re.S).splitlines(), 1):
            if not line.startswith("|"):
                width = 0
                continue
            count = len(re.findall(r"(?<!\\)\|", line))
            width = width or count
            check(count == width, f"{p} table line near {i}")
    graph = {p: set(links(p)) for p in pages}
    index = DOC / "README.md"
    for p in pages:
        if p.is_relative_to(DOC) and p != index:
            check(p in graph[index], f"Not indexed: {p}")
    owners = {
        "REQ": (DOC / "product/PRD.md", r"^\| (REQ-\d{3}) \|"),
        "BR": (DOC / "domain/business-rules.md", r"^\| (BR-\d{3}) \|"),
        "TASK": (DOC / "tasks/TASKS.md", r"^## (TASK-\d{3}) "),
        "TEST": (DOC / "development/acceptance.md", r"^## (TEST-\d{3}) "),
    }
    targets = {}
    for kind, (p, pattern) in owners.items():
        ids = unique(pattern, p)
        if kind == "TASK":
            check(ids == unique(r"^\| (TASK-\d{3}) \|", p), "TASK summary mismatch")
        targets.update({item: p for item in ids})
    check_task_readiness(owners["TASK"][0])
    for group, prefix in [("design", "DESIGN"), ("adr", "ADR")]:
        for p in (DOC / group).glob("[0-9]*.md"):
            ident = prefix + "-" + p.name.split("-")[0]
            s = read(p)
            check(s.startswith("# " + ident + " ") and ident not in targets, p)
            targets[ident] = p
            if group == "design":
                check(re.findall(r"^## (\d+)\. ", s, re.M) == list(map(str, range(1, 13))), p)
            else:
                match = re.search(r"## 状态\s+(\w+)", s)
                check(match and match[1] in {"Accepted", "Proposed", "Rejected",
                                            "Deprecated", "Superseded"}, p)
                check(f"]({p.name}) | {match[1]} |" in read(p.parent / "README.md"), p)
    matrix = DOC / "tasks/TRACEABILITY.md"
    traced = set()
    rows = [line for line in read(matrix).splitlines() if line.startswith("| [REQ-")]
    check(len(rows) == sum(key.startswith("REQ-") for key in targets), "Trace row count")
    for line in rows:
        pairs = re.findall(r"\[([A-Z]+-\d+)[^\]]*\]\(([^)]+)\)", line)
        check([x.split("-")[0] for x, _ in pairs] ==
              ["REQ", "ADR", "BR", "DESIGN", "TASK", "TEST"], line)
        for ident, url in pairs:
            check(targets.get(ident) == (matrix.parent / url).resolve(), f"{ident}: {url}")
            traced.add(ident)
        design = read(targets[pairs[3][0]])
        check(all(ident in design for ident, _ in pairs), f"Design mismatch: {line}")
        for pos in (4, 5):
            ident = pairs[pos][0]
            section = read(targets[ident]).split("## " + ident + " ", 1)[1].split("\n## ", 1)[0]
            check(pairs[0][0] in section and pairs[3][0] in section, f"{ident} references")
    check(set(targets) - traced == {"TASK-000"}, f"Untraced: {set(targets) - traced}")
    print(f"Docs OK: {len(pages)} pages, {sum(map(len, graph.values()))} local links, "
          f"{len(rows)} trace rows")


def abi_references(path):
    """Collect direct calls or declarations in the small C contract examples."""
    code = re.sub(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"', ' ', read(path), flags=re.S)
    return re.findall(r"\b(novaclr_\w+)\s*\(", code)


def check_scalar_abi():
    # Scope the check to the base header. SDK extensions have separate consumers.
    declarations = abi_references(CONTRACT / "novaclr.h")
    names = set(declarations)
    check(len(names) == len(declarations), "Duplicate ABI declaration")
    table = unique(r"^\| (novaclr_\w+) \|", CONTRACT / "ABI.md")
    check(names == table, f"ABI table mismatch: {sorted(names ^ table)}")
    calls = {name for sample in ABI_SAMPLES for name in abi_references(EXAMPLES / sample)}
    check(names == calls, f"ABI sample mismatch: {sorted(names ^ calls)}")
    return names


def bcl_audit_contracts():
    from jsonschema import Draft202012Validator

    schema = json.loads(read(CONTRACT / "bcl-audit.schema.json"))
    Draft202012Validator.check_schema(schema)
    validator = Draft202012Validator(schema)
    original = {"bcl-054", "bcl-phase1", "bcl-phase2"}
    batches = original | {"bcl-phase3", "bcl-values", "bcl-scale", "bcl-mixed", "bcl-signed"}
    for batch in sorted(batches):
        folder = DOC / "evidence" / batch
        summary = json.loads(read(folder / "summary.json"))
        validator.validate(summary)
        hashes = summary["hashes"]
        if batch in original:
            check("linked.json" not in hashes, f"{batch}: unexpected event summary")
        else:
            expected = hashlib.sha256((folder / "linked.json").read_bytes()).hexdigest()
            check(hashes.get("linked.json") == expected, f"{batch}: missing or mismatched event summary")
        for key, value in (("other.csv", "0" * 64), ("ledger.csv", "x" * 64),
                           ("linked.json", "0" * 64 + "\n")):
            bad = {**summary, "hashes": {**hashes, key: value}}
            check(not validator.is_valid(bad), f"{batch}: invalid {key} accepted")
    print(f"BCL audit summaries OK: {len(batches)} batches")


def priority_evidence_contracts():
    # Only the per-task changes are checked in. Full ledgers need raw host captures.
    batches = (
        ("transitions", "ledger", {"totals.csv"}),
        ("widths", "widths", set()),
        ("receivers", "receivers", {"profiles.csv"}),
        ("indexing", "indexing", set()),
        ("hex", "hex", set()),
        ("signed-bigmul", "signed", set()),
        ("product", "product", set()),
        ("char-compare", "char_compare", set()),
        ("rotate", "rotate", set()),
        ("extrema", "extrema", set()),
        ("readonly", "readonly", set()),
        ("bit-operations", "bit_operations", set()),
        ("number", "number", set()),
        ("int-magnitude", "int_magnitude", set()),
        ("magnitude", "magnitude", set()),
        ("readonly-remaining", "readonly_remaining", set()),
        ("whitespace", "whitespace", set()),
        ("decimal-sign", "decimal_sign", set()),
        ("float-steps", "float_steps", set()),
        ("integer-extrema", "integer_extrema", set()),
        ("float-powers", "float_powers", set()),
        ("decimal-magnitude", "decimal_magnitude", set()),
        ("char-categories", "char_categories", set()),
        ("integer-bits", "integer_bits", set()),
        ("span-getters", "span_getters", {"sites.csv"}),
        ("float-signs", "float_signs", set()),
        ("span-slices", "span_slices", {"sites.csv"}),
        ("writable-span", "writable_span", {"sites.csv"}),
        ("decimal-object", "decimal_object", set()),
        ("char-predicates", "char_predicates", set()),
        ("integer-power", "integer_power", set()),
        ("span-elements", "span_elements", set()),
        ("wrapped-signs", "wrapped_signs", set()),
        ("constrained-order", "constrained_order", set()),
        ("decimal-integer", "decimal_integer", set()),
        ("integer-graph", "integer_graph", set()),
        ("decimal-create", "decimal_create", set()),
        ("wrapped-classifiers", "wrapped_classifiers", set()),
        ("wide-create", "wide_create", set()),
        ("half-destination", "half_destination", set()),
    )
    for batch, suite, extra in batches:
        folder = DOC / "evidence" / f"bcl-{batch}"
        required = {"by-task.csv", "changes.csv", "declarations.csv"} | extra
        for line in read(folder / "outputs.sha256").splitlines():
            fields = line.split()
            check(len(fields) == 2 and re.fullmatch("[0-9a-f]{64}", fields[0]),
                  f"{batch}: invalid output digest")
            digest, name = fields
            check(name in required, f"{batch}: unknown or duplicate output {name}")
            required.remove(name)
            if name != "declarations.csv":
                check(hashlib.sha256((folder / name).read_bytes()).hexdigest() == digest,
                      f"{batch}: wrong digest for {name}")
        check(not required, f"{batch}: missing output digests {sorted(required)}")
        if suite in {"product", "char_compare", "rotate", "extrema", "readonly",
                     "bit_operations", "number",
                     "int_magnitude", "magnitude", "readonly_remaining",
                     "whitespace", "decimal_sign",
                     "float_steps", "integer_extrema", "float_powers",
                     "decimal_magnitude", "char_categories", "integer_bits",
                     "span_getters", "float_signs", "span_slices",
                     "writable_span",
                     "decimal_object", "char_predicates", "integer_power",
                     "span_elements", "wrapped_signs", "constrained_order",
                     "decimal_integer",
                     "integer_graph", "decimal_create", "wrapped_classifiers",
                     "wide_create", "half_destination"}:
            run([sys.executable, "-B", str(ROOT / "tests/compat/bcl_audit" / f"priority_{suite}.py"),
                 "--verify", str(folder)])
        run([sys.executable, "-B", str(ROOT / "tests/compat/bcl_audit" / f"test_priority_{suite}.py")])
    audit = ROOT / "tests/compat/bcl_audit"
    run([sys.executable, "-B", str(audit / "priority_span_history.py"),
         "--verify", str(DOC / "evidence/bcl-span-history")])
    run([sys.executable, "-B", str(audit / "test_priority_span_history.py")])
    run([sys.executable, "-B", str(audit / "priority_joint.py"), "--pair", "Y39-NY2",
         "--verify", str(DOC / "evidence/bcl-joint-integer")])
    run([sys.executable, "-B", str(audit / "test_priority_joint.py")])
    for name in ("interpolation", "execution_paths"):
        archive = DOC / "evidence" / ("bcl-" + name.replace("_", "-"))
        run([sys.executable, "-B", str(audit / f"priority_{name}.py"), "--verify", str(archive)])
        run([sys.executable, "-B", str(audit / f"test_priority_{name}.py"), "--archive", str(archive)])
    print(f"BCL compact evidence OK: {len(batches)} batches (no raw trace replay)")


def contracts():
    import yaml
    from jsonschema import Draft202012Validator

    spec = yaml.safe_load(read(CONTRACT / "openapi.yaml"))
    check(spec["openapi"] == "3.1.0" and spec["paths"] == {}, "Unexpected HTTP surface")
    ref = spec["components"]["schemas"]["CaseRecord"]["$ref"]
    check(ref == "./case.schema.json", "Wrong schema reference")
    schema = json.loads(read(CONTRACT / ref))
    Draft202012Validator.check_schema(schema)
    v = Draft202012Validator(schema)
    example = json.loads(read(CONTRACT / "case.example.json"))
    v.validate(example)
    good = {**example, "status": "PASS", "actual": "0,4,10", "revision": "synthetic",
            "input_sha256": "1" * 64, "backend": "interpreter"}
    del good["reason"]
    v.validate(good)
    for bad in [{**good, "input_sha256": "bad"}, {**good, "backend": "reference"},
                {**example, "status": "PASS"}, {**good, "status": "FAIL"},
                {**example, "actual": "0"}, {**good, "unknown": True}]:
        check(not v.is_valid(bad), f"Schema accepted invalid case: {bad}")
    bcl_audit_contracts()
    priority_evidence_contracts()
    names = check_scalar_abi()
    check(unique(r"^\| (\d+) \|", CONTRACT / "error-codes.md") ==
          set(map(str, range(10))), "ABI error catalog")
    run([sys.executable, "-B", str(ROOT / "tests/test_benchmark.py")])
    print("Benchmark evidence replay and rejection tests OK (no live timing)")
    print(f"Contracts OK: {len(names)} declarations, 2 valid and 6 rejected records")


def run(args, cwd=ROOT):
    proc = subprocess.run(args, cwd=cwd, capture_output=True, timeout=120)
    if proc.returncode:
        raise RuntimeError(f"{args} failed ({proc.returncode})\n"
                           + (proc.stdout + proc.stderr).decode("utf-8", "replace"))
    return proc.stdout.decode("utf-8", "replace").strip()


def native(toolchain="gcc"):
    sources = [str(EXAMPLES / name) for name in ABI_SAMPLES]
    for cc, lang, standard in [("gcc", "c", "c11"), ("g++", "c++", "c++17")]:
        if toolchain == "msvc":
            run(["cl", "/nologo", "/TC" if lang == "c" else "/TP", "/std:" + standard,
                 "/W4", "/WX", "/Zs", "/utf-8", "/I", str(CONTRACT), *sources])
        else:
            run([cc, "-x", lang, "-std=" + standard, "-Wall", "-Wextra", "-Werror",
                 "-fsyntax-only", "-I", str(CONTRACT), *sources])
    print(f"Native declarations OK: C11, C++17 ({toolchain}, no linking)")


def probe():
    with tempfile.TemporaryDirectory(prefix="novaclr-reference-") as tmp:
        path = Path(tmp)
        for name in ["Program.cs", "Probe.csproj"]:
            shutil.copyfile(EXAMPLES / "Probe" / name, path / name)
        sdk = run(["dotnet", "--version"], path)
        check(sdk.startswith("10."), f"Expected SDK 10, got {sdk}")
        # vcvars64 sets Platform=x64 and would insert x64 in the output path.
        run(["dotnet", "build", "-c", "Release", "-p:Platform=AnyCPU", "-p:NuGetAudit=false",
             "--disable-build-servers"], path)
        dll = path / "bin/Release/net10.0/Probe.dll"
        out = run(["dotnet", str(dll)], path).splitlines()
        check(out == ["0", "4", "10", "10", "0", "7"], f"Unexpected reference: {out}")
        print("Microsoft .NET reference OK:", sdk, out, hashlib.sha256(dll.read_bytes()).hexdigest())


def vectors():
    source = read(DOC / "integrations/novaengine-validation.md")
    keys = re.findall(r"`([0-9a-f]{12})`", source)
    rows = run([sys.executable, str(EXAMPLES / "rules_vectors.py")]).splitlines()
    check(len(rows) == len(keys) == 4, "Expected 4 vectors")
    for tick, (row, key) in enumerate(zip(rows, keys), 1):
        num, before, after, digest = row.split()
        check(int(num) == tick and len(bytes.fromhex(before)) == 64, row)
        payload = bytes.fromhex(after)
        check(len(payload) == 128 and hashlib.sha256(payload).hexdigest() == digest
              and digest[:12] == key, row)
    print("Engine protocol reference OK: 4 vectors (no engine execution)")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    checks = [contracts, native, probe, vectors]
    for func in checks:
        parser.add_argument("--" + func.__name__, action="store_true")
    parser.add_argument("--all", action="store_true")
    parser.add_argument("--toolchain", choices=("gcc", "msvc"), default="gcc",
                        help="compiler for --native or --all (default: gcc)")
    options = parser.parse_args()
    try:
        documents()
        if options.all:
            run([sys.executable, "-B", str(ROOT / "tests/test_task_docs.py")])
            print("Task handover regression tests OK")
        for func in checks:
            if options.all or getattr(options, func.__name__):
                if func is native:
                    native(options.toolchain)
                else:
                    func()
    except Exception as exc:
        print(f"FAILED: {exc}", file=sys.stderr)
        sys.exit(1)
