"""TASK-041. Check Unicode numeric, digit and decimal-digit readers on Windows x64.

Use SDK 10.0.403, runtime 10.0.14 and a fresh output folder. Reference-only
reflection saves the actual byte table so the native bounds probe can consume it.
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
using System.IO;
using System.Reflection;

public static class Entry
{
    private delegate ReadOnlySpan<byte> Table();
    const string Fractions = "\u2153\u0f33\ud835\udfd8\u00b2";
    const string Digits = "7\u0662\ud835\udfd8\u00b2";
    static int At(int x) => x == 0 ? 0 : x == 1 ? 1 : x == -1 ? 2 : x < 0 ? 3 : 4;
    static int Lo(double y) => (int)BitConverter.DoubleToInt64Bits(y);
    static int Hi(double y) => (int)(BitConverter.DoubleToInt64Bits(y) >> 32);

    public static int CharUnitLo(int x) => Lo(char.GetNumericValue(Fractions[At(x)]));
    public static int CharUnitHi(int x) => Hi(char.GetNumericValue(Fractions[At(x)]));
    public static int CharTextLo(int x) => Lo(char.GetNumericValue(Fractions, At(x)));
    public static int CharTextHi(int x) => Hi(char.GetNumericValue(Fractions, At(x)));
    public static int InfoUnitLo(int x) => Lo(CharUnicodeInfo.GetNumericValue(Fractions[At(x)]));
    public static int InfoUnitHi(int x) => Hi(CharUnicodeInfo.GetNumericValue(Fractions[At(x)]));
    public static int InfoTextLo(int x) => Lo(CharUnicodeInfo.GetNumericValue(Fractions, At(x)));
    public static int InfoTextHi(int x) => Hi(CharUnicodeInfo.GetNumericValue(Fractions, At(x)));
    public static int DigitUnit(int x) => CharUnicodeInfo.GetDigitValue(Digits[At(x)]);
    public static int DigitText(int x) => CharUnicodeInfo.GetDigitValue(Digits, At(x));
    public static int DecimalUnit(int x) => CharUnicodeInfo.GetDecimalDigitValue(Digits[At(x)]);
    public static int DecimalText(int x) => CharUnicodeInfo.GetDecimalDigitValue(Digits, At(x));
    public static int CharBounds(int x)
    {
        try { return (int)char.GetNumericValue(x == 0 ? null : "", x); }
        catch (ArgumentNullException e) { return 100 + e.ParamName.Length; }
        catch (ArgumentOutOfRangeException e) { return 200 + e.ParamName.Length; }
    }
    public static int DigitBounds(int x)
    {
        try { return CharUnicodeInfo.GetDigitValue(x == 0 ? null : "", x); }
        catch (ArgumentNullException e) { return 100 + e.ParamName.Length; }
        catch (ArgumentOutOfRangeException e) { return 200 + e.ParamName.Length; }
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        var getter = typeof(CharUnicodeInfo).GetMethod("get_NumericValues", BindingFlags.Static | BindingFlags.NonPublic);
        File.WriteAllBytes("values.bin", getter.CreateDelegate<Table>()().ToArray());
        foreach (var f in new Func<int,int>[] { CharUnitLo, CharUnitHi, CharTextLo, CharTextHi,
                InfoUnitLo, InfoUnitHi, InfoTextLo, InfoTextHi, DigitUnit, DigitText, DecimalUnit,
                DecimalText, CharBounds, DigitBounds })
            Console.WriteLine("Entry\t" + f.Method.Name + "\t" + f(0) + "\t" + f(1) + "\t" + f(-1)
                              + "\t" + f(int.MinValue) + "\t" + f(int.MaxValue));
    }
}
"""


# Ordered by caller MethodDef. The two number halves use the same MemberRef.
# All expected values, including both words of a Double, come from the SDK DLL.
SITES = {
    "CharUnitLo": ("0A00000F", "06000E6E"), "CharUnitHi": ("0A00000F", "06000E6E"),
    "CharTextLo": ("0A000010", "06000E6F"), "CharTextHi": ("0A000010", "06000E6F"),
    "InfoUnitLo": ("0A000011", "06003380"), "InfoUnitHi": ("0A000011", "06003380"),
    "InfoTextLo": ("0A000012", "06003382"), "InfoTextHi": ("0A000012", "06003382"),
    "DigitUnit": ("0A000013", "0600337B"), "DigitText": ("0A000014", "0600337C"),
    "DecimalUnit": ("0A000015", "06003378"), "DecimalText": ("0A000016", "06003379"),
    "CharBounds": ("0A000010", "06000E6F"), "DigitBounds": ("0A000014", "0600337C"),
}


def rows(path):
    return [line.split("\t") for line in path.read_text("ascii").splitlines()]


def check(dll, out):
    audit, trace = rows(out / "positive.audit"), rows(out / "positive.managed")
    caller = digest(dll)
    require(not any(r[2] == "1005E" for r in audit), "unexpected native Char operation")
    require([r[1] for r in rows(out / "cases.tsv")] == list(SITES), "reference inventory")
    for i, (op, (raw, target)) in enumerate(SITES.items(), 4):
        owner = "System.Char" if op.startswith("Char") else "System.Globalization.CharUnicodeInfo"
        method = ("GetDigitValue" if op.startswith("Digit") else
                  "GetDecimalDigitValue" if op.startswith("Decimal") else "GetNumericValue")
        name, entry = owner + "::" + method, "Entry::" + op
        token = f"{0x06000000 + i:08X}"
        bounds = op.endswith("Bounds")
        il = "IL_000C" if bounds else "IL_0010" if "Unit" in op else "IL_000B"
        dispatch = [name, il, "20001" if bounds else "20000", target, entry, token]
        require(audit.count(dispatch) == 5, op + " dispatch")
        prefix = [entry, caller, token, il, raw, CORE, target, name]
        expected = ["enter", "unwind" if bounds else "return"] * 5
        require([r[-1] for r in trace if r[:-1] == prefix] == expected, op + " frames")
    inside = [r for r in trace if r[1] == CORE and r[5] == CORE]
    entered = Counter(r[6] for r in inside if r[-1] == "enter")
    for token, calls in {"0600338F": 30, "06003384": 40, "0600339C": 40, "06003391": 60,
                         "06003398": 60, "06003399": 60, "0600339A": 60, "0600339B": 20,
                         "0600337D": 10, "0600337A": 10}.items():
        require(entered[token] == calls, token + " nested call count")
    reads = Counter((r[2], r[3], r[4]) for r in inside if r[-1] == "service" and r[6] == "06008379")
    require(reads == {("06003391", "IL_0038", "2B00022E"): 60,
                      ("06003384", "IL_0022", "2B000234"): 40}, "unaligned read types")


def run(host, probe, runtime, out):
    facade, core = framework(runtime)
    out.mkdir(parents=True)
    project = "<OutputType>Exe</OutputType><UseSharedCompilation>false</UseSharedCompilation>" + PROJECT
    dll = build(out / "app", "NumericReaders", CODE, project)
    ref = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", dll],
                         cwd=out, check=True, capture_output=True, timeout=90)
    require(not ref.stderr, "reference runtime diagnostic")
    cases = out / "cases.tsv"
    cases.write_bytes(ref.stdout)
    result = subprocess.run([host, "--load", facade, "--load", core, dll, cases,
                             out / "positive.audit", out / "positive.managed"],
                            capture_output=True, timeout=180)
    (out / "host.log").write_bytes(result.stdout + result.stderr)
    require(result.returncode == 0 and not result.stderr and b"methods=14 rows=70 exceptions=0" in result.stdout,
            "unexpected host result")
    check(dll, out)
    guard = subprocess.run([probe, core, "0600339C", "04002539", out / "values.bin"],
                           capture_output=True, timeout=120)
    (out / "bounds.log").write_bytes(guard.stdout + guard.stderr)
    require(guard.returncode == 0 and not guard.stderr and b"PASS 1 tables, 1416 bytes" in guard.stdout,
            "numeric table guard")
    require(b"PASS checked Double reads=1409 and generic read type guards" in guard.stdout,
            "missing checked Double probe")
    print("PASS eight numeric readers, 70 inputs, 1416 table bytes, unaligned and wrong-type controls")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("host", "probe", "runtime", "out"):
        parser.add_argument("--" + key, required=True, type=Path)
    args = parser.parse_args()
    run(args.host.resolve(), args.probe.resolve(), args.runtime.resolve(), args.out.resolve())
