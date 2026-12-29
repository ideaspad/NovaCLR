"""TASK-030. Inspect the same exception before and after cross-image unwind.

python -B tests/compat/bcl_audit/foreign_frame.py --hosts HOSTS --runtime FX --out NEW
Windows x64, .NET 10.0.14, SDK 10.0.403. Failure exits nonzero.
"""
import argparse
import hashlib
from pathlib import Path
import subprocess

from external_cases import build
from foreign_cleanup import run_hosts
from migration import require
from foreign_string_events import CONTAINS, EQUAL, UNEQUAL, checked_events
from scalar_cases import framework, reference


LEAF = """using System.Runtime.CompilerServices;

public static class Origin
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Raise(int x)
    {
        if (x == int.MaxValue) return 17;
        throw null;
    }
}"""

BRIDGE = """public static class Transfer
{
    public static int Forward(int x, ref int path)
    {
        try { return Origin.Raise(x); }
        finally { path = path * 10 + 2; }
    }
}"""

APP = r"""using System;
using System.Diagnostics;

public static class Entry
{
    private static bool Inspect(Exception e, int x, ref int path)
    {
        var trace = new StackTrace(e);
        if (trace.FrameCount != 3 || trace.GetFrame(3) != null) path += 100;
        else if (trace.GetFrame(0).GetMethod().Name != "Raise" ||
                 trace.GetFrame(1).GetMethod().Name != "Forward" ||
                 trace.GetFrame(2).GetMethod().Name != "Gate") path += 200;
        // The JIT reports the start of each expression. The interpreter
        // reports the faulting instruction within that same expression.
        else if (!trace.GetFrame(0).HasILOffset() || trace.GetFrame(0).GetILOffset() < 11 ||
                 trace.GetFrame(0).GetILOffset() > 12 ||
                 !trace.GetFrame(1).HasILOffset() || trace.GetFrame(1).GetILOffset() < 0 ||
                 trace.GetFrame(1).GetILOffset() > 1 ||
                 !trace.GetFrame(2).HasILOffset() || trace.GetFrame(2).GetILOffset() < 0 ||
                 trace.GetFrame(2).GetILOffset() > 2) path += 300;
        if (x != int.MinValue && (e.TargetSite.Name != "Raise" || e.Source != "Origin")) path += 400;
        path = path * 10 + 1;
        return x != -1;
    }

    private static int Gate(int x, ref int path)
    {
        try { return Transfer.Forward(x, ref path); }
        catch (Exception e) when (Inspect(e, x, ref path))
        {
            path = path * 10 + 3;
            // Compare a deliberate stack reset with IL rethrow.
            Exception same = e;
            if (x == 1 || x == int.MinValue) throw same;
            throw;
        }
    }

    public static int Run(int x)
    {
        int path = 0;
        try { int result = Gate(x, ref path); path = path * 100 + result; }
        catch (Exception e)
        {
            var trace = new StackTrace(e);
            bool reset = x == 1 || x == int.MinValue;
            int count = reset ? 2 : 4;
            if (trace.FrameCount != count || trace.GetFrame(count) != null) return -1;
            if (trace.GetFrame(0).GetMethod().Name != (reset ? "Gate" : "Raise")) return -2;
            if (trace.GetFrame(count - 1).GetMethod().Name != "Run") return -3;
            if (!reset && trace.GetFrame(1).GetMethod().Name != "Forward") return -4;
            var tail = new StackTrace(e, count - 2);
            if (tail.FrameCount != 2 || tail.GetFrame(0).GetMethod().Name != "Gate") return -5;
            if (!tail.GetFrame(0).HasILOffset() || !tail.GetFrame(1).HasILOffset() ||
                tail.GetFrame(0).GetILOffset() != trace.GetFrame(count - 2).GetILOffset()) return -6;
            if (reset && tail.GetFrame(0).GetILOffset() <= 2) return -7;
            if (!reset && tail.GetFrame(0).GetILOffset() > 2) return -8;
            path = path * 10 + (e.TargetSite.Name == "Raise" ? 6 : e.TargetSite.Name == "Gate" ? 7 : 0);
            path = path * 10 + (e.Source == "Origin" ? 8 : e.Source == "Observe" ? 9 : 0);
        }
        return path;
    }

    public static int Dispatch(int x)
    {
        int path = 0;
        try
        {
            try { return Transfer.Forward(x, ref path); }
            catch (Exception e)
            {
                if (x == 0 && e.Source != "Origin") return -11;
                if (x == 1 && e.TargetSite.Name != "Raise") return -12;
                if (x == -1) e.Source = "Changed";
                System.Runtime.ExceptionServices.ExceptionDispatchInfo.Capture(e).Throw();
                throw;
            }
        }
        catch (Exception e)
        {
            if (e.TargetSite.Name != "Raise") return -13;
            if (!e.StackTrace.Contains("Transfer.Forward(Int32 x, Int32& path)")) return -14;
            return path * 10 + (e.Source == "Origin" ? 1 : e.Source == "Changed" ? 2 : 3);
        }
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14") throw new Exception();
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Entry\tRun\t" + string.Join("\t", Array.ConvertAll(inputs, Run)));
        Console.WriteLine("Entry\tDispatch\t" + string.Join("\t", Array.ConvertAll(inputs, Dispatch)));
    }
}"""


def prepare(out):
    out.mkdir(parents=True)
    props = "<LangVersion>14.0</LangVersion></PropertyGroup>"
    leaf = build(out / "leaf", "Origin", LEAF, props)
    bridge = build(out / "bridge", "Transfer", BRIDGE, props + reference("Origin", "leaf"))
    app = build(out / "app", "Observe", APP,
                "<OutputType>Exe</OutputType>" + props + reference("Transfer", "bridge"))
    for lib in (leaf, bridge):
        require(app.with_name(lib.name).read_bytes() == lib.read_bytes(), lib.name)
    oracle = subprocess.check_output(["dotnet", "exec", "--fx-version", "10.0.14", app], timeout=60)
    cases = out / "cases.tsv"
    cases.write_bytes(oracle)
    return leaf, bridge, app, cases


def check_events(out, app, bridge, leaf, application, core):
    # Match caller and callee images as well as the throw site. Run's
    # filter suspends first-pass search. Dispatch has an ordinary catch.
    expected = []
    for name, method, offset in (("Entry::Run", "06000002", "IL_0002"),
                                 ("Entry::Dispatch", "06000004", "IL_0005")):
        forward = (name, app, method, offset, "0A000017", bridge, "06000001", "Transfer::Forward")
        raise_ = (name, bridge, "06000001", "IL_0001", "0A00000C", leaf, "06000001", "Origin::Raise")
        fault = (name, leaf, "06000001", "IL_000C", "00000000", leaf, "06000001", "Origin::Raise")
        for caught in (True, True, True, True, False):
            expected.extend((forward + ("enter",), raise_ + ("enter",)))
            if caught:
                expected.append(fault + ("throw",))
                if name == "Entry::Run":
                    expected.extend((fault + ("suspend",), fault + ("resume",)))
            outcome = "unwind" if caught else "return"
            expected.extend((raise_ + (outcome,), forward + (outcome,)))
    # Four filtered throws. Inspect reads three names plus two identities
    # except at Int32.MinValue. Two resets add a second target-site test.
    actual = checked_events(out, application, core, {
        ("Entry::Run", UNEQUAL): 4 * 3 + 3 * 2 + 4 * 3 + 2,
        ("Entry::Run", EQUAL): 4 * 2 + 2,
        ("Entry::Dispatch", UNEQUAL): 4 + 2,
        ("Entry::Dispatch", EQUAL): 4 + 1,
        ("Entry::Dispatch", CONTAINS): 4,
    })
    require(actual == expected, "wrong cross-image exception events")


def run(hosts, runtime, out):
    fx = framework(runtime)
    plain, audit = (hosts / name for name in ("priority_plain.exe", "bcl_audit_host.exe"))
    leaf, bridge, app, cases = prepare(out)
    require(cases.read_bytes().splitlines() == [
        b"Entry\tRun\t12368\t12368\t1268\t12379\t217",
        b"Entry\tDispatch\t21\t21\t22\t21\t17",
    ], "unexpected Microsoft reference output")
    hashes = {p: hashlib.sha256(p.read_bytes()).hexdigest()
              for p in (leaf, bridge, app, *fx, cases, plain, audit)}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p.name}\n" for p, h in hashes.items()), encoding="utf-8")
    result = run_hosts(plain, audit, [leaf, bridge, *fx], app, cases, out)
    require(result == (0, ["PASS Entry::Run 5", "PASS Entry::Dispatch 5",
                           "NovaCLR priority methods=2 rows=10 exceptions=0"]), result)
    check_events(out, hashes[app], hashes[bridge], hashes[leaf], app, fx[1])
    require(all(hashlib.sha256(p.read_bytes()).hexdigest() == h for p, h in hashes.items()), "input drift")
    print("PASS both hosts: first-pass exception frames, unwind, stack reset and dispatch source")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    opt = parser.parse_args()
    run(opt.hosts.resolve(), opt.runtime.resolve(), opt.out.resolve())
