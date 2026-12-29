"""TASK-025. Verify MethodSpec, TypeSpec, overloads and array identity on both hosts.

python -B composite_type_specs.py --hosts HOSTS --runtime FX --out NEW [--source CS]
"""
import argparse
from collections import defaultdict
import json
from pathlib import Path
import shutil
import subprocess

from decimal_cases import INPUTS, digest, invoke
from imported_constructed_classes import check
from migration import require


def compile_cases(out, source):
    dotnet = Path(shutil.which("dotnet")).resolve()
    sdk = dotnet.parent / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    require(sdk.is_file() and refs.is_dir(), "requires SDK 10.0.403 and the .NET 10.0.14 reference pack")
    work = out / "fixture"
    work.mkdir()
    shutil.copyfile(source, work / "CompositeTypeSpecs.cs")

    def build(name, *args, main=False):
        command = [dotnet, sdk, "-noconfig", "-nologo", "-nostdlib+", "-langversion:14", "-optimize+",
                   "-deterministic+", "-target:" + ("exe" if main else "library"), "-out:" + name + ".dll",
                   *["-r:" + str(ref) for ref in sorted(refs.glob("*.dll"))], *args, "CompositeTypeSpecs.cs"]
        subprocess.run(command, cwd=work, check=True, timeout=180)

    for name in ("Left", "Right"):
        build(name, "-define:TWIN")
    build("Composite", "-define:DEPENDENCY")
    aliases = ("-r:Left=Left.dll", "-r:Right=Right.dll")
    build("Caller", "-r:Composite.dll", *aliases, main=True)
    # Compile the invalid client against an older, unconstrained contract.
    # Only the strengthened assembly is supplied to the tested context.
    (work / "contract").mkdir()
    build("contract/Composite", "-define:DEPENDENCY,UNCONSTRAINED")
    build("Invalid", "-define:INVALID", "-r:contract/Composite.dll", *aliases)
    options = {"tfm": "net10.0", "rollForward": "Disable",
               "framework": {"name": "Microsoft.NETCore.App", "version": "10.0.14"}}
    (work / "Caller.runtimeconfig.json").write_text(json.dumps({"runtimeOptions": options}), encoding="ascii")
    oracle = subprocess.check_output([dotnet, "Caller.dll"], cwd=work, timeout=180)
    (work / "oracle.tsv").write_bytes(oracle)
    return work


def expected(work):
    rows = {}
    calls = defaultdict(list)
    for line in (work / "oracle.tsv").read_text(encoding="utf-8").splitlines():
        kind, name, *data = line.split("\t")
        if kind == "R":
            require(name not in rows and len(data) == len(INPUTS), "invalid reference row")
            rows[name] = list(map(int, data))
        else:
            require(kind == "E" and len(data) == 5 and name in rows, "invalid call site")
            calls[name].append(data)
    require(len(rows) == 28 and calls.keys() == rows.keys(), "incomplete reference")
    require(all(len(edges) in (1, 2) for edges in calls.values()) and
            sum(map(len, calls.values())) == 35, "missing relay")
    require(calls["MixedFirst"][0][3] != calls["MixedLast"][0][3] and
            calls["Vector"][0][3] != calls["VectorAsT"][0][3], "overload control")
    return rows, calls


def confirm(label, hosts, out, images, caller, rows, calls, invalid):
    results, dispatch, managed = invoke(hosts, out, label, images, caller, rows)
    check(label, results, dispatch, rows, invalid)
    source = digest(caller)
    library = digest(caller.with_name("Composite.dll"))
    expected_edges = []
    for name in rows:
        if name in invalid:
            continue
        path = []
        for depth, (token, site, operand, method, callee) in enumerate(calls[name]):
            path.append(["Entry::" + name, library if depth else source, token,
                         site, operand, library, method, callee])
        expected_edges += ([row + ["enter"] for row in path] +
                           [row + ["return"] for row in reversed(path)]) * len(INPUTS)
    actual = [line.split("\t") for line in managed.read_text(encoding="utf-8").splitlines()]
    require(actual == expected_edges, label + " managed token, module, IL site or call nesting")
    print("PASS", label, "rows", len(rows) * len(INPUTS), "managed", len(actual),
          "rejected", len(invalid) * len(INPUTS))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("hosts", "runtime", "out"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("CompositeTypeSpecs.cs.in"))
    parser.add_argument("--reference", type=Path, help="reuse previously generated fixture directory")
    opts = parser.parse_args()
    out = opts.out.resolve()
    out.mkdir(parents=True)
    hosts, fx = opts.hosts.resolve(), opts.runtime.resolve()
    work = opts.reference.resolve() if opts.reference else compile_cases(out, opts.source.resolve())
    require(digest(work / "CompositeTypeSpecs.cs") == digest(opts.source), "reference source mismatch")
    rows, calls = expected(work)
    good = {key: rows[key] for key in ("SameA", "SameB")}
    bad = dict.fromkeys(("LeftToRight", "RightToLeft", "WrongRank", "WrongWidth", "Reordered"), 5)
    guards = {**good, **dict.fromkeys(bad, rows["SameA"])}
    primary = work / "Composite.dll"
    twins = [work / "Left.dll", work / "Right.dll"]
    framework = [fx / "System.Runtime.dll", fx / "System.Private.CoreLib.dll"]
    for path in [*twins, primary, work / "Caller.dll", work / "Invalid.dll", *framework]:
        print(path.name, digest(path))
    for label, images in (("forward", [primary, *twins, *framework]),
                          ("reverse", [*framework, *twins[::-1], primary])):
        confirm(label, hosts, out, images, work / "Caller.dll", rows, calls, {})
        confirm(label + "_bounds", hosts, out, images, work / "Invalid.dll", guards, calls, bad)


if __name__ == "__main__":
    main()
