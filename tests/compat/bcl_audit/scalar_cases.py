"""Compile fresh callers and a three-assembly chain. Only the SDK writes expected values."""
import argparse
import csv
from collections import Counter
import hashlib
from pathlib import Path
import subprocess

from external_cases import build
from migration import EVIDENCE, require, run


def framework(runtime):
    with (EVIDENCE / "loads.csv").open(encoding="utf-8") as stream:
        locked = {r["file"]: r["sha256"] for r in csv.DictReader(stream)}
    result = [runtime / name for name in ("System.Runtime.dll", "System.Private.CoreLib.dll")]
    for path in result:
        require(hashlib.sha256(path.read_bytes()).hexdigest() == locked[path.name], path.name)
    return result


def reference(name, folder):
    return f'<ItemGroup><ProjectReference Include="../{folder}/{name}.csproj"/></ItemGroup>'


def prepare(out):
    out.mkdir(parents=True)
    tail = build(out / "tail", "Tail", """
namespace Third;
public static class Calc {
    public static int Map(int x) => int.Sign(x);
    public static int Loop(int x) => x == 0 ? 0 : 1 + Loop(x - 1);
    public static int Twice(int x) => x + x;
    public static long Widen(int x) => (long)System.Math.Abs(x) + int.Sign(x);
    public static int Absolute(int x) => System.Math.Abs(x);
    public static long Fork(int x) => x <= 0 ? 5L : Fork(x - 1) + 1L;
}""", "</PropertyGroup>")
    middle = build(out / "middle", "Middle", """
namespace Second;
public static class Calc {
    public static int Map(int x) => Third.Calc.Map(x) + 7;
    public static int Loop(int x) => Third.Calc.Loop(x);
    public static int Scalar(int x) => Third.Calc.Twice(x) + 1;
    public static int Combo(int x) => (int)Third.Calc.Widen(x);
    public static int Mix(int x) => Third.Calc.Twice((int)Third.Calc.Widen(Third.Calc.Twice(x)));
    public static int Depth(int x) => (int)Third.Calc.Fork(x);
    public static int ForeignEh(int x) {
        try { return Third.Calc.Absolute(x); }
        catch (System.OverflowException) { return Third.Calc.Twice(5); }
    }
}""", "</PropertyGroup>" + reference("Tail", "tail"))
    methods = []
    for owner, name in (("Math", "Math"), ("int", "Int")):
        for operation in ("Sign", "Min", "Max"):
            for typed in (False, True):
                method = ("Typed" if typed else "") + name + operation
                arg = "new int[] { x }[0]" if typed else "x"
                if operation != "Sign":
                    arg += ", -1"
                methods.append((method, f"{owner}.{operation}({arg})"))
    methods.extend([("Chain", "Second.Calc.Map(x)"), ("TypedChain", "Second.Calc.Map(new int[] { x }[0])")])
    methods.extend([("ArrayLength", "x ^ Array.MaxLength"),
                    ("TypedArrayLength", "new int[] { x }[0] ^ Array.MaxLength"),
                    ("Identity", "Convert.ToInt32(x)"),
                    ("TypedIdentity", "Convert.ToInt32(new int[] { x }[0])")])
    entries = "\n".join(f"    public static int {name}(int x) => {expr};" for name, expr in methods)
    writer = "\n".join(f'        Write(nameof({name}), {name});' for name, _ in methods)
    caller = build(out / "caller", "Client", """using System;
public static class Entry {
""" + entries + """
    public static int Loop(int x) => Second.Calc.Loop(x);
    public static int Absolute(int x) => Math.Abs(x);
    public static int WithFallback(int x) => int.PopCount(x);
    private static int writes;
    public static int Increment(int x) {
        writes++;
        return Second.Calc.Loop(x);
    }
    public static int Read(int x) => writes;
    private static int Mixed(int x) => Second.Calc.Scalar(Second.Calc.Mix(Second.Calc.Scalar(x)));
    public static int Local(int x) => Mixed(x) + Second.Calc.Scalar(x);
    public static int Depth(int x) => Second.Calc.Depth(x);
    public static int DepthTwice(int x) => Second.Calc.Depth(x) + Second.Calc.Depth(x);
    public static int ForeignEh(int x) => Second.Calc.ForeignEh(x) + Second.Calc.Scalar(1);
    public static int Filter(int x) {
        try { return Second.Calc.Combo(x); }
        catch (OverflowException) when (Second.Calc.Scalar(1) == 3 && Second.Calc.Combo(1) == 2) {
            return Second.Calc.Scalar(1);
        }
    }
    private static void Write(string name, Converter<int, int> method) {
        int[] args = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Entry\\t" + name + "\\t" + string.Join("\\t", Array.ConvertAll(args, method)));
    }
    public static void Main() {
        // Cross-check the independent limits host's literal expectations.
        if (WithFallback(-7) != 30 || Absolute(-7) != 7) throw new InvalidOperationException();
        if (Local(-7) != 88 || ForeignEh(int.MinValue) != 13 || Filter(int.MinValue) != 3 ||
            Depth(61) != 66 || Depth(62) != 67 || DepthTwice(61) != 132 || DepthTwice(62) != 134)
            throw new InvalidOperationException();
        try {
            Absolute(int.MinValue);
            throw new InvalidOperationException();
        } catch (OverflowException) { }
""" + writer + """
    }
}""", "<OutputType>Exe</OutputType></PropertyGroup>" + reference("Middle", "middle"))
    rows = subprocess.check_output(["dotnet", "exec", "--fx-version", "10.0.14", caller], timeout=60)
    lines = rows.splitlines(keepends=True)
    require(len(lines) == len(methods), "oracle workload")
    (out / "cases.tsv").write_bytes(rows)
    (out / "direct.tsv").write_bytes(b"".join(lines[:12] + lines[14:]))
    (out / "chain.tsv").write_bytes(b"".join(lines[12:14]))
    return caller, middle, tail


def args(images):
    return [a for image in images for a in ("--load", image)]


def verify_legacy(path):
    with path.open(encoding="utf-8") as stream:
        rows = list(csv.reader(stream, delimiter="\t"))
    # The prior host only traced typed callers. Scalar intrinsic calls did
    # not emit dispatches. Both Array and Convert used typed execution.
    expected = {("10003", f"{i:08X}"): 10 for i in (2, 3, 4)}
    expected.update({("10056", "00000007"): 10, ("100B7", "00000808"): 10})
    require(len(rows) == 100 and all(r[2] == "28" for r in rows[::2]) and
            Counter((r[2], r[3]) for r in rows[1::2]) == expected, "legacy dispatch drift")


def verify_returns(path, images, caller):
    # Compare both the full file identity and the module-local token. Map is
    # deliberately MethodDef row one in two different assemblies.
    middle, tail, _, core = images
    digest = {image: hashlib.sha256(image.read_bytes()).hexdigest() for image in [caller, *images]}
    methods = {
        "Sign": ("060016AB", "0600068C"),
        "Min": ("060016A9", "06000675"),
        "Max": ("060016A7", "06000667"),
    }
    by_entry = {}
    typed_events = []
    with path.open(encoding="utf-8") as stream:
        for row in csv.reader(stream, delimiter="\t"):
            entry, source, token, site, operand, target, method, name = row
            require(site.startswith("IL_") and int(site[3:], 16) > 0, row)
            require(operand.startswith("0A") if source != target else operand == method, row)
            by_entry.setdefault(entry, []).append((source, token, target, method, name))
            if source == digest[caller] and entry.startswith("Entry::Typed"):
                typed_events.append([entry, site, "28", operand, entry, token])
                typed_events.append([name, site, "20000", method, entry, token])
    expected = set()
    for i, operation in enumerate(methods):
        integer, math = methods[operation]
        for typed in (False, True):
            prefix = "Entry::" + ("Typed" if typed else "")
            for owner in ("Math", "Int"):
                entry = prefix + owner + operation
                expected.add(entry)
                start = 1 + 2 * i + int(typed) + (6 if owner == "Int" else 0)
                route = [(caller, f"{0x06000000 + start:08X}", core, math, "System.Math::" + operation)]
                if owner == "Int":
                    route = [(core, integer, core, math, "System.Math::" + operation),
                             (caller, route[0][1], core, integer, "System.Int32::" + operation)]
                require(by_entry[entry] == [(digest[a], b, digest[c], d, e) for a, b, c, d, e in route] * 5,
                        "managed return mismatch " + entry)
    for typed in (False, True):
        entry = "Entry::" + ("Typed" if typed else "") + "Chain"
        expected.add(entry)
        route = [(core, "060016AB", core, "0600068C", "System.Math::Sign"),
                 (tail, "06000001", core, "060016AB", "System.Int32::Sign"),
                 (middle, "06000001", tail, "06000001", "Third.Calc::Map"),
                 (caller, "0600000E" if typed else "0600000D", middle, "06000001", "Second.Calc::Map")]
        require(by_entry[entry] == [(digest[a], b, digest[c], d, e) for a, b, c, d, e in route] * 5,
                "chain mismatch " + entry)
    for i, (label, token, method) in enumerate([
        ("ArrayLength", "060002EC", "System.Array::get_MaxLength"),
        ("Identity", "06000F76", "System.Convert::ToInt32"),
    ]):
        for typed in (False, True):
            entry = "Entry::" + ("Typed" if typed else "") + label
            expected.add(entry)
            start = 0x0600000F + 2 * i + int(typed)
            require(by_entry[entry] == [(digest[caller], f"{start:08X}", digest[core], token, method)] * 5,
                    "wrong scalar operation " + entry)
    require(by_entry.keys() == expected, "unaccounted managed return")
    require(len(typed_events) == 90, "missing typed calls")
    print("PASS 150 actual managed returns including same-RID calls across images")
    return typed_events


def verify(hosts, runtime, out, baseline):
    fx = framework(runtime)
    caller, middle, tail = prepare(out)
    plain = hosts / ("before.exe" if baseline else "priority_plain.exe")
    audit = hosts / ("before-audit.exe" if baseline else "bcl_audit_host.exe")
    if baseline:
        log = run(audit, *args(fx), caller, out / "direct.tsv", out / "before.tsv")
        require("methods=16 rows=80 exceptions=0" in log, log)
        log += run(plain, *args([middle, tail, *fx]), caller, out / "chain.tsv", status=1)
        require(log.count("status=5") == 10, log)
        verify_legacy(out / "before.tsv")
        (out / "before.log").write_bytes(log.encode("utf-8"))
        print("PASS reproduced legacy bindings and ten rejected nested calls")
        return
    images = [middle, tail, *fx]
    for host in (plain, audit):
        trace = [out / "after.tsv", out / "managed.tsv"] if host == audit else []
        result = run(host, *args(images), caller, out / "cases.tsv", *trace)
        require("methods=18 rows=90 exceptions=0" in result, result)
        (out / (host.stem + ".log")).write_bytes(result.encode("utf-8"))
    require((out / "priority_plain.log").read_bytes() == (out / "bcl_audit_host.log").read_bytes(),
            "plain and audit outputs differ")
    typed_events = verify_returns(out / "managed.tsv", images, caller)
    with (out / "after.tsv").open(encoding="utf-8") as stream:
        require(list(csv.reader(stream, delimiter="\t")) == typed_events, "unexpected typed dispatch")
    limits = run(hosts / "bcl_scalar_limits.exe", caller, *images)
    (out / "limits.log").write_bytes(limits.encode("utf-8"))
    print(limits.strip())
    for deps in ([], fx[:1], fx[1:], [*fx, fx[0]], [*fx, fx[1]]):
        rejected = run(plain, *args(deps), caller, out / "direct.tsv", status=1)
        require(rejected.count("status=5") == 80, rejected)
    for deps in ([middle, *fx], [tail, *fx], [*images, tail], [*images, middle]):
        rejected = run(plain, *args(deps), caller, out / "chain.tsv", status=1)
        require(rejected.count("status=5") == 10, rejected)
    for label, source, version in [
        ("version", "public static int Map(int x) => x;", 2),
        ("private", "private static int Map(int x) => x;", 1),
        ("signature", "public static int Map(uint x) => (int)x;", 1),
        ("local_init", "public static int Map(int x) => Hidden.Step(x); }"
         " public static class Hidden { static Hidden() { } public static int Step(int x) => x;", 1),
        ("module_init", "\n#pragma warning disable CA2255\n[System.Runtime.CompilerServices.ModuleInitializer]"
         " public static void Init() { } public static int Map(int x) => x;", 1),
    ]:
        bad = build(out / label, "Tail", "namespace Third; public static class Calc {" + source + "}",
                    f"<AssemblyVersion>{version}.0.0.0</AssemblyVersion></PropertyGroup>")
        failure = run(plain, *args([middle, bad, *fx]), caller, out / "chain.tsv", status=1)
        require(failure.count("status=5") == 10, label + failure)
    print("PASS direct, typed, multi-assembly, missing, ambiguous, mismatched and initializing targets")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--runtime", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--baseline", action="store_true")
    options = parser.parse_args()
    verify(options.hosts.resolve(), options.runtime.resolve(), options.out.resolve(), options.baseline)
