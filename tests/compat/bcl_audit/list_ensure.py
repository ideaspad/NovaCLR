"""Locate the current List<int>.EnsureCapacity boundary on .NET 10.0.14 x64.

From x64 Developer PowerShell in an MSVC Ninja Release build:
python -B tests/compat/bcl_audit/list_ensure.py --build BUILD --runtime FX --out NEW
Passing means the native dependency was reproduced, not that EnsureCapacity ran as IL.
"""
import argparse
from pathlib import Path
import subprocess

from decimal_cases import CORE, IMAGES, INPUTS, PROJECT, digest
from decimal_scale import capture
from external_cases import build
from list_add import COLLECTIONS, omit_list_entry
from migration import ROOT, require


CS = r"""
using System;
using System.Collections.Generic;

public static class Entry {
    public static int Empty(int x) {
        var a = new List<int>();
        return a.EnsureCapacity(x & 7);
    }
    public static int Existing(int x) {
        var a = new List<int>(7);
        a.Add(x);
        int result = a.EnsureCapacity(x & 7);
        return result * 100 + a.Capacity * 10 + a.Count;
    }
    public static int Grow(int x) {
        var a = new List<int>(3);
        var b = a;
        a.Add(x); a.Add(~x);
        int result = b.EnsureCapacity(4 + (x & 7));
        if (a[0] != x || a[1] != ~x) return -1;
        return result * 1000 + a.Capacity * 10 + a.Count;
    }
    public static int Negative(int x) {
        var a = new List<int>(3);
        a.Add(x);
        try { return a.EnsureCapacity(x | int.MinValue); }
        catch (ArgumentOutOfRangeException) { return a.Capacity * 10 + a.Count; }
    }
    public static int Control(int x) {
        var a = new List<int>(3);
        a.Add(x);
        return a.Capacity * 10 + a.Count;
    }
    public static void Main() {
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14") throw new Exception();
        var list = typeof(List<int>);
        var core = typeof(object).Module;
        var ensure = list.GetMethod("EnsureCapacity", [typeof(int)]);
        var capacity = list.GetProperty("Capacity").GetMethod;
        var count = list.GetProperty("Count").GetMethod;
        var il = ensure.GetMethodBody().GetILAsByteArray();
        if (ensure.Module != core || ensure.MetadataToken != 0x0600A460 ||
            Convert.ToHexString(core.ResolveSignature(ensure.MetadataToken)) != "20010808" ||
            Convert.ToHexString(il) !=
            "03162F091F161F0D2876240006027B4920000A8E69032F070203284F20000A027B4920000A8E692A")
            throw new Exception();
        var typeArgs = list.GenericTypeArguments;
        var fail = core.ResolveMethod(BitConverter.ToInt32(il, 9));
        var grow = core.ResolveMethod(BitConverter.ToInt32(il, 0x1b), typeArgs, null);
        if (fail.DeclaringType.FullName != "System.ThrowHelper" || fail.Name != "ThrowArgumentOutOfRangeException" ||
            grow.DeclaringType != list || grow.MetadataToken != 0x0600A461 || grow.Name != "Grow")
            throw new Exception();
        foreach (int pc in new [] {0x0e, 0x20}) {
            var field = core.ResolveField(BitConverter.ToInt32(il, pc+1), typeArgs, null);
            if (field.DeclaringType != list || field.Name != "_items" || field.FieldType != typeof(int[]))
                throw new Exception();
        }
        Console.Error.WriteLine(core.FullyQualifiedName);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var run in new Converter<int,int>[] {Empty, Existing, Grow, Negative, Control}) {
            var method = run.Method;
            var code = method.GetMethodBody().GetILAsByteArray();
            for (int pc = 0; pc + 5 <= code.Length; pc++) {
                if (code[pc] != 0x6f && code[pc] != 0x28) continue;
                int raw = BitConverter.ToInt32(code, pc+1);
                var target = method.Module.ResolveMethod(raw);
                if (target == ensure || target == capacity || target == count) {
                    if (raw >> 24 != 10 || target.Module != core ||
                        (target == ensure && Convert.ToHexString(method.Module.ResolveSignature(raw)) != "20010808"))
                        throw new Exception();
                    Console.Error.WriteLine($"{method.Name}\t{method.MetadataToken:X8}\tIL_{pc:X4}\t" +
                        $"{code[pc]:X2}\t{raw:X8}\t{target.MetadataToken:X8}\t{target.Name}");
                }
                pc += 4;
            }
            Console.WriteLine($"Entry\t{method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
        }
    }
}
"""

NAMES = ("Empty", "Existing", "Grow", "Negative", "Control")
ENSURE = ("0600A460", "EnsureCapacity")
READERS = [("0600A443", "get_Capacity"), ("0600A445", "get_Count")]
NATIVE = ["100B8", "00000007"]
ROW = b"""    {"EnsureCapacity", Op::EnsureCapacity, 'I', "I"},"""


def check(label, out, caller_hash, sites, answers, values, dispatch, frames):
    log = (out / (label + ".priority_plain.log")).read_text(encoding="utf-8").splitlines()
    roots = []
    omitted = label == "without"
    for name in NAMES:
        entry = "Entry::" + name
        calls = sites[name]
        blocked = omitted and name != "Control"
        for x, result in zip(INPUTS, answers[name], strict=True):
            require(values[name, x] == ((-2147483648, 5) if blocked else (result, 0)), label + " " + name)
        if name != "Control":
            method, pc, op, raw, _, _ = calls[0]
            if blocked:
                reason = f"  invoke: 0x{method} {pc}: unsupported constructed receiver [ListEnsure.dll!Entry.{name}]"
                require(log.count(reason) == len(INPUTS) and not any(r[4] == entry for r in dispatch),
                        "wrong rejection site or prior execution " + name)
                continue
            pair = [[entry, pc, code, operand, entry, method] for code, operand in ((op, raw), NATIVE)]
            require([r for r in dispatch if r[4] == entry and r[1] == pc] == pair * len(INPUTS),
                    "wrong native path " + name)
        for _ in INPUTS:
            for method, pc, _, raw, token, target in calls:
                if token != ENSURE[0]:
                    roots.append((entry, caller_hash, method, pc, raw, CORE, token,
                                  "System.Collections.Generic.List`1::" + target))
    require(sum(r[2:4] == NATIVE for r in dispatch) == (0 if omitted else 20), "native count")
    require(not any(r[2:4] in (["100B8", "00000004"], ["100B8", "00000005"]) for r in dispatch),
            "reader fallback")
    require([f.row for f in frames] == roots and all(f.outcome == "return" and not f.children for f in frames),
            "unexpected linked execution")


def verify(source, build_dir, runtime, out):
    out.mkdir(parents=True)
    hosts = build_dir / "tests/compat/priority"
    images = {**IMAGES, "System.Collections.dll": COLLECTIONS}
    fx = [runtime / name for name in images]
    require(all(digest(path) == images[path.name] for path in fx), "framework drift")
    project = "<OutputType>Exe</OutputType><OutputPath>bin/Release/</OutputPath>" + PROJECT
    caller = build(out / "caller", "ListEnsure", CS, project)
    ref = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                         capture_output=True, timeout=90)
    (out / "oracle.tsv").write_bytes(ref.stdout)
    (out / "sites.tsv").write_bytes(ref.stderr)
    ref.check_returncode()
    core, *rows = ref.stderr.decode().splitlines()
    require(digest(Path(core)) == CORE, "reference implementation")
    answers = {name: list(map(int, values)) for _, name, *values in
               (line.split("\t") for line in ref.stdout.decode().splitlines())}
    require(tuple(answers) == NAMES and answers["Empty"] == [0, 4, 7, 0, 7] and
            answers["Existing"] == [771] * 5 and answers["Grow"] == [6062, 6062, 11112, 6062, 11112] and
            answers["Negative"] == answers["Control"] == [31] * 5, "oracle drift")
    sites = {name: [] for name in NAMES}
    for row in rows:
        name, *call = row.split("\t")
        sites[name].append(call)
    for name, calls in sites.items():
        expected = ([] if name == "Control" else [ENSURE]) + ([] if name == "Empty" else READERS)
        require([tuple(call[4:]) for call in calls] == expected, "site drift " + name)
    inputs = [*fx, caller, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe", build_dir / "novaclr.lib",
              source / "src/vm/typed/list_value.cpp", Path(__file__), Path(__file__).with_name("list_add.py")]
    hashes = {path: digest(path) for path in inputs}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p}\n" for p, h in hashes.items()), encoding="utf-8")
    for label in ("baseline", "without", "restore"):
        if label == "without":
            omit_list_entry(source, build_dir, out, ROW)
        observed = capture(out if label == "without" else hosts, fx, out, caller, label, NAMES, answers)
        check(label, out, hashes[caller], sites, answers, *observed)
    for suffix in (".dispatch.tsv", ".managed.tsv", ".priority_plain.log", ".bcl_audit_host.log"):
        require((out / ("baseline" + suffix)).read_bytes() == (out / ("restore" + suffix)).read_bytes(),
                "restore drift " + suffix)
    require(all(digest(p) == h for p, h in hashes.items()), "input drift")
    print("PASS native EnsureCapacity dependency: 25 matched, 20 pre-execution rejections, 5 controls, 25 restored")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=ROOT)
    for key in ("build", "runtime", "out"):
        parser.add_argument("--" + key, required=True, type=Path)
    args = parser.parse_args()
    verify(args.source.resolve(), args.build.resolve(), args.runtime.resolve(), args.out.resolve())
