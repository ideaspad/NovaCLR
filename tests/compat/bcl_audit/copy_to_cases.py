"""Check non-generic CopyTo errors and recovery against .NET 10.0.14.

Run python -B tests/compat/bcl_audit/copy_to_cases.py --hosts <priority bin>
--runtime <10.0.14> --out <fresh directory>. The caller is separate from Priority.dll.
"""
import argparse
import csv
import hashlib
from pathlib import Path
import subprocess

from exception_cases import invoke
from external_cases import build
from migration import EVIDENCE, require
from scalar_cases import framework


INPUTS = (0, 1, -1, -2147483648, 2147483647)
CAUGHT = ("QueueNull", "StackNull", "BitsNull", "Names", "Index")
ESCAPES = ("QueueEscape", "StackEscape", "BitsEscape")
CALLER = r"""
using System;
using System.Collections;
using System.Globalization;

public static class Entry
{
    private static int effects;
    private static int Once(int x) { effects++; return x; }

    // Compare the complete invariant message, independently confirmed in Main.
    private static int Observe(ArgumentNullException e) =>
        (e.ParamName == "array" ? 1 : 0) |
        (e.Message == "Value cannot be null. (Parameter 'array')" ? 2 : 0) |
        (e.HResult == unchecked((int)0x80004003) ? 4 : 0) |
        (e.InnerException == null ? 8 : 0);

    public static int QueueNull(int x)
    {
        var q = new Queue();
        q.Enqueue(x);
        int result = effects = 0;
        try { q.CopyTo(null, Once(x)); }
        catch (ArgumentNullException e) { result = Observe(e); }
        var dest = new object[2];
        q.CopyTo(dest, 1);
        return result | (effects == 1 ? 16 : 0) |
            (q.Count == 1 && dest[0] == null && (int)dest[1] == x ? 32 : 0);
    }

    public static int StackNull(int x)
    {
        var s = new Stack();
        s.Push(x);
        int result = effects = 0;
        try { s.CopyTo(null, Once(x)); }
        catch (ArgumentNullException e) { result = Observe(e); }
        var dest = new object[2];
        s.CopyTo(dest, 1);
        return result | (effects == 1 ? 16 : 0) |
            (s.Count == 1 && dest[0] == null && (int)dest[1] == x ? 32 : 0);
    }

    public static int BitsNull(int x)
    {
        var bits = new BitArray(1, true);
        int result = effects = 0;
        try { bits.CopyTo(null, Once(x)); }
        catch (ArgumentNullException e) { result = Observe(e); }
        var dest = new int[2];
        bits.CopyTo(dest, 1);
        return result | (effects == 1 ? 16 : 0) |
            (bits.Count == 1 && dest[0] == 0 && dest[1] == 1 ? 32 : 0);
    }

    public static int Names(int x)
    {
        int n = new ArgumentNullException(null).ParamName == null ? 1 : 0;
        if (new ArgumentNullException("").ParamName == "") n |= 2;
        try { ArgumentNullException.ThrowIfNull((object)null, null); }
        catch (ArgumentNullException e) { if (e.ParamName == null) n |= 4; }
        try { ArgumentNullException.ThrowIfNull((object)null, ""); }
        catch (ArgumentNullException e) { if (e.ParamName == "") n |= 8; }
        return n;
    }

    public static int Index(int x)
    {
        var q = new Queue();
        var s = new Stack();
        var b = new BitArray(1, true);
        var dest = new object[1];
        var bits = new int[1];
        q.Enqueue(x);
        s.Push(x);
        int n = 0;
        try { q.CopyTo(dest, -1); } catch (ArgumentOutOfRangeException) { n |= 1; }
        try { s.CopyTo(dest, -1); } catch (ArgumentOutOfRangeException) { n |= 2; }
        try { b.CopyTo(bits, -1); } catch (ArgumentOutOfRangeException) { n |= 4; }
        try { q.CopyTo(dest, 1); } catch (ArgumentException) { n |= 8; }
        try { s.CopyTo(dest, 1); } catch (ArgumentException) { n |= 16; }
        try { b.CopyTo(bits, 1); } catch (ArgumentException) { n |= 32; }
        return n | (dest[0] == null && bits[0] == 0 ? 64 : 0);
    }

    public static int QueueEscape(int x) { new Queue().CopyTo(null, x); return 1; }
    public static int StackEscape(int x) { new Stack().CopyTo(null, x); return 1; }
    public static int BitsEscape(int x) { new BitArray(1).CopyTo(null, x); return 1; }

    public static int Recovery(int x)
    {
        var q = new Queue();
        q.Enqueue(x);
        var dest = new object[1];
        q.CopyTo(dest, 0);
        return (int)dest[0];
    }

    // SDK only. Read the Release caller's final CopyTo call before ldc.i4.1 and ret.
    private static void Site(Converter<int, int> test, Type owner)
    {
        var method = test.Method;
        var il = method.GetMethodBody().GetILAsByteArray();
        int offset = il.Length - 7;
        int token = BitConverter.ToInt32(il, offset + 1);
        if (il[offset] is not (0x28 or 0x6f) || il[^2] != 0x17 || il[^1] != 0x2a ||
            method.Module.ResolveMethod(token) != owner.GetMethod("CopyTo", [typeof(Array), typeof(int)]))
            throw new Exception(method.Name);
        Console.Error.WriteLine($"{method.Name}\t{method.MetadataToken:X8}\tIL_{offset:X4}\t{il[offset]:X2}\t{token:X8}");
    }

    public static void Main()
    {
        CultureInfo.CurrentCulture = CultureInfo.CurrentUICulture = CultureInfo.InvariantCulture;
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Converter<int, int>[] cases = [QueueNull, StackNull, BitsNull, Names, Index];
        foreach (var f in cases)
            Console.WriteLine("Entry\t" + f.Method.Name + "\t" + string.Join("\t", Array.ConvertAll(inputs, f)));
        Converter<int, int>[] escapes = [QueueEscape, StackEscape, BitsEscape];
        Type[] owners = [typeof(Queue), typeof(Stack), typeof(BitArray)];
        for (int i = 0; i < escapes.Length; i++)
        {
            var f = escapes[i];
            Site(f, owners[i]);
            Console.Write("Entry\t" + f.Method.Name);
            foreach (int x in inputs)
            {
                try { f(x); throw new Exception(f.Method.Name); }
                catch (ArgumentNullException e) when (Observe(e) == 15) { Console.Write("\t0"); }
            }
            Console.WriteLine();
        }
        Console.WriteLine("Entry\tRecovery\t" + string.Join("\t", Array.ConvertAll(inputs, Recovery)));
    }
}
"""


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def prepare(out):
    out.mkdir(parents=True)
    caller = build(out / "caller", "CopyCaller", CALLER,
                   "<OutputType>Exe</OutputType><LangVersion>14.0</LangVersion>"
                   "<DebugType>none</DebugType></PropertyGroup>")
    sdk = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                         capture_output=True, timeout=90)
    (out / "sites.tsv").write_bytes(sdk.stderr)
    require(sdk.returncode == 0, sdk.stderr.decode("utf-8", "replace"))
    rows = sdk.stdout.splitlines(keepends=True)
    names = CAUGHT + ESCAPES + ("Recovery",)
    values = [(n,) * 5 for n in (63, 63, 63, 15, 127, 0, 0, 0)] + [INPUTS]
    expected = [["Entry", name, *map(str, group)] for name, group in zip(names, values, strict=True)]
    require([line.split("\t") for line in sdk.stdout.decode("utf-8").splitlines()] == expected, rows)
    (out / "cases.tsv").write_bytes(b"".join(rows[:len(CAUGHT)]))
    (out / "escapes.tsv").write_bytes(b"".join(rows[len(CAUGHT):]))
    return caller


def check_escapes(out, status, log):
    sites = [row.split("\t") for row in (out / "sites.tsv").read_text(encoding="utf-8").splitlines()]
    require(tuple(row[0] for row in sites) == ESCAPES, sites)
    trace = (out / "bcl_audit_host-escapes-raw.tsv").read_text(encoding="utf-8").splitlines()
    expected = ["PASS Entry::Recovery 5", "NovaCLR priority methods=4 rows=20 exceptions=15"]
    for name, method, il, op, token in sites:
        root = "Entry::" + name
        site = "\t".join([root, il, op, token, root, method])
        require(trace.count(site) == 5, "missing CopyTo calls at " + site)
        for x in INPUTS:
            expected.append(f"{root} input={x} expected=0 actual=-2147483648 status=6")
            origin = (" origin=0x06000C9D IL_0006 [System.Private.CoreLib.dll!System.ArgumentNullException.Throw]"
                      if name == "BitsEscape" else "")
            expected.append(f"  invoke: 0x{method} {il}: System.ArgumentNullException [CopyCaller.dll!Entry.{name}]{origin}")
    require(status == 1 and log.splitlines() == expected, log)


def verify(hosts, runtime, out):
    images = framework(runtime)
    with (EVIDENCE / "loads.csv").open(encoding="utf-8") as stream:
        locked = {r["file"]: r["sha256"] for r in csv.DictReader(stream)}
    for name in ("System.Collections.NonGeneric.dll", "System.Collections.dll"):
        require(digest(runtime / name) == locked[name], name)
        images.append(runtime / name)
    caller = prepare(out)
    binaries = [hosts / name for name in ("priority_plain.exe", "bcl_audit_host.exe")]
    files = [caller, *images, *binaries, out / "cases.tsv", out / "escapes.tsv", out / "sites.tsv"]
    hashes = {path: digest(path) for path in files}
    (out / "inputs.sha256").write_text("".join(f"{sha}  {path.name}\n" for path, sha in hashes.items()),
                                      encoding="utf-8")
    for group in ("escapes", "cases"):
        plain, audit = [invoke(host, images, caller, out, group) for host in binaries]
        require(plain == audit, f"plain and audit differ for {group}, see {out}")
        status, log = plain
        if group == "escapes":
            check_escapes(out, status, log)
        else:
            expected = [f"PASS Entry::{name} 5" for name in CAUGHT]
            expected.append("NovaCLR priority methods=5 rows=25 exceptions=0")
            require(status == 0 and log.splitlines() == expected, log)
    require(all(digest(path) == sha for path, sha in hashes.items()), "changed inputs")
    print("PASS CopyTo on both hosts, 25 checked rows, 15 escapes with intact outputs and 5 recovery rows")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--runtime", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    options = parser.parse_args()
    verify(options.hosts.resolve(), options.runtime.resolve(), options.out.resolve())
