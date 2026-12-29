"""TASK-030. User exceptions crossing two assembly boundaries.

python -B tests/compat/bcl_audit/foreign_custom.py --hosts HOSTS --runtime FX --out NEW
Windows x64, SDK 10.0.403 and Microsoft.NETCore.App 10.0.14.
"""
import argparse
import hashlib
from pathlib import Path
import subprocess

from external_cases import build
from foreign_cleanup import run_hosts
from migration import require
from scalar_cases import framework, reference


LEAF = """using System;
using System.Runtime.CompilerServices;

[System.Diagnostics.DebuggerStepThrough]
public static class Origin
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Raise(Exception error)
    {
        if (error == null) return 17;
        throw error;
    }
}"""

BRIDGE = """using System;

public static class Relay
{
    public static int Forward(Exception error)
    {
        try { return Origin.Raise(error); }
        catch (InvalidOperationException) { return 54; }
        catch (Exception seen)
        {
            if (seen != error) return -2;
            if (seen is ArgumentException) return 55;
            throw;
        }
    }

    public static Exception Recover(Exception error)
    {
        try { Origin.Raise(error); }
        catch (Exception caught) { return caught; }
        return null;
    }
}"""

APP = r"""using System;

public class General : Exception
{
    public General(string text) : base(text) { }
}
public sealed class Detailed : General
{
    public Detailed(string text) : base(text) { }
}
public sealed class Other : Exception
{
    public Other(string text) : base(text) { }
}

public sealed class Wrapped : Exception
{
    public Wrapped(string text, Exception inner) : base(text, inner) { }
}
public sealed class BadState : InvalidOperationException
{
    public BadState(string text) : base(text) { }
}
public sealed class BadArgument : ArgumentException
{
    public BadArgument(string text) : base(text) { }
}

public static class Entry
{
    public static int Run(int x)
    {
        Exception error = null;
        if (x == 0) error = new Detailed("detail");
        if (x == 1) error = new General("base");
        if (x == -1) error = new Other("other");
        if (x == int.MinValue) error = new Detailed("minimum");
        try { return Relay.Forward(error); }
        catch (Detailed seen)
        {
            if (seen != error || seen.Source != "Thrower" || seen.TargetSite.Name != "Raise") return -3;
            if (seen.Message == "minimum") return 41;
            return seen.Message == "detail" ? 11 : -4;
        }
        catch (General seen)
        {
            if (seen != error || seen.Source != "Thrower" || seen.TargetSite.Name != "Raise") return -5;
            return seen.Message == "base" ? 22 : -6;
        }
        catch (Exception seen)
        {
            if (seen != error || seen.Source != "Thrower" || seen.TargetSite.Name != "Raise") return -7;
            return seen.Message == "other" ? 33 : -8;
        }
    }

    public static int ThroughBase(int x)
    {
        Exception inner = new Detailed("inner");
        Exception error = inner;
        if (x == 1) error = new General("base");
        if (x == -1) error = new Wrapped("outer", inner);
        if (x == int.MinValue) error = new BadState("bad");
        if (x == int.MaxValue) error = new BadArgument("argument");
        try { return Relay.Forward(error); }
        catch (General seen)
        {
            if (seen != error || seen.Source != "Thrower" || seen.TargetSite.Name != "Raise") return -9;
            return seen is Detailed ? 51 : 52;
        }
        catch (Wrapped seen)
        {
            if (seen != error || seen.Source != "Thrower" || seen.TargetSite.Name != "Raise") return -10;
            if (seen.InnerException != inner || seen.InnerException.Message != "inner") return -11;
            return seen.Message == "outer" ? 53 : -12;
        }
        catch (Exception) { return -13; }
    }

    public static int Recover(int x)
    {
        Exception error = null;
        if (x == 0) error = new Detailed("one");
        if (x == 1) error = new General("two");
        if (x == -1) error = new Other("three");
        if (x == int.MinValue) error = new BadState("four");
        Exception caught = Relay.Recover(error);
        if (caught != error) return -14;
        if (caught == null) return 65;
        if (caught.Source != "Thrower" || caught.TargetSite.Name != "Raise") return -15;
        if (caught is Detailed) return 61;
        if (caught is General) return 62;
        if (caught is Other) return 63;
        return caught is BadState ? 64 : -16;
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14") throw new Exception();
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Entry\tRun\t" + string.Join("\t", Array.ConvertAll(inputs, Run)));
        Console.WriteLine("Entry\tThroughBase\t" + string.Join("\t", Array.ConvertAll(inputs, ThroughBase)));
        Console.WriteLine("Entry\tRecover\t" + string.Join("\t", Array.ConvertAll(inputs, Recover)));
    }
}"""


def prepare(out):
    out.mkdir(parents=True)
    props = "<LangVersion>14.0</LangVersion></PropertyGroup>"
    leaf = build(out / "leaf", "Thrower", LEAF, props)
    bridge = build(out / "bridge", "Transfer", BRIDGE, props + reference("Thrower", "leaf"))
    app = build(out / "app", "Observe", APP,
                "<OutputType>Exe</OutputType>" + props + reference("Transfer", "bridge"))
    for lib in (leaf, bridge):
        require(app.with_name(lib.name).read_bytes() == lib.read_bytes(), lib.name)
    oracle = subprocess.check_output(["dotnet", "exec", "--fx-version", "10.0.14", app], timeout=60)
    cases = out / "cases.tsv"
    cases.write_bytes(oracle)
    return leaf, bridge, app, cases


def check_events(out, app, bridge, leaf):
    expected = []
    for name, method, offset in (("Entry::Run", "06000007", "IL_0043"),
                                 ("Entry::ThroughBase", "06000008", "IL_0054")):
        forward = (name, app, method, offset, "0A000011", bridge, "06000001", "Relay::Forward")
        raise_ = (name, bridge, "06000001", "IL_0001", "0A00000C", leaf, "06000001", "Origin::Raise")
        fault = (name, leaf, "06000001", "IL_0007", "00000000", leaf, "06000001", "Origin::Raise")
        repeat = (name, bridge, "06000001", "IL_0026", "00000000", bridge, "06000001", "Relay::Forward")
        for i in range(5):
            expected.extend((forward + ("enter",), raise_ + ("enter",)))
            if name == "Entry::Run" and i == 4:
                expected.extend((raise_ + ("return",), forward + ("return",)))
                continue
            expected.extend((fault + ("throw",), raise_ + ("unwind",)))
            if name == "Entry::ThroughBase" and i >= 3:
                # Catch by InvalidOperationException, then isinst ArgumentException.
                expected.append(forward + ("return",))
            else:
                expected.extend((repeat + ("rethrow",), forward + ("unwind",)))
    name = "Entry::Recover"
    recover = (name, app, "06000009", "IL_0042", "0A000019", bridge, "06000002", "Relay::Recover")
    raise_ = (name, bridge, "06000002", "IL_0001", "0A00000C", leaf, "06000001", "Origin::Raise")
    fault = (name, leaf, "06000001", "IL_0007", "00000000", leaf, "06000001", "Origin::Raise")
    for caught in (True, True, True, True, False):
        expected.extend((recover + ("enter",), raise_ + ("enter",)))
        if caught:
            expected.extend((fault + ("throw",), raise_ + ("unwind",)))
        else:
            expected.append(raise_ + ("return",))
        expected.append(recover + ("return",))
    rows = (out / "managed.tsv").read_text(encoding="utf-8").splitlines()
    require([tuple(row.split("\t")) for row in rows] == expected, "wrong custom exception trace")


def check_rejections(plain, audit, leaf, bridge, app, fx, cases, out):
    # The reference and definition point to System.Exception at different
    # TypeRef RIDs. Copying one image's RID to the other is not a valid call.
    # Changing ldarg.1 to ldnull also invalidates a forwarding constructor.
    for name, path, before, after, reason, offsets in (
        ("wrong-reference", app, "05 00 01 08 12 35", "05 00 01 08 12 39",
         "unbound external method", ("0043", "0054")),
        ("wrong-definition", bridge, "05 00 01 08 12 39", "05 00 01 08 12 35",
         "missing managed method signature", ("0043", "0054")),
        ("wrong-constructor", app, "02 03 28 01 00 00 06 2A", "02 14 28 01 00 00 06 2A",
         "exception arguments not forwarded", ("000A", "0005")),
        ("wrong-return-reference", app, "06 00 01 12 35 12 35", "06 00 01 12 39 12 35",
         "unbound external method", ("0042",)),
        ("wrong-return-definition", bridge, "06 00 01 12 39 12 39", "06 00 01 12 35 12 39",
         "missing managed method signature", ("0042",)),
    ):
        folder = out / name
        folder.mkdir()
        data = path.read_bytes()
        old = bytes.fromhex(before)
        require(data.count(old) == 1, "unexpected signature or constructor")
        changed = folder / path.name
        changed.write_bytes(data.replace(old, bytes.fromhex(after)))
        images = [leaf, changed if path == bridge else bridge, *fx]
        # Exercise only the methods whose call or constructor changed.
        rows = cases.read_bytes().splitlines()
        methods = (9,) if len(offsets) == 1 else (7, 8)
        rejected = folder / "cases.tsv"
        rejected.write_bytes(b"".join(rows[i - 7] + b"\n" for i in methods))
        result = run_hosts(plain, audit, images, changed if path == app else app, rejected, folder)
        count = len(methods)
        expected = [f"NovaCLR priority methods={count} rows={5 * count} exceptions=0"]
        for row, token, offset in zip(rejected.read_bytes().decode().splitlines(), methods, offsets, strict=True):
            _, method, *values = row.split("\t")
            for x, value in zip((0, 1, -1, -2147483648, 2147483647), values, strict=True):
                expected.extend([f"Entry::{method} input={x} expected={value} actual=-2147483648 status=5",
                                 f"  invoke: 0x0600000{token} IL_{offset}: {reason} [Observe.dll!Entry.{method}]"])
        require(result == (1, expected), result)
        for label in ("managed", "dispatch"):
            require((folder / f"{label}.tsv").read_bytes() == b"", "entered rejected graph")


def run(hosts, runtime, out):
    fx = framework(runtime)
    plain, audit = (hosts / name for name in ("priority_plain.exe", "bcl_audit_host.exe"))
    leaf, bridge, app, cases = prepare(out)
    require(cases.read_bytes().splitlines() == [
        b"Entry\tRun\t11\t22\t33\t41\t17",
        b"Entry\tThroughBase\t51\t52\t53\t54\t55",
        b"Entry\tRecover\t61\t62\t63\t64\t65",
    ], "unexpected Microsoft reference output")
    hashes = {p: hashlib.sha256(p.read_bytes()).hexdigest()
              for p in (leaf, bridge, app, *fx, cases, plain, audit)}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p.name}\n" for p, h in hashes.items()), encoding="utf-8")
    result = run_hosts(plain, audit, [leaf, bridge, *fx], app, cases, out)
    require(result == (0, ["PASS Entry::Run 5", "PASS Entry::ThroughBase 5",
                           "PASS Entry::Recover 5", "NovaCLR priority methods=3 rows=15 exceptions=0"]), result)
    check_events(out, hashes[app], hashes[bridge], hashes[leaf])
    check_rejections(plain, audit, leaf, bridge, app, fx, cases, out)
    require(all(hashlib.sha256(p.read_bytes()).hexdigest() == h for p, h in hashes.items()), "input drift")
    print("PASS both hosts: 15 custom exception rows and 40 rejected signature or constructor rows")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    opt = parser.parse_args()
    run(opt.hosts.resolve(), opt.runtime.resolve(), opt.out.resolve())
