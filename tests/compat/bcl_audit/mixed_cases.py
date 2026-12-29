"""TASK-054 composition and reentrant filters. Run from the repository root.

python -B tests/compat/bcl_audit/mixed_cases.py --hosts HOSTS --runtime FX --out NEW
"""
import argparse
import csv
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[3]
sys.path[:0] = [str(ROOT / path) for path in (
    "tests/compat/bcl_audit", "tools/compat/bcl_audit", "tools/compat/coverage")]
from external_cases import build
from linked_events import LinkedFrame, parse_events
from migration import require
from scalar_cases import args, framework, reference


LIBRARY = """
using System;
namespace Other;
public static class Calc
{
    public static int MaxAbs(int x) => Math.Max(Math.Abs(x), 1);
    public static int AbsMax(int x) => Math.Abs(Math.Max(x, 1));
    public static int IntHelper(int x) => x < 0 ? Math.Abs(x) : int.Sign(x);
    public static int AbsOnly(int x) => Math.Abs(x);
    public static int CatchAny(int x)
    {
        try { return Math.Abs(x); }
        catch { return -501; }
    }
    public static int Rethrow(int x)
    {
        try { return Math.Abs(x); }
        catch (OverflowException)
        {
            if (Math.Abs(x + 1) < 0) return 7;
            throw;
        }
    }
}
"""

CASES = {
    "mixed": {
        "MaxAbs": "try { return Calc.MaxAbs(x); } catch (OverflowException e) { return e.HResult; }",
        "AbsMax": "return Calc.AbsMax(x);",
        "IntHelper": "try { return Calc.IntHelper(x); } catch (OverflowException e) { return e.HResult; }",
    },
    "catch": {
        "MiddleCatchAll": "return Calc.CatchAny(x);",
        "CallerCatchAll": "try { return Calc.AbsOnly(x); } catch { return -502; }",
    },
    "filter": {
        "FilterRethrow": "try { return Calc.Rethrow(x); } "
                         "catch (OverflowException) when (Math.Sign(x + 1) < 0) { return 125; } "
                         "catch (OverflowException) { return -903; }",
        "FilterAbs": "try { return Calc.AbsOnly(x); } "
                     "catch (OverflowException) when (Math.Abs(x + 1) > 0) { return 123; } "
                     "catch (OverflowException) { return -900; }",
        "FilterSign": "try { return Calc.AbsOnly(x); } "
                      "catch (OverflowException) when (Math.Sign(x + 1) < 0) { return 124; } "
                      "catch (OverflowException) { return -901; }",
        "FilterThrows": "try { return Calc.AbsOnly(x); } "
                        "catch (OverflowException) when (Math.Abs(x) > 0) { return -902; } "
                        "catch (OverflowException e) { return e.HResult; }",
    },
}


def prepare(out):
    lib = build(out / "lib", "Lib", LIBRARY, "</PropertyGroup>")
    methods = {k: v for group in CASES.values() for k, v in group.items()}
    compiled = "\n".join(f"    public static int {name}(int x) {{ {body} }}" for name, body in methods.items())
    runner = "\n".join(f'        Write("{name}", {name});' for name in methods)
    client = build(out / "client", "Client", """using System;
using Other;
public static class Entry
{
""" + compiled + """
    private static void Write(string name, Converter<int, int> fn)
    {
        int[] input = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Entry\\t" + name + "\\t" + string.Join("\\t", Array.ConvertAll(input, fn)));
    }
    public static void Main()
    {
""" + runner + "\n    }\n}", "<OutputType>Exe</OutputType></PropertyGroup>" + reference("Lib", "lib"))
    oracle = subprocess.check_output(["dotnet", "exec", "--fx-version", "10.0.14", client], timeout=60)
    lines = oracle.splitlines(keepends=True)
    require([line.split(b"\t")[1].decode("ascii") for line in lines] == list(methods), "oracle workload")
    for (name, _), line in zip(methods.items(), lines):
        (out / (name + ".tsv")).write_bytes(line)
    return client, lib


def verify(hosts, runtime, out, baseline, selection):
    fx = framework(runtime)
    out.mkdir(parents=True)
    client, lib = prepare(out)
    plain, audit = [hosts / name for name in ("priority_plain.exe", "bcl_audit_host.exe")]
    for group, methods in CASES.items():
        if selection not in ("all", group) or (baseline and group == "catch"):
            continue
        failures = baseline and group == "mixed"
        for name in methods:
            trace = out / (name + ".trace")
            events = out / (name + ".managed")
            logs = []
            for host in (plain, audit):
                extra = [trace, events] if host == audit else []
                run = subprocess.run([host, *args([lib, *fx]), client, out / (name + ".tsv"), *extra],
                                     stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=90)
                (out / (name + "." + host.stem + ".log")).write_bytes(run.stdout)
                logs.append(run.stdout)
                require(run.returncode == int(failures), run.stdout.decode())
                if failures:
                    require(run.stdout.count(b"status=5") == 5, run.stdout.decode())
                else:
                    require(f"PASS Entry::{name} 5".encode() in run.stdout, run.stdout.decode())
            require(logs[0] == logs[1], "plain and audit drift")
            if not failures:
                try:
                    with events.open(encoding="utf-8") as f:
                        roots = list(parse_events(csv.reader(f, delimiter="\t")))
                except ValueError as error:
                    if not baseline or group != "filter":
                        raise
                    require("wrong typed caller" in str(error) or "legacy return inside typed frame" in str(error),
                            str(error))
                else:
                    require(not baseline and len(roots) == (6 if group == "filter" else 5),
                            "typed root or filter invocation missing")
                    if group == "filter":
                        inner, outer = roots[3:5]
                        require(isinstance(outer, LinkedFrame) and outer.outcome == "unwind",
                                "filter failed to preserve the throwing root")
                        if name in ("FilterSign", "FilterRethrow"):
                            require(isinstance(inner, tuple) and inner[7] == "System.Math::Sign",
                                    "missing reentrant scalar return")
                        else:
                            result = "unwind" if name == "FilterThrows" else "return"
                            require(isinstance(inner, LinkedFrame) and inner.outcome == result,
                                    "incorrect reentrant outcome")
                        events = [item.event for item in outer.events()]
                        require(events.count("rethrow") == int(name == "FilterRethrow") and
                                events.count("throw") == 1, "wrong original throw or rethrow")
            print("PASS", "baseline" if baseline else "checked", name, "5 rows per host")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", required=True, type=Path)
    parser.add_argument("--runtime", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--baseline", action="store_true")
    parser.add_argument("--group", choices=("all", *CASES), default="all")
    opts = parser.parse_args()
    verify(opts.hosts.resolve(), opts.runtime.resolve(), opts.out.resolve(), opts.baseline, opts.group)
