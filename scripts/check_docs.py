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
    header = read(CONTRACT / "novaclr.h")
    names = set(re.findall(r"\b(novaclr_\w+)\(", header))
    check(names == unique(r"^\| (novaclr_\w+) \|", CONTRACT / "ABI.md"), "ABI table")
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


def native():
    for cc, lang, standard in [("gcc", "c", "c11"), ("g++", "c++", "c++17")]:
        run([cc, "-x", lang, "-std=" + standard, "-Wall", "-Wextra", "-Werror",
             "-fsyntax-only", "-I", str(CONTRACT), str(EXAMPLES / "consumer.c"),
             str(EXAMPLES / "context_consumer.c")])
    print("Native declarations OK: C11, C++17 (no linking)")


def probe():
    with tempfile.TemporaryDirectory(prefix="novaclr-reference-") as tmp:
        path = Path(tmp)
        for name in ["Program.cs", "Probe.csproj"]:
            shutil.copyfile(EXAMPLES / "Probe" / name, path / name)
        sdk = run(["dotnet", "--version"], path)
        check(sdk.startswith("10."), f"Expected SDK 10, got {sdk}")
        run(["dotnet", "build", "-c", "Release", "-p:NuGetAudit=false",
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
    options = parser.parse_args()
    try:
        documents()
        if options.all:
            run([sys.executable, "-B", str(ROOT / "tests/test_task_docs.py")])
            print("Task handover regression tests OK")
        for func in checks:
            if options.all or getattr(options, func.__name__):
                func()
    except Exception as exc:
        print(f"FAILED: {exc}", file=sys.stderr)
        sys.exit(1)
