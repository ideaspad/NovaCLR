"""TASK-032. Pin Char.CompareTo(Char) and Char.Equals(Char) to their actual CoreLib IL.

python -B tests/compat/bcl_audit/char_comparisons.py --hosts HOSTS --runtime FX --out NEW --phase removed
Windows x64, .NET 10.0.14, SDK 10.0.403, priority_plain and bcl_audit_host.
Use baseline, prefer and removed with the corresponding builds. A nonzero exit
indicates a setup error, value, status, dispatch or frame mismatch.
"""
import argparse
from pathlib import Path
import subprocess

from decimal_cases import CORE, INPUTS, PROJECT, answers, digest, invoke
from external_cases import build
from math_cases import choose
from migration import require
from scalar_cases import framework


# MethodDef, original IL, raw signature and former CharOp. Compare full signed
# differences, including values that do not fit in a signed 16-bit result.
OPS = {
    "CompareTo": ("06000E1F", "024903592A", "20010803", 35),
    "Equals": ("06000E1D", "024903FE012A", "20010203", 37),
}
PAIRS = (
    (0, 0), (0, 65535), (65535, 0), (65535, 65535), (0x8000, 0x7FFF),
    (0xD7FF, 0xD800), (0xD800, 0xD800), (0xDBFF, 0xDC00), (0xDFFF, 0xDFFE), (0xE000, 0xDFFF),
    (0x41, 0x61), (0xFF, 0x100), (0x100, 0xFF), (0x200B, 0x200B), (0xFEFF, 0xFFFE),
)
ORACLE = r"""
    private static void Row(string name, Converter<int, int> run)
    {
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Entry\t" + name + "\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
        var method = typeof(Entry).GetMethod(name);
        byte[] il = method.GetMethodBody().GetILAsByteArray();
        for (int i = 0; i + 4 < il.Length; ++i)
        {
            if ((il[i] != 0x28 && il[i] != 0x6F) || il[i + 4] != 0x0A) continue;
            int raw = BitConverter.ToInt32(il, i + 1);
            var target = method.Module.ResolveMethod(raw);
            if (target.IsStatic || target.Module != typeof(char).Module) throw new Exception(name);
            Console.Error.WriteLine($"{name}\t{method.MetadataToken:X8}\tIL_{i:X4}\t{il[i]:X2}\t{raw:X8}\t" +
                $"{target.MetadataToken:X8}\t{target.DeclaringType.FullName}::{target.Name}\t" +
                Convert.ToHexString(method.Module.ResolveSignature(raw)) + "\t" +
                Convert.ToHexString(target.GetMethodBody().GetILAsByteArray()));
        }
    }

    public static void Main()
    {
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14") throw new Exception();
        Console.Error.WriteLine(typeof(char).Assembly.Location);
"""


def prepare(out):
    entries, checks, kinds = [], [], {}
    for op in OPS:
        for first in range(0, len(PAIRS), len(INPUTS)):
            left, right = zip(*PAIRS[first:first + len(INPUTS)])
            for kind in (("Local", "Array", "Object") if not first else ("Local",)):
                name = f"{kind}{op}{first}"
                kinds[name] = op, kind
                prefix = f"char a = (char)({choose(list(map(str, left)))});"
                arg = "(object)null" if kind == "Object" else f"(char)({choose(list(map(str, right)))})"
                receiver = "a"
                if kind == "Array":
                    prefix += " var data = new char[1]; data[0] = a;"
                    receiver = "data[0]"
                result = f"{receiver}.{op}({arg})" + (" ? 1 : 0" if op == "Equals" else "")
                entries.append(f"    public static int {name}(int x) {{ {prefix} return {result}; }}")
                checks.append(f"        Row(nameof({name}), {name});")
    source = "\n".join(["using System;", "public static class Entry", "{", *entries, ORACLE, *checks, "    }", "}"])
    caller = build(out / "caller", "CharComparisons", source, "<OutputType>Exe</OutputType>" + PROJECT)
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                          timeout=90, capture_output=True, check=True)
    (out / "oracle.tsv").write_bytes(proc.stdout)
    core, *metadata = proc.stderr.decode("utf8").splitlines()
    require(digest(Path(core)) == CORE, "wrong reference CoreLib")
    (out / "sites.tsv").write_text("\n".join(metadata) + "\n", encoding="ascii")
    rows, sites = {}, {}
    for name, row, site in zip(kinds, proc.stdout.decode("ascii").splitlines(), metadata, strict=True):
        owner, method, *values = row.split("\t")
        require((owner, method) == ("Entry", name) and len(values) == len(INPUTS), "oracle inventory")
        rows[name] = list(map(int, values))
        key, method_id, il, opcode, raw, token, target, sig, body = site.split("\t")
        require(name == key, "site inventory")
        op, kind = kinds[name]
        if kind == "Object":
            expected = ("06000E1E", "2001081C") if op == "CompareTo" else ("06000E1C", "2001021C")
            require((token, sig) == expected and opcode == "28" and target == "System.Char::" + op,
                    "unexpected object overload " + name)
        else:
            require((token, body, sig) == OPS[op][:3] and opcode == "28" and target == "System.Char::" + op,
                    "unexpected reference body " + name)
        sites[name] = (method_id, il, opcode, raw, token, target)
    return caller, rows, sites, kinds


def verify(hosts, runtime, out, phase):
    fx = framework(runtime)
    out.mkdir(parents=True)
    caller, rows, sites, kinds = prepare(out)
    paths = [caller, *fx, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe", Path(__file__)]
    hashes = {p: digest(p) for p in paths}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p.name}\n" for p, h in hashes.items()), encoding="ascii")
    for label, images in (("full", fx), ("no-core", fx[:1]), ("no-facade", fx[1:]),
                          ("absent", []), ("restored", fx[::-1])):
        actual, dispatch, managed = invoke(hosts, out, label, images, caller, rows)
        expected, events = [], []
        for name, values in rows.items():
            op, kind = kinds[name]
            method, il, opcode, raw, token, target = sites[name]
            entry = "Entry::" + name
            if phase == "baseline" or kind == "Object":
                route = "legacy"
            elif len(images) == 2:
                route = "managed"
            else:
                route = "legacy" if phase == "prefer" and label != "no-core" else "reject"
            want = answers(name, values, route)
            require([actual[name, x] for x in INPUTS] == want, f"{label}/{name} status or value mismatch")
            if route == "reject":
                continue
            call = [entry, il, opcode, raw, entry, method]
            if route == "managed":
                selected = [target, il, "20000", token, entry, method]
                frame = [entry, hashes[caller], method, il, raw, CORE, token, target]
                events.extend([frame + ["enter"], frame + ["return"]] * len(INPUTS))
            else:
                old = OPS[op][3] + int(kind == "Object")
                selected = [entry, il, "10095", f"{old:08X}", entry, method]
            expected.extend([call, selected] * len(INPUTS))
        frames = [line.split("\t") for line in managed.read_text(encoding="ascii").splitlines()]
        require(dispatch == expected, label + " dispatch mismatch")
        require(frames == events, label + " managed trace mismatch")
        print("PASS", label, len(actual), "dispatch", len(dispatch), "events", len(frames), flush=True)
    require(all(digest(p) == h for p, h in hashes.items()), "input drift")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("hosts", "runtime", "out"):
        parser.add_argument("--" + arg, type=Path, required=True)
    parser.add_argument("--phase", choices=("baseline", "prefer", "removed"), required=True)
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(), args.phase)
