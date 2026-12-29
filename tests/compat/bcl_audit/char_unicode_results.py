"""TASK-032/041. Verify five UnicodeCategory results and reject a second I4 enum.

Run with the Windows x64 10.0.14 reference images, C# 14 SDK and the audit host.
Only the oracle uses dotnet. The host receives a standard DLL and the two images.
"""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

from decimal_cases import CORE, PROJECT, digest
from external_cases import build
from migration import require
from scalar_cases import framework


CODE = r"""
using System;
using System.Globalization;

public static class Entry
{
    const string Text = "\u00e9\u4e2d\ud801\udc00\ud800";
    static int At(int x) => x == 0 ? 0 : x == 1 ? 1 : x == -1 ? 2 : x < 0 ? 3 : 4;

    public static int CharString(int x) => (int)char.GetUnicodeCategory(Text, At(x));
    public static int InfoString(int x) => (int)CharUnicodeInfo.GetUnicodeCategory(Text, At(x));
    public static int CharUnit(int x) => (int)char.GetUnicodeCategory(Text[At(x)]);
    public static int InfoUnit(int x) => (int)CharUnicodeInfo.GetUnicodeCategory(Text[At(x)]);
    public static int InfoPoint(int x) =>
        (int)CharUnicodeInfo.GetUnicodeCategory(x == 0 ? 0 : x == 1 ? 0xD800 : x == -1 ? 0x10400 :
                                                x < 0 ? 0x10FFFF : 0x1F680);

    public static int CharBounds(int x)
    {
        try { return (int)char.GetUnicodeCategory(x == 0 ? null : "", x); }
        catch (ArgumentNullException e) { return 100 + e.ParamName.Length; }
        catch (ArgumentOutOfRangeException e) { return 200 + e.ParamName.Length; }
    }
    public static int InfoBounds(int x)
    {
        try { return (int)CharUnicodeInfo.GetUnicodeCategory(x == 0 ? null : "", x); }
        catch (ArgumentNullException e) { return 100 + e.ParamName.Length; }
        catch (ArgumentOutOfRangeException e) { return 200 + e.ParamName.Length; }
    }
    public static int PointBounds(int x)
    {
        try { return (int)CharUnicodeInfo.GetUnicodeCategory(x == 0 ? 0x110000 : x); }
        catch (ArgumentOutOfRangeException e) { return 200 + e.ParamName.Length; }
    }

    public static UnicodeCategory Correct(string s, int i) => default;
    public static CalendarWeekRule OtherEnum(string s, int i) => default;

    public static void Main()
    {
        foreach (var name in new[] { "Correct", "OtherEnum" })
        {
            var method = typeof(Entry).GetMethod(name);
            if (Enum.GetUnderlyingType(method.ReturnType) != typeof(int)) throw new Exception();
            Console.Error.WriteLine(Convert.ToHexString(method.Module.ResolveSignature(method.MetadataToken)));
        }
        foreach (var f in new Func<int,int>[] { CharString, InfoString, CharUnit, InfoUnit, InfoPoint,
                                                CharBounds, InfoBounds, PointBounds })
            Console.WriteLine("Entry\t" + f.Method.Name + "\t" + f(0) + "\t" + f(1) + "\t" + f(-1)
                              + "\t" + f(int.MinValue) + "\t" + f(int.MaxValue));
    }
}
"""


# MethodDef, IL offset and raw MemberRef in the compiled caller, then the
# actual CoreLib MethodDef and number of exceptional returns, before the catch.
SITES = {
    "CharString": ("06000002", "IL_000B", "0A00000D", "06000E6D", 0),
    "InfoString": ("06000003", "IL_000B", "0A00000E", "0600338B", 0),
    "CharUnit": ("06000004", "IL_0010", "0A000010", "06000E6C", 0),
    "InfoUnit": ("06000005", "IL_0010", "0A000011", "06003389", 0),
    "InfoPoint": ("06000006", "IL_002C", "0A000012", "0600338A", 0),
    "CharBounds": ("06000007", "IL_000C", "0A00000D", "06000E6D", 5),
    "InfoBounds": ("06000008", "IL_000C", "0A00000E", "0600338B", 5),
    "PointBounds": ("06000009", "IL_000B", "0A000012", "0600338A", 4),
}


def rows(path):
    return [line.split("\t") for line in path.read_text("ascii").splitlines()]


def exercise(host, images, dll, cases, out, label, invalid=False):
    dispatch, managed = out / (label + ".audit"), out / (label + ".managed")
    loads = [arg for image in images for arg in ("--load", image)]
    result = subprocess.run([host, *loads, dll, cases, dispatch, managed], capture_output=True, timeout=180)
    (out / (label + ".stdout")).write_bytes(result.stdout)
    (out / (label + ".stderr")).write_bytes(result.stderr)
    report = (result.stdout + result.stderr).decode("utf-8")
    require("sentinel overwritten" not in report, report)
    if invalid:
        require(result.returncode == 1 and report.count("actual=-2147483648 status=5") == 10, report)
        require(not rows(dispatch) and not rows(managed), label + " reached execution")
        return
    require(result.returncode == 0 and not result.stderr and "methods=8 rows=40 exceptions=0" in report, report)
    audit, trace, caller = rows(dispatch), rows(managed), digest(dll)
    require(not any(row[2] == "1005E" for row in audit), "legacy Char operation")
    for op, (method, il, reference, target, errors) in SITES.items():
        entry = "Entry::" + op
        owner = "System.Char" if op.startswith("Char") else "System.Globalization.CharUnicodeInfo"
        name = owner + "::GetUnicodeCategory"
        require("PASS " + entry + " 5" in report, report)
        expected = Counter({"20000": 5 - errors, "20001": errors})
        actual = Counter(r[2] for r in audit if r[:2] == [name, il] and r[3:] == [target, entry, method])
        require(actual == expected, op + " dispatch")
        prefix = [entry, caller, method, il, reference, CORE, target, name]
        events = Counter(r[-1] for r in trace if r[:-1] == prefix)
        require(events == Counter({"enter": 5, "return": 5 - errors, "unwind": errors}), op + " frames")
    nested = Counter(r[6] for r in trace if r[1] == CORE and r[5] == CORE and r[-1] == "enter")
    require(nested["0600338F"] == 9 and nested["06004B75"] == 14, "decoder or code point validation")


def verify(host, runtime, out, dll):
    images = framework(runtime)
    oracle = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", dll],
                            capture_output=True, check=True, timeout=90)
    cases = out / "cases.tsv"
    cases.write_bytes(oracle.stdout)
    require([r[1] for r in rows(cases)] == list(SITES), "unexpected reference cases")
    exercise(host, images, dll, cases, out, "positive")

    # Shape methods in the actual client expose the interned CLI signatures.
    # The indexed MemberRefs share their blob. Change only the encoded return
    # TypeRef, preserving the owner, arguments, calling convention and all IL.
    (out / "shapes.txt").write_bytes(oracle.stderr)
    correct, wrong = (bytes.fromhex(line) for line in oracle.stderr.decode("ascii").splitlines())
    require(correct != wrong and len(correct) == len(wrong) < 128 and
            correct[:3] == wrong[:3] == b"\x00\x02\x11" and
            correct[-2:] == wrong[-2:] == b"\x0e\x08", "unexpected value result")
    data = dll.read_bytes()
    length = bytes([len(correct)])
    require(data.count(length + correct) == 1 and data.count(length + wrong) == 1, "ambiguous signatures")
    invalid = out / "wrong.dll"
    invalid.write_bytes(data.replace(length + correct, length + wrong))
    indexed = out / "indexed.tsv"
    indexed.write_bytes(b"".join(oracle.stdout.splitlines(keepends=True)[:2]))
    exercise(host, images, invalid, indexed, out, "wrong", invalid=True)
    exercise(host, (), dll, indexed, out, "missing", invalid=True)
    print("PASS five GetUnicodeCategory overloads, 40 values, 10 wrong enum and 10 missing image rejections")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", required=True, type=Path)
    parser.add_argument("--runtime", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    options = parser.parse_args()
    work = options.out.resolve()
    work.mkdir(parents=True)
    project = "<OutputType>Exe</OutputType><UseSharedCompilation>false</UseSharedCompilation>" + PROJECT
    client = build(work / "app", "CategoryBound", CODE, project)
    verify(options.host.resolve(), options.runtime.resolve(), work, client)
