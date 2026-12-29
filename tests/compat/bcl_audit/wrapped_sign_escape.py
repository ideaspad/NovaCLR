"""Check unhandled NaN in Half.Sign and forwarded NFloat.Sign.

Use --runtime FX --hosts REMOVED --out FRESH. This exercise intentionally
loads System.Runtime.InteropServices.dll. Do not add its events to Priority.
"""
import argparse
from collections import defaultdict
from pathlib import Path
import re
import subprocess

from decimal_cases import CORE, INPUTS, PROJECT, digest
from decimal_scale import capture
from external_cases import build
from float_cases import ORACLE
from migration import require
from priority_wrapped_signs import INTEROP, WRAPPERS, wrapped_events
from scalar_cases import framework


KINDS = ("Half", "NFloat")
SOURCES = {
    "Half": (("0600151D", "get_One", "3C006181"), ("0600146F", "get_NaN", "FE006181")),
    "NFloat": (("06007D5E", "op_Explicit", "00007884"), ("06007D49", "get_NaN", "00047784")),
}


def prepare(out):
    methods = ["using System;", "using System.Runtime.InteropServices;", "public static class Entry {"]
    prefix, _ = ORACLE.split("    static void Row", 1)
    for kind in KINDS:
        one = "Half.One" if kind == "Half" else "(NFloat)1.0"
        methods.append(f"""    static int count{kind};
    public static int {kind}Escape(int x) {{
        count{kind}++;
        try {{ return {kind}.Sign(x < 0 ? {kind}.NaN : {one}); }}
        finally {{ count{kind} += 10; }}
    }}
    public static int {kind}Read(int x) => count{kind};""")
    methods.append(prefix)
    methods.append(r"""    static void Row(string name, Converter<int,int> f) {
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.Write("Entry\t" + name);
        foreach (int x in inputs) {
            try { Console.Write("\t" + f(x)); }
            catch (ArithmeticException ex) when (ex.GetType() == typeof(ArithmeticException)) {
                Console.Error.WriteLine($"throw\t{name}\t{x}\t{ex.GetType().FullName}\t{ex.HResult}");
                Console.Write("\t0");
            }
        }
        Console.WriteLine();
        Sites(typeof(Entry), name);
    }
    public static void Main() {
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14") throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);""")
    for kind in KINDS:
        for suffix in ("Escape", "Read"):
            name = kind + suffix
            methods.append(f"        Row(nameof({name}), {name});")
    dll = build(out / "caller", "WrappedEscape", "\n".join([*methods, "    }", "}"]),
                "<OutputType>Exe</OutputType>" + PROJECT)
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", dll],
                          check=True, capture_output=True, timeout=90)
    (out / "oracle.tsv").write_bytes(proc.stdout)
    (out / "sites.tsv").write_bytes(proc.stderr)


def verify(hosts, runtime, fixture, out):
    caller = fixture / "caller/bin/Release/net10.0/WrappedEscape.dll"
    oracle, evidence = fixture / "oracle.tsv", fixture / "sites.tsv"
    interop = runtime / "System.Runtime.InteropServices.dll"
    images = [interop, *framework(runtime)]
    paths = [caller, oracle, evidence, *images, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe"]
    hashes = {p: digest(p) for p in paths}
    require(hashes[interop] == INTEROP, "wrong interop facade")
    rows, sites, faults = {}, defaultdict(list), []
    core, *lines = evidence.read_text(encoding="utf8").splitlines()
    require(digest(Path(core)) == CORE, "wrong .NET CoreLib")
    for line in lines:
        name, *record = line.split("\t")
        if name == "throw":
            faults.append(record)
        else:
            sites[name].append(record)
    for row in oracle.read_text(encoding="ascii").splitlines():
        owner, name, *values = row.split("\t")
        require(owner == "Entry" and name not in rows and len(values) == len(INPUTS), "wrong escape inventory")
        rows[name] = list(map(int, values))
    require(list(rows) == [kind + suffix for kind in KINDS for suffix in ("Escape", "Read")] and
            faults == [[kind + "Escape", str(x), "System.ArithmeticException", "-2147024362"]
                       for kind in KINDS for x in INPUTS if x < 0], "wrong oracle exception")
    actual, dispatch, frames = capture(hosts, images, out, caller, "escape", list(rows), rows)
    events, origins, routes = [], [], []
    for ordinal, kind in enumerate(KINDS, 1):
        name = kind + "Escape"
        entry = "Entry::" + name
        owner, _, token, _ = WRAPPERS[kind]
        value, invalid, site = sites[name]
        source, offset, raw, _, method, signature = site
        require(site[3:5] == [token, owner + "::Sign"] and signature.startswith("00010811") and
                source == f"{0x06000000 + 2 * ordinal - 1:08X}", "wrong escape signature")
        for call, (target, member, _) in zip((value, invalid), SOURCES[kind], strict=True):
            require(call[0] == source and call[3:5] == [target, owner + "::" + member],
                    "wrong operand source")
        field = f"{0x04000000 + ordinal:08X}"
        start = int(offset.removeprefix("IL_"), 16) + 8
        for x, expected in zip(INPUTS, rows[name], strict=True):
            nan = x < 0
            require(actual[name, x] == ((-(1 << 31), 6) if nan else (expected, 0)), "wrong ABI escape")
            require(rows[kind + "Read"] == [11 * len(INPUTS)] * len(INPUTS) and
                    actual[kind + "Read", x] == (11 * len(INPUTS), 0), "wrong finally effects")
            if nan:
                original = ("0x0600151C IL_0012 [System.Private.CoreLib.dll!System.Half.Sign]" if kind == "Half"
                            else "0x0600068A IL_0034 [System.Private.CoreLib.dll!System.Math.Sign]")
                origins.append((name, str(x), f"0x{source} {offset}: System.ArithmeticException "
                                f"[WrappedEscape.dll!Entry.{name}] origin={original}"))
            load = invalid if nan else value
            routes.extend([
                [entry, "IL_0000", "7E", field, entry, source],
                [entry, "IL_0007", "80", field, entry, source],
                [entry, load[1], "28", load[2], entry, source],
                [entry, load[1], "100E5", SOURCES[kind][int(nan)][2], entry, source],
                [entry, offset, "28", raw, entry, source],
                [method, offset, "20001" if nan else "20000", token, entry, source],
                [entry, f"IL_{start:04X}", "7E", field, entry, source],
                [entry, f"IL_{start + 8:04X}", "80", field, entry, source],
            ])
            root = [entry, hashes[caller], source, offset, raw, CORE, token, method]
            events.extend([root + ["enter"], *wrapped_events(entry, kind, nan, False),
                           root + ["unwind" if nan else "return"]])
        read = "Entry::" + kind + "Read"
        routes.extend([[read, "IL_0000", "7E", field, read, f"{int(source, 16) + 1:08X}"] for _ in INPUTS])
    log = (out / "escape.priority_plain.log").read_text(encoding="utf8")
    observed = re.findall(r"^Entry::(\w+) input=(-?\d+) expected=0 actual=-2147483648 status=6\n"
                          r"  invoke: ([^\n]+)$", log, flags=re.MULTILINE)
    require(observed == origins and f"exceptions={len(origins)}\n" in log, "wrong escaping origin")
    require(dispatch == routes, "wrong Sign or finally dispatch")
    require([list(e.row) + [e.event] for f in frames for e in f.events()] == events, "wrong Sign escape tree")
    require(all(digest(p) == h for p, h in hashes.items()), "changed escape input")
    print("PASS", len(actual), "rows", len(origins), "expected exceptions", len(routes), "dispatches",
          len(events), "managed events")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    args = parser.parse_args()
    args.out = args.out.resolve()
    args.out.mkdir(parents=True)
    prepare(args.out)
    verify(args.hosts, args.runtime, args.out, args.out)
