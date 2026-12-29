"""TASK-054 Windows x64 List<int>.Add first failure, pinned .NET 10.0.14.

Run from an x64 MSVC developer shell after building priority_plain and
bcl_audit_host in an MSVC Release Ninja tree. All changes stay in --out.
"""
import argparse
from pathlib import Path
import subprocess

from decimal_cases import CORE, IMAGES, INPUTS, PROJECT, digest
from decimal_scale import capture
from external_cases import build
from migration import ROOT, require


COLLECTIONS = "78d429a901a73a09cda6037befaa56b79bfa557000b2a69ba1c1210253c0b21d"
NAMES = ("Existing", "Resize", "Before", "After", "Control")
SITES = {"Resize": "IL_0012", "Before": "IL_0011", "After": "IL_0011"}
CS = r"""
using System;
using System.Collections.Generic;
public static class Entry {
    public static int Existing(int x) {
        var a = new List<int>(1); a.Insert(0, x);
        return a.Count * 100 + a.Capacity;
    }
    public static int Resize(int x) {
        var a = new List<int>(1); a.Insert(0, x); a.Add(~x);
        return a.Count * 100 + a.Capacity;
    }
    public static int Before(int x) {
        var a = new List<int>(1); a.Insert(0, x); a.Add(~x);
        return a[0];
    }
    public static int After(int x) {
        var a = new List<int>(1); a.Insert(0, x); a.Add(~x);
        return a[1];
    }
    public static int Control(int x) => Math.Abs(x % 101);
    public static void Main() {
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14") throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (Converter<int,int> run in new Converter<int,int>[] {Existing, Resize, Before, After, Control}) {
            var m = run.Method;
            Console.WriteLine($"Entry\t{m.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
            if (m.Name == "Existing" || m.Name == "Control") continue;
            int pc = m.Name == "Resize" ? 0x12 : 0x11;
            var il = m.GetMethodBody().GetILAsByteArray();
            int raw = BitConverter.ToInt32(il, pc+1);
            var target = m.Module.ResolveMethod(raw);
            if (il[pc] != 0x6f || raw >> 24 != 10 || target.Module != typeof(object).Module ||
                target != typeof(List<int>).GetMethod("Add", [typeof(int)]) ||
                target.MetadataToken != 0x0600A450 ||
                Convert.ToHexString(m.Module.ResolveSignature(raw)) != "2001011300") throw new Exception(m.Name);
            Console.Error.WriteLine($"{m.Name}\t{m.MetadataToken:X8}\tIL_{pc:X4}\t{raw:X8}\t{target.MetadataToken:X8}");
        }
    }
}
"""


def omit_add(source, build_dir, out):
    omit_list_entry(source, build_dir, out, b"""    {"Add", Op::Add, 'V', "T"},""")


def omit_list_entry(source, build_dir, out, row):
    """Remove exactly one List<T> registration in an isolated pair of hosts."""
    typed = source / "src/vm/typed"
    data = (typed / "list_value.cpp").read_bytes()
    start = data.index(b"constexpr Entry entries[] = {")
    end = data.index(b"\n};", start)
    require(data[start:end].count(row) == 1, "unexpected List operation table")
    changed = data[:start] + data[start:end].replace(row, b"") + data[end:]
    # Another collection has the same row. Only change the first, scoped table.
    require(sum(a != b for a, b in zip(data.splitlines(), changed.splitlines(), strict=True)) == 1,
            "unexpected source delta")
    (out / "without.cpp").write_bytes(changed)
    obj = build_dir / "tests/compat/priority/CMakeFiles"
    runtime = build_dir / "novaclr.lib"
    with (out / "compile.log").open("wb") as log:
        def execute(cmd):
            log.write((subprocess.list2cmdline(list(map(str, cmd))) + "\n").encode())
            log.flush()
            subprocess.run(cmd, cwd=out, stdout=log, stderr=subprocess.STDOUT, check=True, timeout=240)
        execute(["cl", "/nologo", "/c", "/MD", "/EHsc", "/O2", "/Ob2", "/DNDEBUG", "/std:c++17",
                 "/W4", "/WX", "/utf-8", "/I" + str(source / "src"), "/I" + str(typed),
                 "/I" + str(source / "docs/contracts"), "without.cpp"])
        for host in ("priority_plain", "bcl_audit_host"):
            folder = obj / (host + ".dir")
            args = [folder / "consumer.c.obj"]
            if host == "bcl_audit_host":
                args.extend(folder / "__/__/__/src" / path for path in
                            ("vm/typed/execute.cpp.obj", "interp/execute.cpp.obj"))
            execute(["link", "/nologo", "/machine:x64", "/INCREMENTAL:NO", "/subsystem:console",
                     "/out:" + host + ".exe", *args, "without.obj", runtime, "kernel32.lib", "user32.lib",
                     "gdi32.lib", "winspool.lib", "shell32.lib", "ole32.lib", "oleaut32.lib",
                     "uuid.lib", "comdlg32.lib", "advapi32.lib"])


def verify(source, build_dir, runtime, out):
    out.mkdir(parents=True)
    hosts = build_dir / "tests/compat/priority"
    fx = [runtime / n for n in ("System.Runtime.dll", "System.Collections.dll", "System.Private.CoreLib.dll")]
    expected = {**IMAGES, "System.Collections.dll": COLLECTIONS}
    require(all(digest(p) == expected[p.name] for p in fx), "runtime drift")
    # vcvars64 sets Platform=x64. Keep the same path as external_cases.build.
    project = "<OutputType>Exe</OutputType><OutputPath>bin/Release/</OutputPath>" + PROJECT
    caller = build(out / "caller", "ListResize", CS, project)
    oracle = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                            capture_output=True, timeout=60)
    (out / "oracle.tsv").write_bytes(oracle.stdout)
    (out / "sites.tsv").write_bytes(oracle.stderr)
    oracle.check_returncode()
    core, *sites = oracle.stderr.decode().splitlines()
    require(digest(Path(core)) == CORE, "oracle mismatch")
    targets = {key: (method, pc, raw) for key, method, pc, raw, _ in (s.split("\t") for s in sites)}
    require({key: t[1] for key, t in targets.items()} == SITES, "unexpected Add sites")
    answers = {row[1]: list(map(int, row[2:])) for row in (s.split("\t") for s in oracle.stdout.decode().splitlines())}
    require(tuple(answers) == NAMES and answers["Existing"] == [101] * 5 and answers["Resize"] == [202] * 5
            and answers["Before"] == list(INPUTS) and answers["After"] == [~x for x in INPUTS], "oracle drift")
    inputs = [*fx, caller, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe",
              source / "src/vm/typed/list_value.cpp", build_dir / "novaclr.lib", Path(__file__)]
    hashes = {p: digest(p) for p in inputs}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p}\n" for p, h in hashes.items()), encoding="utf-8")
    for name in ("baseline", "without", "restore"):
        omit = name == "without"
        if omit:
            omit_add(source, build_dir, out)
        values, traces, _ = capture(out if omit else hosts, fx, out, caller, name, NAMES, answers)
        log = (out / (name + ".priority_plain.log")).read_text(encoding="utf-8")
        events = [s.split("\t") for s in (out / (name + ".managed.tsv")).read_text().splitlines()]
        # Both readers enter CoreLib. A rejected Add prevents the growing
        # list wrapper from running at all.
        owner = "System.Collections.Generic.List`1::"
        sites = [("Existing", "06000001", "IL_0010", "IL_0019")]
        if not omit:
            sites.append(("Resize", "06000002", "IL_0018", "IL_0021"))
        roots = []
        for entry, method, count, capacity in sites:
            for _ in INPUTS:
                roots.append((entry, method, count, "0A00000F", "0600A445", owner + "get_Count"))
                roots.append((entry, method, capacity, "0A000010", "0600A443", owner + "get_Capacity"))
        roots.extend([("Control", "06000005", "IL_0004", "0A000013", "06000632", "System.Math::Abs")] * 5)
        require(events == [["Entry::" + entry, hashes[caller], method, pc, ref, CORE, target, label, event]
                           for entry, method, pc, ref, target, label in roots
                           for event in ("enter", "return")], "unexpected linked target")
        require(not any(row[2:4] in (["100B8", "00000004"], ["100B8", "00000005"]) for row in traces),
                "native list reader fallback")
        for key in NAMES:
            # consumer.c uses the other extreme for an expected Int32.MinValue.
            if omit and key in SITES:
                expected_rows = [(2147483647 if x == -2147483648 else -2147483648, 5) for x in answers[key]]
            else:
                expected_rows = [(x, 0) for x in answers[key]]
            require([values[key, x] for x in INPUTS] == expected_rows, name + " " + key)
        for key, (method, pc, raw) in targets.items():
            entry = "Entry::" + key
            if omit:
                fault = f"  invoke: 0x{method} {pc}: unsupported constructed receiver [ListResize.dll!Entry.{key}]"
                require(log.splitlines().count(fault) == 5 and not any(r[4] == entry for r in traces),
                        "wrong first failure or side effects " + key)
            else:
                pair = [[entry, pc, op, token, entry, method] for op, token in (("6F", raw), ("100B8", "0000000B"))]
                require([r for r in traces if r[4] == entry and r[1] == pc] == pair * 5, "wrong Add path " + key)
        if name == "restore":
            for suffix in (".dispatch.tsv", ".managed.tsv", ".priority_plain.log"):
                require((out / ("baseline" + suffix)).read_bytes() == (out / ("restore" + suffix)).read_bytes(),
                        "restore mismatch")
    require(all(digest(p) == h for p, h in hashes.items()), "inputs changed")
    print("PASS 25 baseline, 15 rejected before execution, 10 controls, 25 restored per host")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=ROOT)
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--runtime", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    verify(args.source.resolve(), args.build.resolve(), args.runtime.resolve(), args.out.resolve())
