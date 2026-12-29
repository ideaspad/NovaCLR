"""Trace UTF-16 string indexing against .NET 10.0.14, including invalid field/width controls.

python -B tests/compat/bcl_audit/string_chars.py --hosts HOSTS --runtime FX --out NEW
Add --baseline only when checking the previous native dispatch.
"""

import argparse
from collections import Counter
import hashlib
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[3]
sys.path[:0] = [str(ROOT / "tools/compat" / name) for name in ("bcl_audit", "coverage")]
from external_cases import build
from migration import require
from scalar_cases import args, framework

SOURCE = r"""using System;
using System.Reflection;
public static class Entry
{
    private static string Pick(int x) => x == 0 ? "\0" : x == 1 ? "\ud800" :
        x == -1 ? "\udfff" : x < 0 ? "\uffff" : "あ";

    public static int Unit(int x) => Pick(x)[0];
    public static int Pair(int x) => "a\U0001f340\0Z"[x == -1 ? 2 : x & 3];
    public static int Dynamic(int x)
    {
        var text = string.Concat(Pick(x), "\uFFFF");
        return (text.Length << 16) | text[1];
    }

    public static int Boundary(int x)
    {
        try { return "A"[x]; }
        catch (IndexOutOfRangeException) { return -1; }
    }

    public static int Empty(int x)
    {
        try { return ""[x]; }
        catch (IndexOutOfRangeException) { return -2; }
    }

    public static int Null(int x)
    {
        string text = null;
        try { return text[x]; }
        catch (NullReferenceException) { return -3; }
    }

    public static void Main()
    {
        var str = typeof(string);
        var m = str.GetMethod("get_Chars");
        var il = m.GetMethodBody().GetILAsByteArray();
        Console.Error.WriteLine(str.Assembly.Location);
        Console.Error.WriteLine($"{m.MetadataToken:X8} {Convert.ToHexString(il)}");
        foreach (int i in new[] { 10, 23 })
        {
            var method = m.Module.ResolveMethod(BitConverter.ToInt32(il,i));
            Console.Error.WriteLine($"{method.MetadataToken:X8} {method} {method.Attributes:D} {method.MethodImplementationFlags:D}");
        }
        int[] values = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var fn in new Converter<int,int>[] { Unit, Pair, Dynamic, Boundary, Empty, Null })
            Console.WriteLine("Entry\t" + fn.Method.Name + "\t" + string.Join("\t", Array.ConvertAll(values, fn)));
    }
}"""
INDEXER = bytes.fromhex("03027B8203000437052849240006027C8303000403E028BF01002B492A")
METHODS = ["Unit", "Pair", "Dynamic", "Boundary", "Empty", "Null"]


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def prepare(out, core):
    out.mkdir(parents=True)
    caller = build(out / "caller", "Caller", SOURCE,
                   "<OutputType>Exe</OutputType><LangVersion>14.0</LangVersion></PropertyGroup>")
    ref = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller], cwd=out,
                         capture_output=True, check=True, timeout=90)
    (out / "oracle.tsv").write_bytes(ref.stdout)
    (out / "metadata.txt").write_bytes(ref.stderr)
    location, getter, helper, add = ref.stderr.decode("utf-8").splitlines()
    require(digest(Path(location)) == digest(core), "wrong oracle image")
    require(getter == "060009E1 " + INDEXER.hex().upper() and helper.startswith("06002449 ") and
            add.startswith("06008364 "), "unexpected indexer or dependency")
    expected = [[0, 0xd800, 0xdfff, 0xffff, 0x3042], [97, 0xd83c, 0xdf40, 97, 0],
                [0x2ffff] * 5, [65, -1, -1, -1, -1], [-2] * 5, [-3] * 5]
    lines = [line.split("\t") for line in ref.stdout.decode("ascii").splitlines()]
    require(lines == [["Entry", name, *map(str, row)] for name, row in zip(METHODS, expected)], "oracle drift")
    return caller


def check_events(paths, caller, core, baseline):
    trace, managed = [p.read_text(encoding="utf-8").splitlines() for p in paths]
    require(sum(row.split("\t")[2] == "1000E" for row in trace) == (25 if baseline else 0),
            "native get_Chars dispatch")
    events = [row.split("\t") for row in managed]
    target, source = digest(core), digest(caller)
    counts = Counter()
    outcomes = Counter()
    for entry, origin, parent, pc, token, image, method, name, action in events:
        require(image == target and entry != "Entry::Null", "wrong image or null dereference")
        require(origin in (source, target), "unknown source")
        if method == "060009E2":
            require(origin == source and entry == "Entry::Dynamic", "unexpected get_Length")
        elif method == "060009E1":
            require(origin == source and token == "0A00000D" and name == "System.String::get_Chars",
                    "wrong accessor identity")
            if action != "enter":
                outcomes[entry, action] += 1
        elif method == "06008364":
            require((origin, parent, pc, token, name) == (target, "060009E1", "IL_0016", "2B0001BF",
                    "System.Runtime.CompilerServices.Unsafe::Add"), "wrong adjustment")
        elif method in ("06002449", "060015B8"):
            require(entry in ("Entry::Boundary", "Entry::Empty") and origin == target,
                    "unexpected throw path")
        counts[method, action] += 1
    expected = {("060009E2", "enter"): 5, ("060009E2", "return"): 5}
    if not baseline:
        require(outcomes == {
            ("Entry::Unit", "return"): 5, ("Entry::Pair", "return"): 5,
            ("Entry::Dynamic", "return"): 5, ("Entry::Boundary", "return"): 1,
            ("Entry::Boundary", "unwind"): 4, ("Entry::Empty", "unwind"): 5,
        }, "wrong exception branches")
        expected.update({("060009E1", "enter"): 25, ("060009E1", "return"): 16,
                         ("060009E1", "unwind"): 9, ("06008364", "service"): 16,
                         ("06002449", "enter"): 9, ("06002449", "throw"): 9,
                         ("06002449", "unwind"): 9, ("060015B8", "service"): 9})
    require(counts == expected, f"frame mismatch {counts}")


def compare(hosts, out, caller, images, label, rejection=0):
    traces = [out / f"{label}.{name}.tsv" for name in ("dispatch", "managed")]
    results = []
    for name in ("priority_plain", "bcl_audit_host"):
        extra = traces if name == "bcl_audit_host" else []
        proc = subprocess.run([hosts / (name + ".exe"), *args(images), caller, out / "oracle.tsv", *extra],
                              cwd=out, capture_output=True, timeout=120)
        (out / f"{label}.{name}.log").write_bytes(proc.stdout + proc.stderr)
        results.append((proc.returncode, proc.stdout, proc.stderr))
    require(results[0] == results[1], label + " host mismatch")
    rc, stdout, stderr = results[0]
    if rejection:
        require(rc == 1 and stderr.count(f"actual=-2147483648 status={rejection}".encode()) == 30,
                label + " did not reject every invocation")
        require(all(p.stat().st_size == 0 for p in traces), label + " had execution events")
    else:
        require(rc == 0 and not stderr and stdout.decode().splitlines() ==
                [f"PASS Entry::{k} 5" for k in METHODS] + ["NovaCLR priority methods=6 rows=30 exceptions=0"],
                "differential failed")
        if label in ("absent", "no-facade"):
            # The caller targets the facade. Without that AssemblyRef supplied,
            # verify the existing standalone path separately from linked IL.
            native = Counter(row.split("\t")[2] for row in traces[0].read_text().splitlines())
            require(native["1000E"] == 25 and native["1000D"] == 5 and not native["20000"]
                    and traces[1].stat().st_size == 0, label + " standalone path changed")
        else:
            check_events(traces, caller, images[-1], label == "baseline")
    print(label, "30 rows verified on both hosts")


def main():
    parser = argparse.ArgumentParser()
    for name in ("hosts", "runtime", "out"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--baseline", action="store_true")
    options = parser.parse_args()
    hosts, out = options.hosts.resolve(), options.out.resolve()
    facade, core = framework(options.runtime.resolve())
    caller = prepare(out, core)
    compare(hosts, out, caller, [facade, core], "baseline" if options.baseline else "linked")
    if options.baseline:
        return
    compare(hosts, out, caller, [], "absent")
    compare(hosts, out, caller, [core], "no-facade")
    compare(hosts, out, caller, [facade], "no-core", 5)
    data = core.read_bytes()
    require(data.count(INDEXER) == 1, "indexer mutation drift")
    # Redirect ldflda to _stringLength, or replace the unsigned char read
    # with a wide read, signed read or write through the readonly borrow.
    for label, offset, new_byte, error in (
        ("field", 16, 0x82, 5), ("width", 27, 0x4b, 3),
        ("signed", 27, 0x48, 5), ("write", 27, 0x53, 5),
    ):
        altered = out / label / core.name
        altered.parent.mkdir()
        patch = bytearray(INDEXER)
        patch[offset] = new_byte
        altered.write_bytes(data.replace(INDEXER, patch))
        compare(hosts, out, caller, [facade, altered], label, error)


if __name__ == "__main__":
    main()
