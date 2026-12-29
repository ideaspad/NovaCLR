"""Verify unhandled floating Sign exceptions, finally effects and same-context reuse.

Pass --hosts REMOVED --runtime FX --out FRESH. The .NET 10.0.14 reference
reports exceptions separately. NovaCLR must reject those particular rows with
ABI status 6, retain the sentinel, run finally once, then continue normally.
"""
import argparse
from pathlib import Path
import re
import subprocess

from decimal_cases import CORE, INPUTS, PROJECT, digest
from decimal_scale import capture
from external_cases import build
from float_signs import SIGN, core_events
from migration import require
from scalar_cases import framework


def prepare(out):
    body = ["using System;", "public static class Entry {"]
    writers = []
    for name, (owner, kind, _) in SIGN.items():
        body.append(f"""    static int count{name};
    public static int {name}Escape(int x) {{
        count{name}++;
        try {{ return System.{owner}.Sign(x < 0 ? System.{kind}.NaN : (System.{kind})x); }}
        finally {{ count{name} += 10; }}
    }}
    public static int {name}Read(int x) => count{name};""")
        for suffix in ("Escape", "Read"):
            writers.append(f"        Row(nameof({name}{suffix}), {name}{suffix});")
    body.append(r"""    public static void Main() {
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14") throw new Exception();
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        void Row(string name, Converter<int,int> f) {
            if (name.EndsWith("Escape", StringComparison.Ordinal)) {
                var m = typeof(Entry).GetMethod(name);
                byte[] bytes = m.GetMethodBody().GetILAsByteArray();
                int hits = 0;
                for (int i = 0; i + 4 < bytes.Length; i++) {
                    if (bytes[i] != 0x28 || bytes[i + 4] != 0x0A) continue;
                    int raw = BitConverter.ToInt32(bytes, i + 1);
                    var callee = m.Module.ResolveMethod(raw);
                    if (!callee.IsStatic || callee.Name != "Sign") throw new Exception(name);
                    Console.Error.WriteLine($"site\t{name}\t{m.MetadataToken:X8}\tIL_{i:X4}\t{raw:X8}" +
                        $"\t{callee.MetadataToken:X8}\t{callee.DeclaringType.FullName}::{callee.Name}" +
                        "\t" + Convert.ToHexString(m.Module.ResolveSignature(raw)));
                    hits++;
                }
                if (hits != 1) throw new Exception(name);
            }
            Console.Write("Entry\t" + name);
            foreach (int x in inputs) {
                try { Console.Write("\t" + f(x)); }
                catch (ArithmeticException e) when (e.GetType() == typeof(ArithmeticException)) {
                    Console.Error.WriteLine($"{name}\t{x}\t{e.GetType().FullName}\t{e.HResult}");
                    Console.Write("\t0");
                }
            }
            Console.WriteLine();
        }""")
    caller = build(out / "caller", "SignEscape", "\n".join([*body, *writers, "    }", "}"]),
                   "<OutputType>Exe</OutputType>" + PROJECT)
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                          capture_output=True, timeout=90, check=True)
    (out / "oracle.tsv").write_bytes(proc.stdout)
    (out / "exceptions.tsv").write_bytes(proc.stderr)
    return caller


def verify(hosts, runtime, fixture, out):
    oracle = fixture / "oracle.tsv"
    info = fixture / "exceptions.tsv"
    caller = fixture / "caller/bin/Release/net10.0/SignEscape.dll"
    fx = framework(runtime)
    paths = [oracle, info, caller, *fx, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe"]
    hashes = {p: digest(p) for p in paths}
    rows, sites, faults = {}, {}, []
    for line in oracle.read_text(encoding="ascii").splitlines():
        owner, name, *values = line.split("\t")
        require(owner == "Entry" and name not in rows and len(values) == len(INPUTS), "invalid escape result")
        rows[name] = list(map(int, values))
    for line in info.read_text(encoding="ascii").splitlines():
        head, *fields = line.split("\t")
        if head == "site":
            name, *site = fields
            require(name not in sites and len(site) == 6, "invalid escape site")
            sites[name] = site
        else:
            faults.append([head, *fields])
    require(list(rows) == [key + suffix for key in SIGN for suffix in ("Escape", "Read")] and
            list(sites) == [key + "Escape" for key in SIGN], "wrong escape inventory")
    require(faults == [[name, str(x), "System.ArithmeticException", "-2147024362"]
                       for name in sites for x in INPUTS if x < 0], "wrong oracle exceptions")
    actual, dispatch, frames = capture(hosts, fx, out, caller, "escape", list(rows), rows)
    trace = []
    origins = []
    events = []
    for number, (key, (owner, kind, token)) in enumerate(SIGN.items(), 1):
        name = key + "Escape"
        entry = "Entry::" + name
        source, offset, raw, target, method, sig = sites[name]
        single = kind == "Single"
        require((target, method, sig) == (token, "System." + owner + "::Sign",
                                         "0001080C" if single else "0001080D"), "wrong escape overload")
        counter = f"{0x04000000 + number:08X}"
        read = "Entry::" + key + "Read"
        reader = f"{int(source, 16) + 1:08X}"
        final = int(offset.removeprefix("IL_"), 16) + 8
        require(source == f"{0x06000000 + number * 2 - 1:08X}" and
                offset == ("IL_0019" if single else "IL_001D"), "wrong escape entry")
        for x, answer in zip(INPUTS, rows[name], strict=True):
            thrown = x < 0
            require(actual[name, x] == ((-(1 << 31), 6) if thrown else (answer, 0)), "wrong ABI result")
            require(rows[key + "Read"] == [11 * len(INPUTS)] * len(INPUTS) and
                    actual[key + "Read", x] == (11 * len(INPUTS), 0), "wrong finally count")
            if thrown:
                origin = "0x06000690 IL_0028" if single else "0x0600068A IL_0034"
                origins.append((name, str(x), f"0x{source} {offset}: System.ArithmeticException "
                                f"[SignEscape.dll!Entry.{name}] origin={origin} "
                                "[System.Private.CoreLib.dll!System.Math.Sign]"))
            # Verify ldsfld/stsfld on every entry and every exit, including the unwind path.
            trace.append([entry, "IL_0000", "7E", counter, entry, source])
            trace.append([entry, "IL_0007", "80", counter, entry, source])
            trace.append([entry, offset, "28", raw, entry, source])
            trace.append([method, offset, "20001" if thrown else "20000", target, entry, source])
            trace.append([entry, f"IL_{final:04X}", "7E", counter, entry, source])
            trace.append([entry, f"IL_{final + 8:04X}", "80", counter, entry, source])
            root = [entry, hashes[caller], source, offset, raw, CORE, target, method]
            events.extend([root + ["enter"], *core_events(entry, key, thrown),
                           root + ["unwind" if thrown else "return"]])
        trace.extend([[read, "IL_0000", "7E", counter, read, reader] for _ in INPUTS])
    log = (out / "escape.priority_plain.log").read_text(encoding="utf8")
    observed = re.findall(r"^Entry::(\w+) input=(-?\d+) expected=0 actual=-2147483648 status=6\n"
                          r"  invoke: ([^\n]+)$", log, flags=re.MULTILINE)
    require(observed == origins and f"exceptions={len(origins)}\n" in log, "wrong escaping origin")
    require(dispatch == trace, "wrong Sign escape dispatch")
    require([list(e.row) + [e.event] for f in frames for e in f.events()] == events, "wrong Sign escape events")
    require(all(digest(p) == h for p, h in hashes.items()), "changed escape input")
    print("PASS", len(actual), "rows", len(origins), "expected exceptions", len(trace), "dispatches", len(events), "events")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    args = parser.parse_args()
    args.out = args.out.resolve()
    args.out.mkdir(parents=True)
    prepare(args.out)
    verify(args.hosts, args.runtime, args.out, args.out)
