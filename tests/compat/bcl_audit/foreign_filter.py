"""Exercise caller and foreign filters with one freshly built dependency.

From the repository root, SDK 10.0.403, 10.0.14 and two Windows x64 hosts:
python -B tests/compat/bcl_audit/foreign_filter.py --hosts HOSTS --runtime FX --out NEW
Use --expect-unsupported only for the pre-change hosts to replay rejection before writes.
"""
import argparse
import csv
import hashlib
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[3]
sys.path[:0] = [str(ROOT / "tools/compat" / name) for name in ("bcl_audit", "coverage")]
from linked_events import LinkedFrame, parse_events

from external_cases import build
from migration import require
from scalar_cases import args, framework, reference

LIB = """using System;
namespace Guards;
public static class Probe
{
    public static int Absolute(int x) => Math.Abs(x);
    public static int Handled(int x)
    {
        try { return Math.Abs(x); }
        catch (OverflowException) { return 71; }
    }
    public static int Filter(int x)
    {
        try { return Math.Abs(x); }
        catch (OverflowException) when (x < 0) { return 71; }
    }
    public static int Miss(int x)
    {
        try { return Math.Abs(x); }
        catch (OverflowException) when (x > 0) { return -1; }
        catch (OverflowException) { return 72; }
    }
    public static int Fault(int x)
    {
        int attempts = 0;
        try { return Math.Abs(x); }
        catch (OverflowException) when (++attempts / (x - int.MinValue) > 0) { return -1; }
        catch (OverflowException) { return 72 + attempts; }
    }
    public static int Nested(int x)
    {
        try { return Math.Abs(x); }
        catch (OverflowException) when (Math.Abs(x + 1) > 0) { return 74; }
    }
    public static int Propagate(int x)
    {
        try { return Math.Abs(x); }
        catch (OverflowException) when (x < 0) { throw; }
    }
    public static int Explicit(int x)
    {
        int value = 0;
        try
        {
            if (x == int.MinValue) throw null;
            value = Math.Abs(x);
        }
        catch (NullReferenceException) when (x < 0) { value = 75; }
        finally { value++; }
        return value;
    }
}"""

APP = """using System;
using Guards;
public static class Entry
{
    private static int writes;
    public static int Before(int x)
    {
        writes++;
        return Probe.Handled(x);
    }
    public static int Read(int x) => writes;
    public static int Blocked(int x)
    {
        writes++;
        return Probe.Filter(x);
    }
    public static int After(int x)
    {
        try { return Probe.Absolute(x); }
        catch (DivideByZeroException) { return -1; }
        catch (OverflowException) when (x < 0) { return 71; }
    }
    public static int Miss(int x) => Probe.Miss(x);
    public static int Fault(int x) => Probe.Fault(x);
    public static int Nested(int x) => Probe.Nested(x);
    public static int Propagate(int x)
    {
        try { return Probe.Propagate(x); }
        catch (OverflowException) { return 75; }
    }
    public static int Explicit(int x) => Probe.Explicit(x);

    private static void Write(string type, string name, Converter<int, int> fn)
    {
        int[] values = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine(type + "\\t" + name + "\\t" + string.Join("\\t", Array.ConvertAll(values, fn)));
    }
    public static void Main()
    {
        var body = typeof(Probe).GetMethod("Filter").GetMethodBody();
        var il = body.GetILAsByteArray();
        int at = Array.IndexOf(il, (byte)0x75, body.ExceptionHandlingClauses[0].FilterOffset);
        int token = BitConverter.ToInt32(il, at + 1);
        var foreign = typeof(Probe).Module.ResolveType(token);
        var caller = typeof(Entry).Module.ResolveType(token);
        if (at < 0 || token != 0x0100000E || foreign != typeof(OverflowException) ||
            caller != typeof(DivideByZeroException) ||
            typeof(Probe).Module.ResolveType(0x0100000F) != typeof(Math))
            throw new Exception("Missing isinst token collision");
        Console.Error.WriteLine($"{token:X8} GuardLib={foreign} Caller={caller}");
        Write("Guards.Probe", "Filter", Probe.Filter);
        Write("Entry", "Before", Before);
        Write("Entry", "Read", Read);
        Write("Entry", "Blocked", Blocked);
        Write("Entry", "Read", Read);
        Write("Entry", "Miss", Miss);
        Write("Entry", "Fault", Fault);
        Write("Entry", "Nested", Nested);
        Write("Entry", "Propagate", Propagate);
        Write("Entry", "Explicit", Explicit);
        Write("Entry", "After", After);
    }
}"""


def prepare(out, rejected=False):
    out.mkdir(parents=True)
    settings = "<LangVersion>14.0</LangVersion></PropertyGroup>"
    lib = build(out / "lib", "GuardLib", LIB, settings)
    app = build(out / "app", "Caller", APP, "<OutputType>Exe</OutputType>" + settings
                + reference("GuardLib", "lib"))
    require(app.with_name(lib.name).read_bytes() == lib.read_bytes(), "oracle library mismatch")
    with (out / "collision.log").open("wb") as diagnostic:
        oracle = subprocess.check_output(["dotnet", "exec", "--fx-version", "10.0.14", app],
                                         timeout=60, stderr=diagnostic)
    (out / "oracle.tsv").write_bytes(oracle)
    local, *entries = oracle.splitlines(keepends=True)
    before, read, blocked, updated, *cases, after = entries
    require([v.split(b"\t")[1].decode() for v in (local, *entries)]
            == ["Filter", "Before", "Read", "Blocked", "Read", "Miss", "Fault",
                "Nested", "Propagate", "Explicit", "After"], "oracle order")
    require(len({v.split(b"\t", 2)[2] for v in (local, before, blocked, after)}) == 1, "oracle cases")
    require(read.split()[2:] == [b"5"] * 5, "missing control writes")
    require(updated.split()[2:] == [b"10"] * 5, "missing filter writes")
    require([v.split()[5] for v in cases] == [b"72", b"73", b"74", b"75", b"76"],
            "oracle did not enter the intended handlers")
    (out / "local.tsv").write_bytes(local)
    # The pre-change plan must reject all five calls before writes++.
    (out / "foreign.tsv").write_bytes(before + read + blocked + read + after
                                      if rejected else b"".join(entries))
    return lib, app, blocked.decode("utf-8").split()[2:]


def check_log(name, status, raw, expected, rejected=False):
    log = raw.decode("utf-8").splitlines()
    if name == "local":
        require(status == 0 and log == ["PASS Guards.Probe::Filter 5",
                                        "NovaCLR priority methods=1 rows=5 exceptions=0"], log)
        return
    if not rejected:
        order = ["Before", "Read", "Blocked", "Read", "Miss", "Fault", "Nested",
                 "Propagate", "Explicit", "After"]
        want = [f"PASS Entry::{method} 5" for method in order]
        want.append("NovaCLR priority methods=10 rows=50 exceptions=0")
        require(status == 0 and log == want, log)
        return
    want = ["PASS Entry::Before 5", "PASS Entry::Read 5", "PASS Entry::Read 5",
            "PASS Entry::After 5", "NovaCLR priority methods=5 rows=25 exceptions=0"]
    inputs = (0, 1, -1, -2147483648, 2147483647)
    for x, value in zip(inputs, expected, strict=True):
        code = 3 if name == "orphan" else 5
        want.append(f"Entry::Blocked input={x} expected={value} actual=-2147483648 status={code}")
        if name == "orphan":
            want.append("  invoke: 0x06000003 IL_000B: orphaned external endfilter "
                        "[GuardLib.dll!Guards.Probe.Filter]")
        elif name == "invalid":
            want.append("  invoke: 0x06000003 IL_0009: unsupported foreign exception type "
                        "[GuardLib.dll!Guards.Probe.Filter]")
        else:
            want.append("  invoke: 0x06000003 IL_000D: foreign filter requires type projection "
                        "[Caller.dll!Entry.Blocked]")
    require(status == 1 and log == want, log)


def check_events(name, dispatch, managed, source, lib, core, rejected=False):
    with dispatch.open(encoding="utf-8") as stream:
        sites = [tuple(row) for row in csv.reader(stream, delimiter="\t")]
    with managed.open(encoding="utf-8") as stream:
        rows = list(csv.reader(stream, delimiter="\t"))
    roots = list(parse_events(rows))
    expected = [("Guards.Probe::Filter", core, "System.Math::Abs")]
    if name != "local":
        expected = [("Entry::Before", lib, "Guards.Probe::Handled")]
        if not rejected:
            expected.append(("Entry::Blocked", lib, "Guards.Probe::Filter"))
            for method in ("Miss", "Fault", "Nested", "Propagate", "Explicit"):
                expected.append((f"Entry::{method}", lib, f"Guards.Probe::{method}"))
        expected.append(("Entry::After", lib, "Guards.Probe::Absolute"))
    expected_sites = []
    # The nested predicate calls Abs on the suspended foreign frame. parse_events
    # yields this independent root immediately before its interrupted root.
    if name == "foreign" and not rejected:
        require(len(roots) == 5 * len(expected) + 1, "missing or extra filter root")
        position = next(i for i, case in enumerate(expected) if case[0] == "Entry::Nested")
        nested = roots.pop(5 * position + 3)
        require(isinstance(nested, LinkedFrame) and nested.outcome == "return" and not nested.children
                and nested.row == ("Entry::Nested", lib, "06000006", "IL_0019", "0A00000C",
                                   core, "06000632", "System.Math::Abs"),
                "wrong filter reentry")
    require(len(roots) == 5 * len(expected), "wrong root count")
    expected_search = []
    for i, root in enumerate(roots):
        entry, image, method = expected[i // 5]
        require(isinstance(root, LinkedFrame) and root.row[0:2] == (entry, source)
                and root.row[5] == image and root.row[7] == method, "wrong root")
        overflow = i % 5 == 3
        explicit = overflow and entry == "Entry::Explicit"
        outcome = "unwind" if overflow and entry in (
            "Guards.Probe::Filter", "Entry::After", "Entry::Propagate") else "return"
        require(root.outcome == outcome, "wrong return or unwind")
        if name != "local":
            rethrows = overflow and entry == "Entry::Propagate"
            require(len(root.children) == (2 if rethrows else 1), "missing or extra child")
            if i == 5 or (i == 10 and not rejected):
                read = ("Entry::Read", "IL_0000", "7E", "04000001", "Entry::Read", "06000002")
                expected_sites.extend([read] * (10 if rejected else 5))
            if entry in ("Entry::Before", "Entry::Blocked"):
                owner = "06000001" if entry == "Entry::Before" else "06000003"
                expected_sites.extend([
                    (entry, "IL_0000", "7E", "04000001", entry, owner),
                    (entry, "IL_0007", "80", "04000001", entry, owner),
                ])
        if not explicit:
            absolute = root if name == "local" else root.children[0]
            require(isinstance(absolute, LinkedFrame)
                    and absolute.row[5:] == (core, "06000632", "System.Math::Abs")
                    and absolute.outcome == ("unwind" if overflow else "return"), "wrong Math.Abs")
        _, _, caller, location, operand, _, token, _ = root.row
        expected_sites.append((entry, location, "28", operand, entry, caller))
        code = "20001" if outcome == "unwind" else "20000"
        expected_sites.append((method, location, code, token, entry, caller))
        site = (entry, core, "06000639", "IL_000A", "00000000",
                core, "06000639", "System.Math::ThrowNegateTwosCompOverflow")
        if explicit:
            site = (entry, lib, token, "IL_000B", "00000000", lib, token, method)
        throws = [e.row for e in root.events() if e.event == "throw"]
        require(throws == ([site] if overflow else []), "wrong overflow source")
        if overflow:
            kinds = ["throw"] if entry == "Entry::Before" else ["throw", "suspend", "resume"]
            expected_search.extend(site + (kind,) for kind in kinds)
            if entry == "Entry::Propagate":
                expected_search.append((entry, lib, token, "IL_0020", "00000000",
                                        lib, token, method, "rethrow"))
    require(sites == expected_sites, "wrong field access, call or dispatch outcome")
    # The call tree removes suspend/resume. Check both markers on the raw stream.
    search = [tuple(row) for row in rows if row[-1] in ("throw", "suspend", "resume", "rethrow")]
    require(search == expected_search, "wrong filter search")


def run(hosts, runtime, out, rejected=False):
    fx = framework(runtime)
    lib, app, expected = prepare(out, rejected)
    plain, audit = (hosts / n for n in ("priority_plain.exe", "bcl_audit_host.exe"))
    files = [lib, app, *fx, plain, audit, out / "oracle.tsv", out / "collision.log",
             out / "local.tsv", out / "foreign.tsv"]
    suites = [("local", lib, fx), ("foreign", app, [lib, *fx])]
    if not rejected:
        # Mutate only Filter. First replace the isinst operand with System.Math.
        # Then separately jump over an orphaned endfilter in the same byte range.
        data = lib.read_bytes()
        original = bytes.fromhex("DE 1C 75 0E 00 00 01")
        require(data.count(original) == 1, "ambiguous Filter mutation")
        before, read, blocked, *_, after = (out / "foreign.tsv").read_bytes().splitlines(keepends=True)
        (out / "invalid.tsv").write_bytes(before + read + blocked + read + after)
        files.append(out / "invalid.tsv")
        for label, patch in (("invalid", "DE 1C 75 0F 00 00 01"), ("orphan", "DE 1C 2B 03 FE 11 00")):
            invalid = out / label / lib.name
            invalid.parent.mkdir()
            invalid.write_bytes(data.replace(original, bytes.fromhex(patch)))
            files.append(invalid)
            suites.append((label, app, [invalid, *fx]))
    digests = {f: hashlib.sha256(f.read_bytes()).hexdigest() for f in files}
    (out / "inputs.sha256").write_text("".join(
        f"{h}  {f.relative_to(out).as_posix() if f.is_relative_to(out) else f.name}\n"
        for f, h in digests.items()), encoding="utf-8")
    for name, entry, deps in suites:
        trace = [out / f"{name}.{kind}.tsv" for kind in ("dispatch", "managed")]
        results = []
        for host in (plain, audit):
            extra = trace if host == audit else []
            cases = out / ("invalid.tsv" if name == "orphan" else f"{name}.tsv")
            result = subprocess.run([host, *args(deps), entry, cases, *extra],
                                    capture_output=True, timeout=90)
            log = result.stdout + result.stderr
            (out / f"{name}.{host.stem}.log").write_bytes(log)
            results.append((result.returncode, log))
        require(results[0] == results[1], f"{name} plain and audit differ")
        refusal = rejected or name in ("invalid", "orphan")
        check_log(name, *results[0], expected, refusal)
        check_events(name, *trace, digests[entry], digests[deps[0]], digests[fx[1]], refusal)
    require(all(hashlib.sha256(f.read_bytes()).hexdigest() == h for f, h in digests.items()), "input drift")
    if rejected:
        print("PASS both hosts: 5 local, 5 foreign catch, 5 foreign filter refusals, "
              "10 unchanged reads, 5 caller filter recoveries")
    else:
        print("PASS both hosts: 5 local, 5 foreign catch, 30 foreign filter cases, "
              "10 reads around writes, 5 caller filter recoveries, 50 invalid-image controls")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for item in ("hosts", "runtime", "out"):
        parser.add_argument("--" + item, type=Path, required=True)
    parser.add_argument("--expect-unsupported", action="store_true")
    opt = parser.parse_args()
    run(opt.hosts.resolve(), opt.runtime.resolve(), opt.out.resolve(), opt.expect_unsupported)
