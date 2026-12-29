"""TASK-054 baseline for ArgumentNullException.ThrowIfNull(Object, String), Windows x64.

python -B tests/compat/bcl_audit/argument_null.py --hosts HOSTS --runtime FX --out NEW
Requires .NET 10 SDK, 10.0.14 runtime and both priority hosts. Use a new output directory.
Exit 0 verifies the legacy native dispatch and three distinct rejected external calls.
An unexpected success, diagnostic, sentinel, path or input change fails the baseline.
"""

import argparse
from collections import Counter
from pathlib import Path
import subprocess

from decimal_cases import PROJECT
from decimal_scale import INPUTS, capture, digest, table
from external_cases import build
from migration import require
from scalar_cases import framework, reference


DIRECT = ("NonNull", "NullCatch", "CallerExpression", "Names", "HResult", "Recover", "BoxAndEmpty", "Pointer")
# Distinguish the blocker at an object/string entry, ldstr in an ordinary library,
# and the nested MemberRef alone. The last case has no literals or constructors.
REJECTIONS = {
    "ForeignRef": ("Guard", "unbound external method"),
    "ForeignScalar": ("Scalar", "unsupported foreign literal"),
    "ForeignNested": ("Nested", "unsupported nested call"),
}
BRIDGE = r"""using System;
public static class Foreign
{
    public static void Guard(object value, string name) => ArgumentNullException.ThrowIfNull(value, name);
    public static int Scalar(int x)
    {
        ArgumentNullException.ThrowIfNull(x < 0 ? (object)null : "live", "foreign-scalar");
        return x;
    }
    public static int Nested(int x)
    {
        ArgumentNullException.ThrowIfNull((object)null, null);
        return x;
    }
}
"""
CLIENT = r"""using System;
public static class Entry
{
    public static int NonNull(int x)
    {
#pragma warning disable CA2264 // Keep the successful object branch observable in the dispatch trace.
        ArgumentNullException.ThrowIfNull(new object(), null);
#pragma warning restore CA2264
        return x;
    }
    public static int NullCatch(int x)
    {
        try { ArgumentNullException.ThrowIfNull((object)null, "item"); return 0; }
        catch (ArgumentNullException) { return 7; }
    }
    public static int CallerExpression(int x)
    {
        object payload = x < 0 ? null : new object();
        try { ArgumentNullException.ThrowIfNull(payload); return 1; }
        catch (ArgumentNullException e) { return e.ParamName == "payload" ? 2 : -1; }
    }
    public static int Names(int x)
    {
        string value = x == 0 ? null : x == 1 ? "" : x == -1 ? "参数" : x < 0 ? "a\0b" : "guard";
        try { ArgumentNullException.ThrowIfNull((object)null, value); return -1; }
        catch (ArgumentNullException e)
        {
            if (e.ParamName == null) return 10;
            if (e.ParamName == "") return 11;
            if (e.ParamName == "参数") return 12;
            if (e.ParamName == "a\0b") return 13;
            if (e.ParamName == "guard") return 14;
            return -2;
        }
    }
    public static int HResult(int x)
    {
        try { ArgumentNullException.ThrowIfNull((object)null, null); return -1; }
        catch (ArgumentException e) { return e.HResult; }
    }
    public static int ForeignRef(int x)
    {
        try { Foreign.Guard(x < 0 ? null : "live", "foreign-ref"); return x; }
        catch (ArgumentNullException e) { return e.ParamName == "foreign-ref" ? 18 : -1; }
    }
    public static int ForeignScalar(int x)
    {
        try { return Foreign.Scalar(x); }
        catch (ArgumentNullException e) { return e.ParamName == "foreign-scalar" ? 19 : -1; }
    }
    public static int Recover(int x)
    {
        int n = 0;
        try { ArgumentNullException.ThrowIfNull((object)null, "a"); }
        catch (ArgumentNullException e) { if (e.ParamName == "a") n += 1; }
        finally { n += 2; }
        ArgumentNullException.ThrowIfNull("ok", "b");
        return n;
    }
    public static int Escape(int x)
    {
        ArgumentNullException.ThrowIfNull(x < 0 ? (object)null : "live", "uncaught");
        return x;
    }
    public static unsafe int Pointer(int x)
    {
        int* p = stackalloc int[1];
        p[0] = x;
        ArgumentNullException.ThrowIfNull(p, "value");
        return p[0];
    }
    public static int ForeignNested(int x)
    {
        try { return Foreign.Nested(x); }
        catch (ArgumentNullException e) { return e.ParamName == null ? 20 : -1; }
    }
    public static int BoxAndEmpty(int x)
    {
#pragma warning disable CA2264 // Boxed zero must take the non-null branch.
        ArgumentNullException.ThrowIfNull((object)x, "boxed");
#pragma warning restore CA2264
        ArgumentNullException.ThrowIfNull("", "empty");
        return x;
    }

    private static void Site(Type owner, string name)
    {
        var method = owner.GetMethod(name);
        var il = method.GetMethodBody().GetILAsByteArray();
        // Only direct MemberRef calls in these fresh callers are relevant.
        for (int i = 0; i + 4 < il.Length; i++)
        {
            if (il[i] != 0x28 || il[i + 4] != 0x0A) continue;
            int token = BitConverter.ToInt32(il, i + 1);
            var target = method.Module.ResolveMethod(token);
            if (target.DeclaringType != typeof(Foreign) &&
                (target.DeclaringType != typeof(ArgumentNullException) || target.Name != "ThrowIfNull"))
                continue;
            string sig = Convert.ToHexString(method.Module.ResolveSignature(token));
            if (sig != Convert.ToHexString(target.Module.ResolveSignature(target.MetadataToken)))
                throw new Exception(name);
            Console.Error.WriteLine($"{name}\t{method.MetadataToken:X8}\tIL_{i:X4}\t{token:X8}\t" +
                $"{target.DeclaringType}::{target.Name}\t{target.MetadataToken:X8}\t{sig}");
        }
    }

    private static void Write(string name, Converter<int, int> method)
    {
        Site(typeof(Entry), name);
        Console.Write("Entry\t" + name);
        foreach (int x in new[] {0, 1, -1, int.MinValue, int.MaxValue})
        {
            try { Console.Write("\t" + method(x)); }
            catch (ArgumentNullException e) when (name == nameof(Escape) && x < 0 &&
                    e.GetType() == typeof(ArgumentNullException) && e.ParamName == "uncaught" &&
                    e.HResult == unchecked((int)0x80004003))
            {
                Console.Write("\t0"); // Host requires an integer. Verify status 6 independently.
                Console.Error.WriteLine($"escape\t{x}\t{e.GetType()}\t{e.ParamName}\t{e.HResult}");
            }
        }
        Console.WriteLine();
    }

    public static void Main()
    {
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14") throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        foreach (string name in new[] {"Guard", "Scalar", "Nested"}) Site(typeof(Foreign), name);
"""


def prepare(out, core):
    common = "<Platform>AnyCPU</Platform><PlatformTarget>AnyCPU</PlatformTarget>" + PROJECT
    bridge = build(out / "bridge", "NullBridge", BRIDGE, common)
    names = (*DIRECT, *REJECTIONS, "Escape")
    calls = "".join(f"        Write(nameof({n}), {n});\n" for n in names)
    project = "<OutputType>Exe</OutputType><AllowUnsafeBlocks>true</AllowUnsafeBlocks>" + common
    caller = build(out / "caller", "NullClient", CLIENT + calls + "    }\n}\n",
                   project + reference("NullBridge", "bridge"))
    require(digest(caller.with_name(bridge.name)) == digest(bridge), "bridge copy drift")
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                          capture_output=True, timeout=90)
    (out / "oracle.tsv").write_bytes(proc.stdout)
    if proc.returncode:
        (out / "oracle.log").write_bytes(proc.stderr)
    proc.check_returncode()
    path, *records = proc.stderr.decode("utf-8").splitlines()
    require(digest(Path(path)) == digest(core), "oracle loaded a different CoreLib")
    sites, escapes = {}, []
    for line in records:
        name, *fields = line.split("\t")
        if name == "escape":
            escapes.append(fields)
        else:
            sites.setdefault(name, []).append(fields)
    require(escapes == [[str(x), "System.ArgumentNullException", "uncaught", "-2147467261"]
                        for x in INPUTS if x < 0], "unexpected oracle exceptions")
    (out / "oracle.log").write_text("\n".join(records) + "\n", encoding="utf-8")
    rows = [line.split("\t") for line in proc.stdout.decode("ascii").splitlines()]
    require(len(rows) == len(names) and [r[1] for r in rows if len(r) == 7 and r[0] == "Entry"] == list(names),
            "unexpected oracle cases")
    oracle = {row[1]: list(map(int, row[2:])) for row in rows}
    require(oracle["Names"] == [10, 11, 12, 13, 14] and oracle["ForeignNested"] == [20] * 5,
            "oracle parameter boundary drift")
    require(set(sites) == set(names) | {"Guard", "Scalar", "Nested"}, "unexpected site inventory")
    for name, edges in sites.items():
        require(len(edges) == (2 if name in ("Recover", "BoxAndEmpty") else 1), name + " site count")
        if name in REJECTIONS:
            helper = REJECTIONS[name][0]
            target = ["Foreign::" + helper, sites[helper][0][0], "0002011C0E" if helper == "Guard" else "00010808"]
        else:
            token, sig = ("06000C9B", "0002010F010E") if name == "Pointer" else ("06000C99", "0002011C0E")
            target = ["System.ArgumentNullException::ThrowIfNull", token, sig]
        require(all(edge[3:] == target for edge in edges), name + " wrong declaration")
    return caller, bridge, oracle, sites


def verify_group(out, group, names, observed, traces, frames, sites, oracle):
    require(not frames and not (out / (group + ".managed.tsv")).read_bytes(), group + " managed path changed")
    log = (out / (group + ".priority_plain.log")).read_text(encoding="utf-8")
    diagnostics, expected_calls = [], Counter()
    for name in names:
        token, offset = sites[name][0][:2]
        if name not in REJECTIONS:
            for caller, il, operand, *_ in sites[name]:
                entry = "Entry::" + name
                expected_calls[entry, il, "28", operand, entry, caller] += 5
        for x, value in zip(INPUTS, oracle[name]):
            status, reason = 0, ""
            if name in REJECTIONS:
                status, reason = 5, REJECTIONS[name][1]
            elif name == "Escape" and x < 0:
                status, reason = 6, "System.ArgumentNullException"
            expected = (-(2**31) if value != -(2**31) else 2**31 - 1) if status else value
            require(observed[name, x] == (expected, status), f"{group}/{name}/{x} {observed[name, x]}")
            if status:
                diagnostics.append(f"  invoke: 0x{token} {offset}: {reason} [NullClient.dll!Entry.{name}]")
    require([line for line in log.splitlines() if line.startswith("  ")] == diagnostics,
            f"{group} first error changed, inspect raw logs")
    throws = sum(status == 6 for _, status in observed.values())
    require(f"exceptions={throws}\n" in log, group + " exception count")
    require(group != "foreign" or not traces, "execution before external rejection")
    calls = Counter()
    for i, row in enumerate(traces):
        if row[2] == "10075":
            require(i and row[3] == "00000000" and row[:2] == traces[i-1][:2] and
                    row[4:] == traces[i-1][4:], group + " wrong native handler")
            calls[tuple(traces[i-1])] += 1
    require(calls == expected_calls and all(traces.count(list(k)) == v for k, v in calls.items()),
            group + " missing or unexpected native dispatch")
    return sum(calls.values()), throws


def verify(hosts, runtime, out):
    fx = framework(runtime)
    out.mkdir(parents=True)
    sdk = subprocess.check_output(["dotnet", "--version"], cwd=out, timeout=30)
    (out / "sdk.txt").write_bytes(sdk)
    caller, bridge, oracle, sites = prepare(out, fx[1])
    files = [*fx, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe", caller, bridge,
             out / "oracle.tsv", out / "oracle.log", Path(__file__)]
    hashes = {path: digest(path) for path in files}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p.name}\n" for p, h in hashes.items()), encoding="ascii")
    summary = []
    for group, names, images in (("direct", DIRECT, fx), ("absent", DIRECT, []),
                                 ("foreign", tuple(REJECTIONS), [bridge, *fx]), ("escape", ("Escape",), fx)):
        observed, traces, frames = capture(hosts, images, out, caller, group, names, oracle)
        table(out / (group + ".results.tsv"), "entry input oracle_or_placeholder actual_or_sentinel status",
              ((n, x, v, *observed[n, x]) for n in names for x, v in zip(INPUTS, oracle[n])))
        native, throws = verify_group(out, group, names, observed, traces, frames, sites, oracle)
        rejected = sum(status == 5 for _, status in observed.values())
        summary.append((group, len(observed), rejected, throws, native, len(frames)))
    require(all(digest(p) == h for p, h in hashes.items()), "inputs changed during run")
    table(out / "summary.tsv", "group rows status5 status6 native_dispatches linked_roots", summary)
    print("PASS ThrowIfNull baseline: native object and pointer overloads, three external rejections, no linked hits")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("--hosts", "--runtime", "--out"):
        parser.add_argument(flag, type=Path, required=True)
    options = parser.parse_args()
    verify(options.hosts.resolve(), options.runtime.resolve(), options.out.resolve())

