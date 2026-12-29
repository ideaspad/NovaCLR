"""Check typed foreign calls at the exact graph and per-method IL limits.

python -B tests/compat/bcl_audit/graph_limits.py --hosts HOSTS --runtime FX --out NEW
Build a .NET 10.0.14 oracle and replay it on the plain and audited priority hosts.
Each refusal must precede execution and allow the next valid call to succeed.
"""
import argparse
import csv
import hashlib
from pathlib import Path
import subprocess
import sys

from external_cases import build
from migration import ROOT, require, run
from scalar_cases import args, framework, reference

sys.path.insert(0, str(ROOT / "tools/compat/bcl_audit"))
from linked_events import LinkedFrame, parse_events


ORDER = ("Count128", "Count129", "Count128", "Bytes4096", "Bytes4097", "Bytes4096",
         "Entries128", "Entries129", "Entries128", "Last128", "Last129", "Last128")
REJECTED = {"Count129", "Bytes4097", "Entries129", "Last129"}


def targets(name):
    # Each mixed plan executes 129 call sites, including one scalar IR slot.
    # Exercise the shared limit in both binders by moving this slot to the end.
    if not name.startswith(("Entries", "Last")):
        return [name]
    leaves = [f"Leaf{i}" for i in range(127)] + ["Leaf0" if name.endswith("128") else "Leaf127"]
    return [*leaves, "Scalar"] if name.startswith("Last") else ["Scalar", *leaves]


def dependency():
    # Both roots have 128 calls, but one reuses its first leaf. The foreign
    # graph includes the root and charges each distinct method just once.
    methods = [f"    public static long Leaf{i}(int x) => (long)x + {i};" for i in range(128)]
    methods.append("    public static int Scalar(int x) => x + 1;")
    for name, last in (("Count128", 0), ("Count129", 127)):
        calls = " + ".join(f"Leaf{i}(x)" for i in [*range(127), last])
        methods.append(f"    public static long {name}(int x) => {calls};")
    # In Release, x += 1 takes five bytes and x += 10 takes six. There
    # are three more bytes for ldarg.0, conv.i8, ret. Measure before use.
    for size in (4096, 4097):
        wide = size - (818 * 5 + 3)
        body = "x += 10; " * wide + "x += 1; " * (818 - wide)
        methods.append(f"    public static long Bytes{size}(int x) {{ {body}return x; }}")
    return "public static class Boundary {\n" + "\n".join(methods) + "\n}\n"


def prepare(out):
    out.mkdir(parents=True)
    library = build(out / "library", "GraphLibrary", dependency(), "</PropertyGroup>")
    methods = []
    for name in dict.fromkeys(ORDER):
        total = " + ".join(f"(int)Boundary.{target}(x)" for target in targets(name))
        methods.append(f"    public static int {name}(int x) => {total};")
    calls = "\n".join(f"        Write(nameof({name}), {name});" for name in ORDER)
    caller = build(out / "caller", "GraphClient", r"""using System;
using System.Collections.Generic;
public static class Entry {
""" + "\n".join(methods) + r"""
    static byte[] Body(Type type, string name) => type.GetMethod(name).GetMethodBody().GetILAsByteArray();
    static int Count(Type owner, string name) {
        bool local = owner == typeof(Boundary);
        var code = Body(owner, name);
        var targets = new HashSet<int>();
        int pc = 0;
        for (int i = 0; i < (local ? 128 : 129); i++) {
            if (code[pc++] != 0x02 || code[pc++] != 0x28) throw new InvalidOperationException();
            int token = BitConverter.ToInt32(code, pc);
            var method = (System.Reflection.MethodInfo)owner.Module.ResolveMethod(token);
            if (token >> 24 != (local ? 6 : 10) || method.DeclaringType != typeof(Boundary))
                throw new InvalidOperationException();
            targets.Add(token);
            pc += 4;
            if (!local && method.ReturnType == typeof(long) && code[pc++] != 0x69)
                throw new InvalidOperationException();
            if (i != 0 && code[pc++] != 0x58) throw new InvalidOperationException();
        }
        if (pc + 1 != code.Length || code[pc] != 0x2a) throw new InvalidOperationException();
        return targets.Count + (local ? 1 : 0);
    }
    static void Write(string name, Converter<int, int> method) {
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Entry\t" + name + "\t" + string.Join("\t", Array.ConvertAll(inputs, method)));
    }
    public static void Main() {
        var library = typeof(Boundary);
        var entry = typeof(Entry);
        Console.WriteLine(string.Join("\t", Count(library, "Count128"), Count(library, "Count129"),
                                     Body(library, "Bytes4096").Length, Body(library, "Bytes4097").Length,
                                     Count(entry, "Entries128"), Count(entry, "Entries129"),
                                     Count(entry, "Last128"), Count(entry, "Last129")));
""" + calls + """
    }
}""", "<OutputType>Exe</OutputType></PropertyGroup>" + reference("GraphLibrary", "library"))
    oracle = subprocess.check_output(["dotnet", "exec", "--fx-version", "10.0.14", caller], timeout=60)
    (out / "oracle.tsv").write_bytes(oracle)
    header, *rows = oracle.splitlines(keepends=True)
    require(list(map(int, header.split())) == [128, 129, 4096, 4097, 128, 129, 128, 129],
            "unexpected IL shape: " + str(header))
    require([r.split(b"\t")[1].decode() for r in rows] == list(ORDER), "oracle sequence changed")
    (out / "cases.tsv").write_bytes(b"".join(rows))
    return caller, library


def sites(name):
    # The C# oracle checked this exact IL layout. ldarg.0 + call use six
    # bytes, followed by conv.i4 for Int64 and add after the first term.
    pc = 0
    for i, target in enumerate(targets(name)):
        yield target, f"IL_{pc + 1:04X}"
        pc += 6 + (target != "Scalar") + (i != 0)


def check_trace(out, caller, library):
    source, target = [hashlib.sha256(path.read_bytes()).hexdigest() for path in (caller, library)]
    with (out / "managed.tsv").open(encoding="utf-8") as stream:
        frames = list(parse_events(csv.reader(stream, delimiter="\t")))
    expected = [(name, method, site) for name in ORDER if name not in REJECTED
                for _ in range(5) for method, site in sites(name)]
    require(len(frames) == len(expected), "unexpected execution after a rejected graph")
    for frame, (name, method, site) in zip(frames, expected):
        typed = isinstance(frame, LinkedFrame)
        require(typed == (method != "Scalar"), "wrong dispatch path")
        row = frame.row if typed else frame
        require((row[0], row[1], row[3], row[5], row[7]) ==
                ("Entry::" + name, source, site, target, "Boundary::" + method), row)
        if not typed:
            continue
        require(frame.outcome == "return", "missing typed return")
        leaves = [*range(127), 0] if name == "Count128" else []
        require(len(frame.children) == len(leaves), "wrong number of executed leaf calls")
        for child, i in zip(frame.children, leaves):
            require(isinstance(child, LinkedFrame) and child.outcome == "return" and not child.children
                    and child.row[5] == target and child.row[7] == f"Boundary::Leaf{i}", child)


def verify(hosts, runtime, out):
    fx = framework(runtime)
    caller, library = prepare(out)
    logs = []
    for host in ("priority_plain", "bcl_audit_host"):
        trace = [] if host == "priority_plain" else [out / "dispatch.tsv", out / "managed.tsv"]
        log = run(hosts / (host + ".exe"), *args([library, *fx]), caller, out / "cases.tsv", *trace, status=1)
        (out / (host + ".log")).write_bytes(log.encode("utf-8"))
        logs.append(log)
        require("methods=12 rows=60 exceptions=0" in log and log.count("status=") == 20, log)
        require([s for s in log.splitlines() if s.startswith("PASS ")] ==
                [f"PASS Entry::{name} 5" for name in ORDER if name not in REJECTED], log)
        for name in REJECTED:
            rejected = [s for s in log.splitlines() if s.startswith("Entry::" + name + " input=")]
            require(len(rejected) == 5 and all(s.endswith(" status=7") for s in rejected), log)
            calls = list(sites(name))
            reason = "external call limit" if len(calls) > 1 else "typed dependency graph limit"
            site = calls[-1][1]
            require(log.count(f"{site}: {reason} [GraphClient.dll!Entry.{name}]") == 5, log)
    require(logs[0] == logs[1], "plain and audit host output differs")
    check_trace(out, caller, library)
    print("PASS 128/129 instances, 4096/4097 IL bytes and 128/129 mixed entries, status 7 and recovery")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--runtime", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    options = parser.parse_args()
    verify(options.hosts.resolve(), options.runtime.resolve(), options.out.resolve())
