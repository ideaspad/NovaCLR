"""TASK-030. Exception identity through an explicit cross-image call and rethrow.

python -B tests/compat/bcl_audit/foreign_stack.py --hosts HOSTS --runtime FX --out NEW
Windows x64, SDK 10.0.403, .NET 10.0.14. A mismatched result or trace fails.
"""
import argparse
import hashlib
from pathlib import Path
import subprocess

from external_cases import build
from foreign_cleanup import run_hosts
from migration import require
from foreign_string_events import CONTAINS, CORE, METHODS, UNEQUAL, checked_events
from scalar_cases import framework, reference


LEAF = """using System;
using System.Runtime.CompilerServices;

// Force different TypeRef RIDs for System.Exception in Origin and Transfer.
[System.Diagnostics.DebuggerStepThrough]
public static class Source
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Fail(int x)
    {
        if (x == int.MaxValue) return 17;
        if (x == int.MinValue) return 1 / unchecked(x - int.MinValue);
        throw null;
    }
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Raise(Exception error)
    {
        if (error == null) return 29;
        throw error;
    }
}"""

BRIDGE = """using System;

public static class Relay
{
    public static int Forward(int x)
    {
        try { return Source.Fail(x); }
        catch (Exception e)
        {
            if (x == 1)
            {
                try { return Source.Raise(e); }
                catch (Exception same)
                {
                    if (e != same) return -8;
                    throw;
                }
            }
            if (x == -1) return Source.Raise(null);
            throw;
        }
    }
}"""

APP = r"""using System;

public static class Entry
{
    public static int Run(int x)
    {
        Exception seen = null;
        try { return Relay.Forward(x); }
        catch (Exception e) when ((seen = e) != null)
        {
            if (seen != e) return -1;
            string trace = e.StackTrace;
            if (!trace.Contains("Relay.Forward(Int32 x)") || !trace.Contains("Entry.Run(Int32 x)")) return -2;
            bool leaf = trace.Contains("Source.Fail(Int32 x)");
            if (trace.Contains("Source.Raise(Exception error)") == leaf) return -3;
            if (e.TargetSite.Name != (leaf ? "Fail" : "Raise")) return -4;
            if (e.Source != "Origin") return -5;
            if (e is DivideByZeroException) return leaf ? 44 : -6;
            if (e is not NullReferenceException) return -7;
            return leaf ? 11 : 22;
        }
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14") throw new Exception();
        if (typeof(Source).Module.ResolveType(0x0100000F) != typeof(Exception) ||
            typeof(Relay).Module.ResolveType(0x0100000E) != typeof(Exception) ||
            typeof(Source).Module.ResolveType(0x0100000E) == typeof(Exception) ||
            typeof(Relay).Module.ResolveType(0x0100000D) != typeof(object)) throw new Exception();
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Entry\tRun\t" + string.Join("\t", Array.ConvertAll(inputs, Run)));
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
    require(oracle.splitlines() == [b"Entry\tRun\t11\t22\t29\t44\t17"], oracle)
    return leaf, bridge, app, cases


def check_events(out, app, bridge, leaf, application, core):
    root = "Entry::Run"
    method = "06000001"
    relay = (root, app, method, "IL_0003", "0A00000D", bridge, method, "Relay::Forward")
    fail = (root, bridge, method, "IL_0001", "0A00000C", leaf, method, "Source::Fail")
    expected = []

    def fault(edge, il, *events):
        image, token, name = edge[5:]
        site = (root, image, token, il, "00000000", image, token, name)
        expected.extend(site + (event,) for event in events)

    for x in (0, 1, -1, -2147483648, 2147483647):
        expected.extend([relay + ("enter",), fail + ("enter",)])
        if x == 2147483647:
            expected.extend([fail + ("return",), relay + ("return",)])
            continue
        fault(fail, "IL_001B" if x == -2147483648 else "IL_001E", "throw")
        expected.append(fail + ("unwind",))
        if x in (1, -1):
            site = "IL_000F" if x == 1 else "IL_0028"
            raise_call = (root, bridge, method, site, "0A00000D", leaf, "06000002", "Source::Raise")
            expected.append(raise_call + ("enter",))
            if x == -1:
                expected.extend([raise_call + ("return",), relay + ("return",)])
                continue
            fault(raise_call, "IL_0007", "throw")
            expected.append(raise_call + ("unwind",))
        fault(relay, "IL_0021" if x == 1 else "IL_0030", "rethrow", "suspend", "resume")
        expected.append(relay + ("unwind",))

        for offset in ("003F", "004C", "0061", "006E", "0097", "00AE"):
            token = CONTAINS if offset < "0097" else UNEQUAL
            member = "0A00000F" if token == CONTAINS else "0A000012"
            frame = (root, app, method, "IL_" + offset, member, CORE, token, METHODS[token])
            expected.extend([frame + ("enter",), frame + ("return",)])

    rows = checked_events(out, application, core, {(root, CONTAINS): 12, (root, UNEQUAL): 6}, retain=True)
    require(rows == expected, "wrong linked exception trace")

    # Pin both the cross-image edge and the entry's stack inspection.
    # Only the three caught inputs read StackTrace, TargetSite.Name and Source.
    reads = [
        ("0033", "6F", "0E", "10089", "17"),
        *[(site, "6F", "0F", "20000", CONTAINS) for site in ("003F", "004C", "0061", "006E")],
        ("007D", "6F", "10", "10089", "36"),
        ("0082", "6F", "11", "10089", "37"),
        ("0097", "28", "12", "20000", UNEQUAL),
        ("00A4", "6F", "13", "10089", "1E"),
        ("00AE", "28", "12", "20000", UNEQUAL),
    ]
    dispatch = []
    for caught in (True, True, False, True, False):
        dispatch.append((root, relay[3], "28", relay[4], root, method))
        dispatch.append((relay[7], relay[3], "20001" if caught else "20000", method, root, method))
        if caught:
            for il, opcode, token, kind, operation in reads:
                dispatch.append((root, "IL_" + il, opcode, "0A0000" + token, root, method))
                if kind == "20000":
                    dispatch.append((METHODS[operation], "IL_" + il, kind, operation, root, method))
                else:
                    dispatch.append((root, "IL_" + il, kind, "000000" + operation, root, method))
    rows = (out / "dispatch.tsv").read_text(encoding="utf-8").splitlines()
    require([tuple(row.split("\t")) for row in rows] == dispatch, "wrong stack inspection dispatch")


def check_rejections(plain, audit, leaf, bridge, app, cases, fx, out):
    # Release SDK 10.0.403. The same RID 14 identifies different types.
    # Keep method names, IL and the length of the signature blob unchanged.
    for name, image, before, after, reason in (
        ("wrong-definition", leaf, "3D", "39", "missing managed method signature"),
        ("wrong-reference", bridge, "39", "35", "unsupported nested call"),
    ):
        folder = out / name
        folder.mkdir()
        old = bytes.fromhex("05 00 01 08 12 " + before)
        new = bytes.fromhex("05 00 01 08 12 " + after)
        data = image.read_bytes()
        require(data.count(old) == 1, "unexpected exception signature")
        changed = folder / image.name
        changed.write_bytes(data.replace(old, new))
        images = [changed if p == image else p for p in (leaf, bridge, *fx)]
        result = run_hosts(plain, audit, images, app, cases, folder)
        expected = ["NovaCLR priority methods=1 rows=5 exceptions=0"]
        for x, value in zip((0, 1, -1, -2147483648, 2147483647), (11, 22, 29, 44, 17), strict=True):
            expected.extend([f"Entry::Run input={x} expected={value} actual=-2147483648 status=5",
                             f"  invoke: 0x06000001 IL_000F: {reason} [Transfer.dll!Relay.Forward]"])
        require(result == (1, expected), result)
        for label in ("managed", "dispatch"):
            require((folder / f"{label}.tsv").read_bytes() == b"", "entered rejected graph")


def verify(hosts, runtime, out):
    fx = framework(runtime)
    leaf = out / "leaf/bin/Release/net10.0/Origin.dll"
    bridge = out / "bridge/bin/Release/net10.0/Transfer.dll"
    app = out / "app/bin/Release/net10.0/Observe.dll"
    cases = out / "cases.tsv"
    plain, audit = (hosts / name for name in ("priority_plain.exe", "bcl_audit_host.exe"))
    hashes = {p: hashlib.sha256(p.read_bytes()).hexdigest()
              for p in (leaf, bridge, app, *fx, cases, plain, audit)}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p.name}\n" for p, h in hashes.items()), encoding="utf-8")
    result = run_hosts(plain, audit, [leaf, bridge, *fx], app, cases, out)
    require(result == (0, ["PASS Entry::Run 5", "NovaCLR priority methods=1 rows=5 exceptions=0"]), result)
    check_events(out, hashes[app], hashes[bridge], hashes[leaf], app, fx[1])
    check_rejections(plain, audit, leaf, bridge, app, cases, fx, out)
    require(all(hashlib.sha256(p.read_bytes()).hexdigest() == h for p, h in hashes.items()), "input drift")
    print("PASS both hosts: cross-image exception argument, identity, stack and 10 rejections")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    opt = parser.parse_args()
    output = opt.out.resolve()
    prepare(output)
    verify(opt.hosts.resolve(), opt.runtime.resolve(), output)


