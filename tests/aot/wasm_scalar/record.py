"""Audit trusted outputs from tests/aot/wasm.py and record the paired Node runs."""

import argparse
import hashlib
from pathlib import Path
import re
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tests/aot"))
import wasm


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def inputs():
    paths = set(wasm.SOURCES)
    paths.update(["tools/aot/emit.cpp", "tests/aot/Scalar.cs", "tests/aot/Scalar.csproj",
                  "tests/aot/wasm.py"])
    for directory in ("src/base", "src/metadata", "src/ir", "src/interp", "src/aot"):
        for path in (ROOT / directory).glob("*.h"):
            paths.add(path.relative_to(ROOT).as_posix())
    return {path: digest(ROOT / path) for path in sorted(paths)}


def slots(wat):
    tables = re.findall(r"^ \(table \$0 (\d+) \d+ funcref\)$", wat, re.M)
    segments = re.findall(r"^ \(elem \$0 \(i32\.const (\d+)\) (.+)\)$", wat, re.M)
    if len(tables) != 1 or len(segments) != 1 or wat.count("\n (elem ") != 1:
        raise ValueError("expected one active named table segment")
    offset, functions = segments[0]
    vector = functions.split()
    if int(offset) + len(vector) > int(tables[0]):
        raise ValueError("table segment out of range")
    mapping = {}
    for index, name in enumerate(vector, int(offset)):
        entry = re.match(r"\$novaclr::aot::entry_(\d+)\\28", name)
        if entry:
            token = int(entry[1])
            if token in mapping:
                raise ValueError("duplicate entry")
            mapping[token] = index
    if set(mapping) != set(range(0x06000001, 0x06000005)):
        raise ValueError("unexpected scalar table bindings")
    return int(tables[0]), mapping


def audit(out, node, name, source):
    js = (out / (name + ".js")).read_text(encoding="utf-8")
    wat = (out / (name + ".wat")).read_text(encoding="utf-8")
    wasm.verify_module(source, wat, js)
    count, mapping = slots(wat)
    print(name, "table_size", count)
    for token, index in sorted(mapping.items()):
        print(f"  {token:08x} slot={index} i32->i32")
    for suffix in (".js", ".wasm", ".wat"):
        path = out / (name + suffix)
        print(path.name, path.stat().st_size, digest(path))

    # Refuse a deleted binding or a malformed table. Mutate only an in-memory
    # listing, never the incoming binary, JS glue, or runtime table.
    for corrupt in (wat.replace("entry_100663297", "bad_entry_100663297"),
                    wat.replace("(elem $0 (i32.const 1)", "(elem $0 (i32.const 999999)")):
        try:
            slots(corrupt)
        except ValueError:
            continue
        raise ValueError("bad table was accepted")
    print("missing entry and out-of-range segment rejected")
    result = subprocess.run([node, name + ".js", "/Scalar.dll"], check=True, cwd=out,
                            stdout=subprocess.PIPE, encoding="utf-8", timeout=120)
    lines = result.stdout.splitlines()
    if lines != [
        "verified call 06000001 IL_0002 -> 06000002 via Frame::call",
        "verified call 06000002 IL_0004 -> 06000003 via Frame::call",
        "AOT wasm32-emscripten PASS: 8 routes, exceptions, budgets, fallback, loop",
    ]:
        raise ValueError(f"unexpected runtime evidence: {lines}")
    print(result.stdout, end="")
    # A missing input must return through main. Direct std::exit in a test
    # assertion can abort an Emscripten host before the stack is restored.
    for args, expected, diagnostic in [
        ([], 2, "expected one input DLL"),
        (["/missing.dll"], 1, "input: cannot open DLL"),
        (["/dev/null"], 1, "metadata: empty image input"),
    ]:
        failure = subprocess.run([node, name + ".js", *args], cwd=out, capture_output=True,
                                 encoding="utf-8", timeout=120, check=False)
        if failure.returncode != expected or failure.stdout or failure.stderr.splitlines() != [diagnostic]:
            raise ValueError(f"unexpected failure for {name} {args}: {failure}")
        print(name, args, "exit", failure.returncode, diagnostic)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--snapshot", type=Path, help="capture inputs before building")
    parser.add_argument("--inputs", type=Path)
    parser.add_argument("--compiler", type=Path)
    parser.add_argument("--dll", type=Path)
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    expected = inputs()
    if args.snapshot:
        with args.snapshot.open("x", encoding="utf-8") as stream:
            for name, sha in expected.items():
                print(name, sha, file=stream)
        return
    if not all([args.inputs, args.compiler, args.dll, args.out]):
        parser.error("provide --inputs, --compiler, --dll and --out")
    before = dict(row.split() for row in args.inputs.read_text(encoding="utf-8-sig").splitlines())
    if expected != before:
        raise ValueError("source bytes changed during build; start a fresh build")
    node = shutil.which("node")
    if not node:
        parser.error("Node required")
    print("working tree base", subprocess.check_output(
        ["git", "rev-parse", "HEAD"], cwd=ROOT, encoding="utf-8", timeout=30).strip())
    for key, path in (("inputs", args.inputs), ("record.py", Path(__file__)),
                      ("generator", args.compiler), ("Scalar.dll", args.dll),
                      ("generated.cpp", args.out / "generated.cpp"), ("node", Path(node))):
        print(key, digest(path))
    print("Node", subprocess.check_output([node, "--version"], encoding="utf-8", timeout=30).strip())
    source = (args.out / "generated.cpp").read_text(encoding="utf-8")
    if "f.backedge(" not in source or "}, true};" not in source:
        raise ValueError("expected generated backedge poll and stable call convention")
    for name in ("count", "final"):
        audit(args.out, node, name, source)
    if expected != inputs():
        raise ValueError("source bytes changed during audit")


if __name__ == "__main__":
    main()
