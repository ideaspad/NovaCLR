"""TASK-041. Differential check for CoreLib UTF-16 readers on Windows x64."""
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
using System.Text;

public static class Entry
{
    const string Bad = "\udc00\ud83dA\ud800\ud800B\udfff\udbff";
    const string Ok = "\U0001f680";
    static int At(int x) => x == 0 ? 0 : x == 1 ? 1 : x == -1 ? 3 : x < 0 ? 6 : 7;
    static int Details(ArgumentException e) => e.ParamName.Length * 1000 + e.Message.Length;

    public static int Pair(int x)
    {
        try { return char.ConvertToUtf32(x < 0 ? '!' : '\ud83d', x == 0 ? '\ude80' : '?'); }
        catch (ArgumentOutOfRangeException e) { return Details(e) + char.ConvertToUtf32(Ok, 0); }
    }
    public static int BadChar(int x)
    {
        try { return char.ConvertToUtf32(Bad, At(x)); }
        catch (ArgumentException e) { return Details(e) + char.ConvertToUtf32('\ud83d', '\ude80'); }
    }
    public static int BadRune(int x)
    {
        try { return Rune.GetRuneAt(Bad, At(x)).Value; }
        catch (ArgumentException e) { return Details(e) + Rune.GetRuneAt(Ok, 0).Value; }
    }
    public static int Offset(int x)
    {
        Rune r = Rune.ReplacementChar;
        try { return Rune.TryGetRuneAt(x == 0 ? null : "", x, out r) ? 1 : 2; }
        catch (ArgumentNullException e) { return 300000 + Details(e) + r.Value; }
        catch (ArgumentOutOfRangeException e) { return Details(e) + r.Value; }
    }
    public static int Reset(int x)
    {
        Rune r = Rune.ReplacementChar;
        if (Rune.TryGetRuneAt(Bad, At(x), out r)) return -1;
        int z = r.Value;
        if (!Rune.TryGetRuneAt(Ok, 0, out r)) return -2;
        int y = r.Value;
        if (Rune.TryGetRuneAt(Ok, 1, out r)) return -3;
        return z * 37 + y + r.Value;
    }
    public static int Out(int x)
    {
        Rune r = Rune.ReplacementChar;
        int a = Rune.TryCreate(x, out r) ? 1 : 2;
        int b = r.Value;
        int c = Rune.TryCreate('\ud800', out r) ? 3 : 4;
        int d = r.Value;
        int e = Rune.TryCreate('\udbff', '\udfff', out r) ? 5 : 6;
        return a * 10000000 + b + c * 1000 + d * 100 + e * 10 + r.Value;
    }
    public static int Valid(int x) => (Rune.IsValid(x) ? 1 : 2)
        + (Rune.IsValid((uint)x) ? 10 : 20) + (Rune.IsValid(0xd800) ? 100 : 200);

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        foreach (var f in new Func<int,int>[] { Pair, BadChar, BadRune, Offset, Reset, Out, Valid })
            Console.WriteLine("Entry\t" + f.Method.Name + "\t" + f(0) + "\t" + f(1) + "\t" + f(-1)
                              + "\t" + f(int.MinValue) + "\t" + f(int.MaxValue));
    }
}
"""


def rows(path):
    return [line.split("\t") for line in path.read_text("ascii").splitlines()]


# Caller MethodDefs, offsets, MemberRefs and CoreLib targets on SDK 10.0.403.
# An exception may precede a second call from the same catch block.
SITES = [
    ("Pair", 3, 0x19, 0x10, "0E77", 1, 4), ("Pair", 3, 0x2C, 0x11, "0E79", 4, 0),
    ("BadChar", 4, 0x0B, 0x11, "0E79", 0, 5), ("BadChar", 4, 0x22, 0x10, "0E77", 5, 0),
    ("BadRune", 5, 0x0B, 0x12, "4ADB", 0, 5), ("BadRune", 5, 0x26, 0x12, "4ADB", 5, 0),
    ("Offset", 6, 0x00, 0x14, "4ACC", 5, 0), ("Offset", 6, 0x14, 0x15, "4AEE", 0, 5),
    ("Reset", 7, 0x00, 0x14, "4ACC", 5, 0), ("Reset", 7, 0x13, 0x15, "4AEE", 5, 0),
    ("Reset", 7, 0x2C, 0x15, "4AEE", 5, 0), ("Reset", 7, 0x46, 0x15, "4AEE", 5, 0),
    ("Out", 8, 0x00, 0x14, "4ACC", 5, 0), ("Out", 8, 0x09, 0x16, "4AE8", 5, 0),
    ("Out", 8, 0x23, 0x17, "4AE6", 5, 0), ("Out", 8, 0x43, 0x18, "4AE7", 5, 0),
    ("Valid", 9, 0x01, 0x19, "4ADC", 5, 0), ("Valid", 9, 0x0D, 0x1A, "4ADD", 5, 0),
    ("Valid", 9, 0x20, 0x19, "4ADC", 5, 0),
]


def check(dll, out):
    app = digest(dll)
    audit, trace = rows(out / "positive.audit"), rows(out / "positive.managed")
    require([r[1] for r in rows(out / "cases.tsv")] == list(dict.fromkeys(s[0] for s in SITES)),
            "reference inventory")
    require(not any(r[2] == "1005E" or (r[2] == "10082" and r[3] != "00000010") for r in audit),
            "unexpected native character operation")
    names = {"4ACC": "get_ReplacementChar", "4ADB": "GetRuneAt", "4AEE": "TryGetRuneAt",
             "4ADC": "IsValid", "4ADD": "IsValid", "4AE6": "TryCreate", "4AE7": "TryCreate",
             "4AE8": "TryCreate"}
    for caller, owner, offset, raw, method, ret, unwind in SITES:
        entry, token, il = "Entry::" + caller, f"060000{owner:02X}", f"IL_{offset:04X}"
        target = "0600" + method
        name = "System.Text.Rune::" + names[method] if method in names else "System.Char::ConvertToUtf32"
        prefix = [entry, app, token, il, f"0A0000{raw:02X}", CORE, target, name]
        events = Counter(r[-1] for r in trace if r[:-1] == prefix)
        require(events == Counter({"enter": ret + unwind, "return": ret, "unwind": unwind}),
                f"{caller} {il} frames")
        dispatch = Counter(r[2] for r in audit if r[:2] == [name, il] and r[3:] == [target, entry, token])
        require(dispatch == Counter({"20000": ret, "20001": unwind}), f"{caller} {il} dispatch")
    inside = [r for r in trace if r[1] == r[5] == CORE]
    calls = Counter((r[6], r[-1]) for r in inside)
    for method, n in {"06004ADF": 30, "06004AEF": 32, "06004ABE": 32, "06004B6B": 10,
                      "06004AE9": 5, "06000E78": 4, "060024B3": 4, "060024B4": 5}.items():
        require(calls[(method, "enter")] == n, method + " nested IL")
    require(calls[("06001F57", "service")] == 5, "single-argument SR.Format")


def wrong_type(host, images, dll, out):
    # SDK 10.0.403 emits TypeRef 16 for System.Text.Rune, 29 for System.Int32.
    # Replace the coded token only. Both value types have size four on x64.
    original = dll.read_bytes()
    cases = (out / "cases.tsv").read_bytes().splitlines(keepends=True)
    for label, sig, method in [("result", "06 00 02 11 41 0E 08", b"BadRune"),
                               ("output", "08 00 03 02 0E 08 10 11 41", b"Reset")]:
        value = bytes.fromhex(sig)
        require(original.count(value) == 1, label + " MemberRef")
        invalid = out / (label + ".dll")
        invalid.write_bytes(original.replace(value, value.replace(b"\x41", b"\x75")))
        chosen = out / (label + ".tsv")
        chosen.write_bytes(next(x for x in cases if x.split(b"\t")[1] == method))
        audit, managed = out / (label + ".audit"), out / (label + ".managed")
        loads = [arg for image in images for arg in ("--load", image)]
        result = subprocess.run([host, *loads, invalid, chosen, audit, managed],
                                capture_output=True, timeout=120)
        log = result.stdout + result.stderr
        (out / (label + ".log")).write_bytes(log)
        require(result.returncode == 1 and log.count(b"actual=-2147483648 status=5") == 5 and
                b"sentinel overwritten" not in log, label + " must fail before execution")
        require(not rows(audit) and not rows(managed), label + " reached execution")


def run(host, runtime, out):
    facade, core = framework(runtime)
    out.mkdir(parents=True)
    project = "<OutputType>Exe</OutputType><UseSharedCompilation>false</UseSharedCompilation>" + PROJECT
    dll = build(out / "app", "RuneReaders", CODE, project)
    ref = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", dll],
                         cwd=out, check=True, capture_output=True, timeout=90)
    require(not ref.stderr, "reference runtime diagnostic")
    cases = out / "cases.tsv"
    cases.write_bytes(ref.stdout)
    result = subprocess.run([host, "--load", facade, "--load", core, dll, cases,
                             out / "positive.audit", out / "positive.managed"],
                            capture_output=True, timeout=180)
    (out / "host.log").write_bytes(result.stdout + result.stderr)
    require(result.returncode == 0 and not result.stderr and b"methods=7 rows=35 exceptions=0" in result.stdout,
            "unexpected host result")
    check(dll, out)
    wrong_type(host, (facade, core), dll, out)
    print("PASS original UTF-16 readers, malformed pairs, output slots and recovery")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("host", "runtime", "out"):
        parser.add_argument("--" + key, required=True, type=Path)
    args = parser.parse_args()
    run(args.host.resolve(), args.runtime.resolve(), args.out.resolve())
