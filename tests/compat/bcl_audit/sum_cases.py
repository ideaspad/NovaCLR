"""Compare both .NET 10.0.14 references against unchanged NovaCLR hosts.

Run sum_cases.py --hosts HOSTS --runtime FX --out NEW [--gate portable] [--collections].
The default gate checks the Sum results against both references. The portable gate
checks the software reference and still records each default-mode discrepancy.
Both gates check capability probes separately against the software reference.
A passing software gate does not establish SIMD parity or original IL execution.
"""
import argparse
import csv
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess

from external_cases import build
from migration import EVIDENCE, require
from scalar_cases import args, framework


INPUTS = (0, 1, -1, -2147483648, 2147483647)
PROBES = ("Accelerated", "Width")
WIDTHS = (4, 8, 16)


def collections():
    # Identical input order exercises both contiguous sources, including a
    # List that grows past its initial backing array. Keep all calls direct.
    methods = {}
    for kind in ("Array", "List"):
        for case, values in (("Empty", ()), ("Single", ("x",)), ("Growth", ("x", 1, -1, 2, -2, -3))):
            name = kind + case
            if kind == "Array":
                # Explicit stores keep RuntimeHelpers.InitializeArray out of the call trace.
                setup = [f"var items = new int[{len(values)}];"]
                setup.extend(f"items[{i}] = {value};" for i, value in enumerate(values))
            else:
                setup = ["var items = new System.Collections.Generic.List<int>();"]
                setup.extend(f"items.Add({value});" for value in values)
            source = "\n        ".join(setup)
            methods[name] = f"""
    public static int {name}(int x)
    {{
        {source}
        try {{ return Enumerable.Sum(items); }}
        catch (OverflowException e) {{ return e.HResult; }}
    }}"""
    return methods


def source(include_collections=False):
    # Use literal lengths and indices so the input does not depend on the executing VM.
    methods = {}
    for width in WIDTHS:
        for length in (4 * width - 1, 4 * width):
            for pattern, step, last in (("Cancel", 1, width + 1), ("Overflow", -1, width)):
                name = f"{pattern}{length}"
                methods[name] = f"""
    public static int {name}(int x)
    {{
        int[] a = new int[{length}];
        a[0] = x;
        a[1] = {step};
        a[{last}] = {-step};
        try {{ return Enumerable.Sum(a); }}
        catch (OverflowException e) {{ return e.HResult; }}
    }}"""
    if include_collections:
        methods.update(collections())
    return caller(methods)


def caller(methods):
    code = """using System;
using System.Linq;
using System.Numerics;

public static class SumCases
{
    public static int Accelerated(int x) => Vector.IsHardwareAccelerated ? 1 : 0;
    public static int Width(int x) => Vector<int>.Count;
""" + "\n".join(methods.values()) + r"""
    private static void Row(string name, Func<int, int> f)
    {
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("SumCases\t" + name + "\t" + string.Join("\t", inputs.Select(f)));
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14") throw new Exception("runtime");
        Console.Error.WriteLine(typeof(Enumerable).Assembly.Location);
""" + "".join(f"        Row(nameof({name}), {name});\n" for name in (*PROBES, *methods)) + "    }\n}\n"
    return code, [*PROBES, *methods]


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run(out, label, cmd, env=None):
    result = subprocess.run(cmd, capture_output=True, timeout=180, cwd=out, env=env)
    (out / (label + ".out")).write_bytes(result.stdout)
    (out / (label + ".err")).write_bytes(result.stderr)
    return result


def oracle(out, label, dll, names, linq):
    env = dict(os.environ)
    if label == "portable":
        env["DOTNET_EnableHWIntrinsic"] = "0"
    p = run(out, label, ["dotnet", "exec", "--fx-version", "10.0.14", dll], env)
    require(p.returncode == 0, label)
    require(Path(p.stderr.decode("utf-8").strip()).samefile(linq), "reference Linq image")
    rows = [line.split("\t") for line in p.stdout.decode("ascii").splitlines()]
    require([r[:2] for r in rows] == [["SumCases", name] for name in names], "oracle methods")
    require(all(len(r) == 7 for r in rows), "oracle input count")
    data = {r[1]: list(map(int, r[2:])) for r in rows}
    require(all(len(set(data[k])) == 1 for k in PROBES), label + " vector probes")
    if label == "portable":
        require(data["Accelerated"][0] == 0 and data["Width"][0] == 4, "software reference")
    return data


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--runtime", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--gate", choices=("default", "portable"), default="default")
    parser.add_argument("--collections", action="store_true",
                        help="also exercise direct Sum over paired int[] and List<int> inputs")
    opts = parser.parse_args()
    out, runtime, hosts = (p.resolve() for p in (opts.out, opts.runtime, opts.hosts))
    return verify(out, runtime, hosts, *source(opts.collections), opts.gate)


def verify(out, runtime, hosts, code, names, gate):
    out.mkdir(parents=True)
    require(not any(k.upper() in ("DOTNET_ENABLEHWINTRINSIC", "COMPLUS_ENABLEHWINTRINSIC")
                    for k in os.environ), "unset hardware-intrinsic overrides before the default run")
    linq = runtime / "System.Linq.dll"
    with (EVIDENCE / "loads.csv").open(encoding="utf8") as stream:
        locked = {r["file"]: r["sha256"] for r in csv.DictReader(stream)}
    images = [*framework(runtime), linq, *(runtime / (k + ".dll") for k in (
        "System.Collections", "System.Memory", "System.Numerics.Vectors",
        "System.Runtime.Intrinsics", "System.Runtime.InteropServices"))]
    for image in images:
        require(digest(image) == locked[image.name], image.name)
    plain, audit = (hosts / (k + ".exe") for k in ("priority_plain", "bcl_audit_host"))
    (out / "global.json").write_text(json.dumps({"sdk": {"version": "10.0.403", "rollForward": "disable"}}))
    dll = build(out / "caller", "SumProbe", code,
                "<OutputType>Exe</OutputType><LangVersion>14</LangVersion>"
                "<Platform>AnyCPU</Platform><PlatformTarget>AnyCPU</PlatformTarget></PropertyGroup>")
    hashes = {p.name: digest(p) for p in (plain, audit, dll, *images)}
    refs = {k: oracle(out, k, dll, names, linq) for k in ("default", "portable")}
    actual, origins = {}, {}
    # Each run has an independent reference table. Compare the observed Nova outputs across both.
    for label, data in refs.items():
        tsv = out / (label + ".tsv")
        tsv.write_text("".join("SumCases\t" + n + "\t" + "\t".join(map(str, data[n])) + "\n"
                               for n in names), encoding="ascii")
        dispatch, managed = (out / f"{label}.{kind}.tsv" for kind in ("dispatch", "managed"))
        commands = [*args(images), dll, tsv]
        a = run(out, label + ".plain", [plain, *commands])
        b = run(out, label + ".audit", [audit, *commands, dispatch, managed])
        require((a.returncode, a.stdout, a.stderr) == (b.returncode, b.stdout, b.stderr), "plain/audit")
        actual[label] = observe(a, data)
        origins[label] = routes(dispatch, managed, names, hashes)
    require(actual["default"] == actual["portable"], "Nova observations changed with expected values")
    require(hashes == {p.name: digest(p) for p in (plain, audit, dll, *images)}, "input drift")
    require(origins["default"] == origins["portable"], "routing changed with expected values")
    return report(out, hashes, refs, actual["default"], gate, origins["default"])


def routes(dispatch, managed, names, hashes):
    """Measure each Sum site, keeping its native and managed origins separate."""
    events = [s.split("\t") for s in dispatch.read_text(encoding="ascii").splitlines()]
    frames = [s.split("\t") for s in managed.read_text(encoding="utf8").splitlines()]
    counts = {"native": 0, "managed": 0}
    for name in names:
        caller = "SumCases::" + name
        sites = [i for i, r in enumerate(events) if r[0] == caller and r[2] == "28"]
        require(len(sites) == 5, "expected five static call sites in " + caller)
        if name in PROBES:
            continue
        native = 0
        for i in sites:
            r, target = events[i], events[i + 1]
            require(r[4] == caller and r[3].startswith("0A"), "unexpected caller " + caller)
            if target == [caller, r[1], "1002F", "00000006", *r[4:]]:
                native += 1
        r = events[sites[0]]
        prefix = [caller, hashes["SumProbe.dll"], r[5], r[1], r[3], hashes["System.Linq.dll"],
                  "0600010D", "System.Linq.Enumerable::Sum", "enter"]
        entered = frames.count(prefix)
        require((native, entered) in ((5, 0), (0, 5)), "unproven or mixed path " + caller)
        counts["native"] += native
        counts["managed"] += entered
    require(counts["native"] == 0 or counts["managed"] == 0, "mixed Sum routes")
    return counts


def observe(host, reference):
    observed = {k: list(v) for k, v in reference.items()}
    mismatch = set()
    for line in host.stderr.decode("ascii").splitlines():
        found = re.fullmatch(r"SumCases::(\w+) input=(-?\d+) expected=(-?\d+) actual=(-?\d+) status=0", line)
        require(found is not None, line)
        name, raw, expected, value = found.groups()
        i = INPUTS.index(int(raw))
        require((name, i) not in mismatch and reference[name][i] == int(expected) != int(value), line)
        mismatch.add((name, i))
        observed[name][i] = int(value)
    passed = [f"PASS SumCases::{name} 5" for name in reference if not any(k == name for k, _ in mismatch)]
    count = len(reference)
    passed.append(f"NovaCLR priority methods={count} rows={5*count} exceptions=0")
    require(host.stdout.decode("ascii").splitlines() == passed, "host rows or status")
    require(host.returncode == int(bool(mismatch)), "unexpected exit")
    return observed


def report(out, hashes, refs, actual, gate, origins):
    rows = [(name, x, refs["default"][name][i], refs["portable"][name][i], actual[name][i])
            for name in actual for i, x in enumerate(INPUTS)]
    with (out / "comparison.tsv").open("w", encoding="ascii", newline="") as stream:
        writer = csv.writer(stream, delimiter="\t")
        writer.writerow(("method", "input", "dotnet_default", "dotnet_portable", "novaclr"))
        writer.writerows(rows)
    differences = {key: [list(r) for r in rows if r[0] not in PROBES and r[i] != r[4]]
                   for i, key in enumerate(refs, 2)}
    vector = {key: {k: data[k][0] for k in PROBES} for key, data in {**refs, "novaclr": actual}.items()}
    summary = dict(gate=gate, vectors=vector, routes=origins, sum_rows=len(rows) - 5 * len(PROBES),
                   differences=differences,
                   sha256=hashes)
    (out / "summary.json").write_text(json.dumps(summary, indent=2))
    print(json.dumps({k: v for k, v in summary.items() if k != "sha256"}))
    require(all(actual[k] == refs["portable"][k] for k in PROBES), "unexpected Nova hardware contract")
    return int(bool(differences["portable"] or differences[gate]))


if __name__ == "__main__":
    raise SystemExit(main())
