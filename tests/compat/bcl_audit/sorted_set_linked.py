"""SortedSet<T> differential test with .NET 10 and original System.Collections IL events."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys


EXPECTED = {
    "InsertAndFind": {"Add", "Contains", "get_Count"},
    "LiveRange": {"GetViewBetween", "Reverse", "Remove", "Add",
                  "System.Collections.Generic.IEnumerable<T>.GetEnumerator", "MoveNext",
                  "System.Collections.Generic.IEnumerator<T>.get_Current", "System.IDisposable.Dispose"},
    "TextOrder": {"get_Min", "get_Max", "Remove"},
    "RedBlackDelete": {"Remove", "Clear", "GetEnumerator"},
    "SetAlgebra": {"UnionWith", "IntersectWith", "ExceptWith"},
}


def require(value, message):
    if not value:
        raise AssertionError(message)


def run(cmd, out, label, env=None):
    result = subprocess.run(cmd, cwd=out, env=env, capture_output=True, timeout=200)
    (out / (label + ".log")).write_bytes(result.stdout + result.stderr)
    return result


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--stage", type=Path, default=Path(__file__).resolve().parents[3])
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    sys.path.insert(0, str(args.stage / "tools/compat/bcl_audit"))
    from linked_events import LinkedFrame, parse_events

    out = args.out.resolve()
    out.mkdir(exist_ok=True, parents=True)
    require(not any(out.iterdir()), "empty output directory required")
    hosts = args.hosts.resolve()
    app = out / "SortedSetLinked.dll"
    dotnet = Path(shutil.which("dotnet")).resolve()
    fx_name = "Microsoft.NETCore.App"
    version = "10.0.14"
    fx = dotnet.parent / "shared" / fx_name / version
    coll = fx / "System.Collections.dll"
    refs = dotnet.parent / "packs" / (fx_name + ".Ref") / version / "ref/net10.0"
    csc = dotnet.parent / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    src = Path(__file__).with_name("SortedSetLinked.cs").resolve()
    compile_cmd = [dotnet, csc, "-nologo", "-noconfig", "-nostdlib+", "-optimize+",
                   "-langversion:14", "-target:exe", "-out:" + str(app),
                   *["-r:" + str(p) for p in sorted(refs.glob("*.dll"))], src]
    run(compile_cmd, out, "compile").check_returncode()
    app.with_suffix(".runtimeconfig.json").write_text(json.dumps({"runtimeOptions": {
        "framework": {"name": fx_name, "version": version}, "tfm": "net10.0",
        "rollForward": "Disable"}}), encoding="ascii")
    reference = run([dotnet, app], out, "oracle")
    reference.check_returncode()
    rows = reference.stdout.decode("ascii").splitlines()
    require(len(rows) == len(EXPECTED) and all(len(line.split("\t")) == 7 for line in rows)
            and {line.split("\t")[1] for line in rows} == set(EXPECTED), rows)
    oracle = out / "oracle.tsv"
    oracle.write_bytes(reference.stdout)
    base = ["--load", fx / "System.Runtime.dll", "--load", fx / "System.Private.CoreLib.dll"]
    trace, linked = out / "trace.tsv", out / "linked.tsv"
    errors = []
    for name in ("priority_plain", "bcl_audit_host"):
        host = hosts / (name + ".exe")
        output_paths = [trace, linked] if name == "bcl_audit_host" else []
        result = run([host, *base, "--load", coll, app, oracle, *output_paths], out, name)
        print(name, result.returncode, result.stdout.decode("utf-8", "replace"))
        if result.returncode or b"methods=5 rows=25 exceptions=0" not in result.stdout:
            errors.append(name)
            print(result.stderr.decode("utf-8", "replace")[:1000], file=sys.stderr)
    require(not errors, "differential mismatch: " + str(errors))
    coll_digest = hashlib.sha256(coll.read_bytes()).hexdigest()
    app_digest = hashlib.sha256(app.read_bytes()).hexdigest()
    roots = list(parse_events([line.split("\t") for line in linked.read_text().splitlines()]))
    methods = {key: set() for key in EXPECTED}
    ctors = {key: 0 for key in EXPECTED}
    for root in roots:
        if not isinstance(root, LinkedFrame):
            continue
        entry, source, _, _, _, target, _, name = root.row
        method = entry.split("::")[-1]
        if source != app_digest or target != coll_digest or "SortedSet" not in name:
            continue
        require(root.outcome == "return", root)
        called = name.split("::")[-1]
        methods[method].add(called)
        ctors[method] += int(called == ".ctor")
    for method, expected in EXPECTED.items():
        require(expected <= methods[method] and ctors[method] >= 5,
                (method, expected, methods[method], ctors[method]))
    trace_rows = trace.read_text().splitlines()
    require(trace_rows and all(row.split("\t")[2] != "100B8" for row in trace_rows),
            "missing trace or legacy integer collection service")
    bare = out / "no-collections.tsv"
    bare.write_text(next(line for line in rows if "\tLiveRange\t" in line) + "\n",
                    encoding="ascii")
    for name in ("priority_plain", "bcl_audit_host"):
        result = run([hosts / (name + ".exe"), *base, app, bare], out, name + "-bare")
        require(result.returncode == 1 and result.stderr.count(b"status=5") == 5,
                "view without System.Collections must be refused")
    print("SortedSet original IL roots", len(roots), "methods", methods, "ctor calls", ctors)


if __name__ == "__main__":
    main()
