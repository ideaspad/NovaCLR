"""Check filters during returns, replacement and rethrow across three images.

python -B tests/compat/bcl_audit/foreign_cleanup.py --hosts HOSTS --runtime FX --out NEW
Use the Windows x64 plain and audit hosts with .NET 10.0.14 and SDK 10.0.403.
Output must be a fresh directory. Exit 0 means both hosts match the oracle,
reject the unsupported array local and emit the expected audit events.
"""
import argparse
import hashlib
from itertools import zip_longest
from pathlib import Path
import subprocess

from external_cases import build
from migration import require
from scalar_cases import args, framework, reference


LEAF = """using System;

public static class Inner
{
    public static int Run(int x, ref int trace)
    {
        try
        {
            trace = trace * 10 + 1;
            if (x < 0) throw null;
            return x;
        }
        finally
        {
            trace = trace * 10 + 4;
            if (x == 0 || x == -1) throw null;
            if (x == 1) trace += 1 / (x - 1);
        }
    }

    public static int Decide(int x, ref int trace)
    {
        trace = trace * 10 + 2;
        return 1 / unchecked(x - int.MinValue) + (x == 0 ? 1 : 0);
    }

    public static int Note(int digit, ref int trace)
    {
        trace = trace * 10 + digit;
        return digit;
    }

    public static int Nested(int x, ref int trace)
    {
        try
        {
            trace = trace * 10 + 1;
            if (x <= 0) throw null;
            return x;
        }
        catch (NullReferenceException)
        {
            trace = trace * 10 + 2;
            throw;
        }
        finally
        {
            trace = trace * 10 + 4;
            if (x == -1) trace += 1 / (x + 1);
            if (x == 1) throw null;
        }
    }
}"""

BRIDGE = """using System;

public static class Relay
{
    public static int Run(int x, ref int trace)
    {
        try { return Inner.Run(x, ref trace); }
        catch (NullReferenceException) when (Inner.Decide(x, ref trace) > 0)
        {
            trace = trace * 10 + 5;
            throw;
        }
        finally { trace = trace * 10 + 7; }
    }

    public static int Nested(int x, ref int trace)
    {
        try { return Inner.Nested(x, ref trace); }
        catch (NullReferenceException)
        {
            trace = trace * 10 + 5;
            try { throw; }
            finally
            {
                trace = trace * 10 + 7;
                if (x == int.MinValue) trace += 1 / unchecked(x - int.MinValue);
            }
        }
        finally { trace = trace * 10 + 8; }
    }

    public static int Identity(int x, ref int trace)
    {
        Exception first = null;
        try { return Inner.Run(x, ref trace); }
        catch (Exception e) when ((first ??= e) != null && Inner.Decide(x, ref trace) >= 0)
        {
            trace = trace * 10 + (first == e ? 3 : 5);
            try { throw; }
            finally
            {
                trace = trace * 10 + 7;
                if (x == 0 || x == -1) throw first;
            }
        }
        finally { trace = trace * 10 + 8; }
    }
}"""

APP = r"""using System;

public static class Entry
{
    public static int Run(int x)
    {
        int trace = 0;
        Exception first = null;
        try { Relay.Run(x, ref trace); }
        catch (NullReferenceException e) when ((first ??= e) != null && Inner.Note(6, ref trace) > 0)
        {
            trace = trace * 10 + (first == e ? 8 : 9);
        }
        catch (DivideByZeroException) when (Inner.Note(3, ref trace) > 0)
        {
            trace = trace * 10 + 8;
        }
        finally { trace *= 10; }
        return trace;
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14") throw new Exception();
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Entry\tRun\t" + string.Join("\t", Array.ConvertAll(inputs, Run)));
        Console.WriteLine("Entry\tNested\t" + string.Join("\t", Array.ConvertAll(inputs, Nested)));
        Console.WriteLine("Entry\tIdentity\t" + string.Join("\t", Array.ConvertAll(inputs, Identity)));
    }

    public static int Nested(int x)
    {
        int trace = 0;
        try { Relay.Nested(x, ref trace); }
        catch (NullReferenceException) when (Inner.Note(6, ref trace) > 0)
        {
            trace = trace * 10 + 9;
        }
        catch (DivideByZeroException) when (Inner.Note(6, ref trace) > 0)
        {
            trace = trace * 10 + 3;
        }
        finally { trace *= 10; }
        return trace;
    }

    public static int Identity(int x)
    {
        int trace = 0;
        Exception first = null;
        try { Relay.Identity(x, ref trace); }
        catch (Exception e) when ((first ??= e) != null && Inner.Note(6, ref trace) > 0)
        {
            trace = trace * 10 + (first == e ? 1 : 9);
        }
        return trace;
    }
}"""


# A filter can call Inner.Note during each search. Record which filter
# ran, including type misses that suspend the search without calling Note.
def check_events(out, app, bridge, leaf):
    entry = "Entry::Run"
    run = "06000001"
    relay = (entry, app, run, "IL_0007", "0A00000D", bridge, run, "Relay::Run")
    inner = (entry, bridge, run, "IL_0002", "0A00000C", leaf, run, "Inner::Run")
    decide = (entry, bridge, run, "IL_0019", "0A00000D", leaf, "06000002", "Inner::Decide")
    events, dispatch = [], []

    def call(edge, event):
        events.append(edge + (event,))
        if edge[1] == app:
            if event == "enter":
                dispatch.append((entry, edge[3], "28", edge[4], entry, run))
            else:
                code = "20000" if event == "return" else "20001"
                dispatch.append((edge[7], edge[3], code, edge[6], entry, run))

    def fault(edge, il, kind="throw"):
        image, token, name = edge[5:]
        site = (entry, image, token, il, "00000000", image, token, name)
        events.append(site + (kind,))
        return site

    def search(site, predicate=None, fails=False):
        events.append(site + ("suspend",))
        if predicate:
            call(predicate, "enter")
            if fails:
                fault(predicate, "IL_0011")
            call(predicate, "unwind" if fails else "return")
        events.append(site + ("resume",))

    def caller(site, offset="IL_0029"):
        search(site, (entry, app, run, offset, "0A00000E", leaf, "06000003", "Inner::Note"))

    for x in (0, 1, -1, -2147483648, 2147483647):
        call(relay, "enter")
        call(inner, "enter")
        if x < 0:
            site = fault(inner, "IL_000E")
            search(site, decide, fails=x == -2147483648)
            caller(site)
        if x in (0, -1):
            site = fault(inner, "IL_0024")
            search(site, decide)
            if x == -1:
                caller(site)
        if x == 1:
            site = fault(inner, "IL_0030")
            search(site)  # Relay rejects DivideByZeroException.
            search(site)  # Entry's first filter also rejects it.
            caller(site, "IL_005B")
        outcome = "return" if x > 1 else "unwind"
        call(inner, outcome)
        if x == 0:
            caller(fault(relay, "IL_0030", "rethrow"))
        call(relay, outcome)

    entry = "Entry::Nested"
    run = "06000003"
    relay = (entry, app, run, "IL_0005", "0A000019", bridge, "06000002", "Relay::Nested")
    inner = (entry, bridge, "06000002", "IL_0002", "0A00000E", leaf, "06000004", "Inner::Nested")

    def replacement(edge, offset):
        site = fault(edge, offset)
        search(site)  # Entry's NullReferenceException filter rejects the new exception.
        caller(site, "IL_0045")

    for x in (0, 1, -1, -2147483648, 2147483647):
        call(relay, "enter")
        call(inner, "enter")
        if x <= 0:
            fault(inner, "IL_000E")
            fault(inner, "IL_001D", "rethrow")
        if x == -1:
            replacement(inner, "IL_0033")
        if x == 1:
            fault(inner, "IL_003B")
        outcome = "return" if x > 1 else "unwind"
        call(inner, outcome)
        if x in (0, 1, -2147483648):
            caller(fault(relay, "IL_0014", "rethrow"), "IL_001D")
            if x == -2147483648:
                replacement(relay, "IL_0032")
        call(relay, outcome)

    entry = "Entry::Identity"
    run = "06000004"
    relay = (entry, app, run, "IL_0007", "0A00001A", bridge, "06000003", "Relay::Identity")
    inner = (entry, bridge, "06000003", "IL_0004", "0A00000C", leaf, "06000001", "Inner::Run")
    decide = (entry, bridge, "06000003", "IL_0025", "0A00000D", leaf, "06000002", "Inner::Decide")
    for x in (0, 1, -1, -2147483648, 2147483647):
        call(relay, "enter")
        call(inner, "enter")
        if x < 0:
            site = fault(inner, "IL_000E")
            search(site, decide, fails=x == -2147483648)
            if x == -2147483648:
                caller(site)
        if x in (0, -1, 1):
            search(fault(inner, "IL_0030" if x == 1 else "IL_0024"), decide)
        outcome = "return" if x > 1 else "unwind"
        call(inner, outcome)
        if x in (0, -1, 1):
            caller(fault(relay, "IL_0049", "rethrow"))
            if x != 1:
                caller(fault(relay, "IL_005C"))
        call(relay, outcome)

    for label, expected in (("managed", events), ("dispatch", dispatch)):
        rows = (out / f"{label}.tsv").read_text(encoding="utf-8").splitlines()
        actual = (tuple(row.split("\t")) for row in rows)
        for index, (got, want) in enumerate(zip_longest(actual, expected), start=1):
            if got != want:
                raise ValueError(f"{label} row {index}: got {got}, expected {want}")


def run_hosts(plain, audit, images, app, cases, out):
    results = []
    for host in (plain, audit):
        traces = [out / "dispatch.tsv", out / "managed.tsv"] if host == audit else []
        proc = subprocess.run([host, *args(images), app, cases, *traces],
                              capture_output=True, timeout=90)
        raw = proc.stdout + proc.stderr
        (out / f"{host.stem}.log").write_bytes(raw)
        results.append((proc.returncode, raw.decode().splitlines()))
    require(results[0] == results[1], "hosts differ")
    return results[0]


def check_array_local(plain, audit, leaf, bridge, fx, app, identity, out):
    # Relay.Identity has locals (Exception, int, Exception). Keep the
    # signature length and all tokens intact, changing V_0 to int[].
    out.mkdir()
    blob = bytes.fromhex("07 07 03 12 3D 08 12 3D")
    data = bridge.read_bytes()
    require(data.count(blob) == 1, "unexpected Relay.Identity local signature")
    invalid = out / bridge.name
    invalid.write_bytes(data.replace(blob, bytes.fromhex("07 07 03 1D 08 08 12 3D")))
    cases = out / "cases.tsv"
    cases.write_bytes(identity + b"\n")
    result = run_hosts(plain, audit, [leaf, invalid, *fx], app, cases, out)
    expected = ["NovaCLR priority methods=1 rows=5 exceptions=0"]
    inputs = (0, 1, -1, -2147483648, 2147483647)
    for x, value in zip(inputs, identity.decode().split("\t")[2:], strict=True):
        expected.extend([f"Entry::Identity input={x} expected={value} actual=-2147483648 status=5",
                         "  invoke: 0x06000004 IL_0007: unsupported external local [Cleanup.dll!Entry.Identity]"])
    require(result == (1, expected), result)
    for name in ("managed.tsv", "dispatch.tsv"):
        require((out / name).read_bytes() == b"", "entered an invalid graph")


def run(hosts, runtime, out):
    fx = framework(runtime)
    out.mkdir(parents=True)
    props = "<LangVersion>14.0</LangVersion></PropertyGroup>"
    leaf = build(out / "leaf", "CleanupInner", LEAF, props)
    bridge = build(out / "bridge", "CleanupRelay", BRIDGE, props + reference("CleanupInner", "leaf"))
    exe = "<OutputType>Exe</OutputType>" + props
    app = build(out / "app", "Cleanup", APP, exe + reference("CleanupRelay", "bridge"))
    # The same method bodies compiled into one module must not need a
    # projected exception local or enter the linked-call graph.
    local_source = "\n".join((LEAF, BRIDGE.removeprefix("using System;"), APP.removeprefix("using System;")))
    local = build(out / "local", "CleanupLocal", local_source, exe)
    for lib in (leaf, bridge):
        require(app.with_name(lib.name).read_bytes() == lib.read_bytes(), lib.name)
    oracle = subprocess.check_output(["dotnet", "exec", "--fx-version", "10.0.14", app], timeout=60)
    local_oracle = subprocess.check_output(["dotnet", "exec", "--fx-version", "10.0.14", local], timeout=60)
    require(local_oracle == oracle, "local and cross-image oracle paths differ")
    cases = out / "cases.tsv"
    cases.write_bytes(oracle)
    # 0 and 1 first return normally, then throw in finally. -1 starts
    # another search for a different instance of the same exception type.
    # int.MinValue faults in a predicate. int.MaxValue returns normally.
    # Nested rethrows twice on 0. The inner cleanup replaces the first
    # rethrow on -1. The relay cleanup replaces the second on int.MinValue,
    # so both filters run before the outermost relay cleanup.
    # Identity stores the first exception in each image. On -1 the leaf
    # replaces it, then Relay explicitly throws its saved first reference.
    # Relay sees different references (5), as does Entry (9). On 0 the
    # same two throw sites run with one object throughout (3 and 1).
    require(oracle.splitlines() == [
        b"Entry\tRun\t14256780\t143780\t126426790\t1264780\t1470",
        b"Entry\tNested\t124567890\t14567890\t1246830\t1245676830\t1480",
        b"Entry\tIdentity\t142367681\t14236781\t1242567689\t126481\t148",
    ], oracle)
    plain, audit = (hosts / name for name in ("priority_plain.exe", "bcl_audit_host.exe"))
    digests = {f: hashlib.sha256(f.read_bytes()).hexdigest()
               for f in (app, bridge, leaf, local, *fx, cases, plain, audit)}
    (out / "inputs.sha256").write_text("".join(
        f"{h}  {f.name}\n" for f, h in digests.items()), encoding="utf-8")
    result = run_hosts(plain, audit, [leaf, bridge, *fx], app, cases, out)
    require(result == (0, ["PASS Entry::Run 5", "PASS Entry::Nested 5", "PASS Entry::Identity 5",
                           "NovaCLR priority methods=3 rows=15 exceptions=0"]), result)
    check_events(out, digests[app], digests[bridge], digests[leaf])
    local_result = run_hosts(plain, audit, fx, local, cases, out / "local")
    require(local_result == result, local_result)
    require((out / "local/managed.tsv").read_bytes() == b"", "linked call in local control")
    check_array_local(plain, audit, leaf, bridge, fx, app, oracle.splitlines()[-1], out / "array")
    require(all(hashlib.sha256(f.read_bytes()).hexdigest() == h for f, h in digests.items()),
            "inputs changed during run")
    print("PASS both hosts: 15 cross-image, 15 local paths against .NET 10.0.14, 5 rejected array locals")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("hosts", "runtime", "out"):
        parser.add_argument("--" + option, type=Path, required=True)
    options = parser.parse_args()
    run(options.hosts.resolve(), options.runtime.resolve(), options.out.resolve())

