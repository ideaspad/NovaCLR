"""Observe String.IsNullOrWhiteSpace and its UTF-16 and Unicode-table children on .NET 10.0.14.

python -B tests/compat/bcl_audit/string_whitespace.py --hosts HOSTS --runtime FX --out NEW
Use --baseline only on pre-migration hosts. --preferred OLD verifies the hosts that already ran
CoreLib when registered and still bound both declarations natively with no System.Runtime.
Link string_search_recovery.c with the new library and pass --recovery if outside HOSTS.
"""
import argparse
import json
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[3]
sys.path[:0] = [str(ROOT / "tools/compat" / name) for name in ("bcl_audit", "coverage")]
from char_whitespace import whitespace_events
from external_cases import build
from migration import require
from scalar_cases import framework
from string_char_edges import CORE_SHA, MVID, digest, invoke, patch, reject


POSITIVE = "\t\n\v\f\r \x85\xa0\u1680" + "".join(map(chr, range(0x2000, 0x200B))) + "\u2028\u2029\u202f\u205f\u3000"
CASES = {
    "Simple": [None, "", " ", "\t \r\n", "\0 "],
    "Latin": ["\xa0", "\x85", "\v\f ", "\x1c", "\xad"],
    "Wide": ["\u1680", "\u2003\u202f", "\u3000", "\u200b", "\ufeff"],
    "Stop": ["\xa0a\u3000", "  \0\t", "\ud800", "\ud83d\ude00", " \u2028\u2029"],
    "Groups": [POSITIVE[start:start + 5] for start in range(0, 25, 5)],
    "Boundary": ["\u167f", "\u180e", "\u200c", "\u2060", "\u3001"],
    "Padded": [None, "", "\t", "\u2007", "\u2007\udfff "],
    "Empty": [None, "", "\0", "\u3000", "A"],
}
SOURCE = r"""using System;
using System.Reflection;

public static class Entry
{
@METHODS@
    private static void Report(MethodBase method)
    {
        var body = method.GetMethodBody();
        int locals = body.LocalSignatureMetadataToken;
        Console.Error.WriteLine(string.Join(" ", method.DeclaringType.FullName + "::" + method.Name,
            method.MetadataToken.ToString("X8"), Convert.ToHexString(method.Module.ResolveSignature(method.MetadataToken)),
            method.Attributes.ToString("D"), method.MethodImplementationFlags.ToString("D"),
            locals == 0 ? "-" : Convert.ToHexString(method.Module.ResolveSignature(locals)),
            Convert.ToHexString(body.GetILAsByteArray())));
    }

    public static void Main()
    {
        var str = typeof(string);
        Console.Error.WriteLine(str.Assembly.Location);
        Console.Error.WriteLine(str.Module.ModuleVersionId);
        Report(str.GetMethod(nameof(string.IsNullOrWhiteSpace), [str]));
        Report(str.GetMethod(nameof(string.IsNullOrEmpty), [str]));
        Report(str.GetMethod("get_Length"));
        Report(str.GetMethod("get_Chars"));
        Report(typeof(char).GetMethod(nameof(char.IsWhiteSpace), [typeof(char)]));
        for (int i = 0; i <= char.MaxValue; ++i)
            if (char.IsWhiteSpace((char)i)) Console.Error.WriteLine($"White {i:X4}");
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var fn in new Converter<int, int>[] { @ENTRIES@ })
        {
            Report(fn.Method);
            Console.WriteLine("Entry\t" + fn.Method.Name + "\t" + string.Join("\t", Array.ConvertAll(inputs, fn)));
        }
    }
}
"""


def source():
    methods = []
    for name, cases in CASES.items():
        require(len(cases) == 5, "five inputs required")
        a, b, c, d, e = map(json.dumps, cases)
        selector = f"Pick{name}"
        methods.append(f"    private static string {selector}(int x) => x == 0 ? {a} : x == 1 ? {b} :"
                       f" x == -1 ? {c} : x < 0 ? {d} : {e};")
        argument = f"{selector}(x)"
        if name == "Padded":
            argument = 'string.Concat(" ", ' + argument + r', "\t")'
        method = "IsNullOrEmpty" if name == "Empty" else "IsNullOrWhiteSpace"
        methods.append(f"    public static int {name}(int x) => string.{method}({argument}) ? 1 : 0;")
    return SOURCE.replace("@METHODS@", "\n".join(methods)).replace("@ENTRIES@", ", ".join(CASES))


def prepare(out):
    out.mkdir(parents=True)
    caller = build(out / "caller", "StringWhitespace", source(),
                   "<OutputType>Exe</OutputType><LangVersion>14.0</LangVersion></PropertyGroup>")
    process = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller], cwd=out,
                             capture_output=True, check=True, timeout=90)
    (out / "metadata.txt").write_bytes(process.stderr)
    (out / "oracle.tsv").write_bytes(process.stdout)
    return caller


WHITE_IL = "022D02172A160A2B1402066FE1090006283A0E00062D02162A0617580A06026FE209000632E3172A"
CHARS_IL = "03027B8203000437052849240006027C8303000403E028BF01002B492A"
WHITE, EMPTY, LENGTH, CHARS = "060009BD", "060009BC", "060009E2", "060009E1"
NAMES = {WHITE: "IsNullOrWhiteSpace", EMPTY: "IsNullOrEmpty", LENGTH: "get_Length", CHARS: "get_Chars"}
EXPECTED = ["11110", "11100", "11100", "00001", "11111", "00000", "11110", "11000"]


def verify_inputs(folder, core):
    lines = (folder / "metadata.txt").read_text(encoding="utf8").splitlines()
    require(digest(Path(lines[0])) == digest(core) == CORE_SHA and lines[1] == MVID, "reference CoreLib drift")
    require(lines[2:7] == [
        f"System.String::IsNullOrWhiteSpace {WHITE} 0001020E 150 0 070108 {WHITE_IL}",
        f"System.String::IsNullOrEmpty {EMPTY} 0001020E 150 0 - 022C0A026FE209000616FE012A172A",
        f"System.String::get_Length {LENGTH} 200008 2182 0 - 027B820300042A",
        f"System.String::get_Chars {CHARS} 20010308 2182 0 - {CHARS_IL}",
        "System.Char::IsWhiteSpace 06000E3A 00010203 150 0 - 0228180E00062C070228390E00062A02287F3300062A",
    ], "CoreLib signature, body or local changed")
    # The external reference enumerates all 65536 UTF-16 units. NovaCLR executes
    # the cases above, which include all positives in five nonempty groups.
    require(lines[7:-len(CASES)] == [f"White {ord(c):04X}" for c in POSITIVE], "whitespace set changed")
    require("".join(CASES["Groups"]) == POSITIVE, "incomplete positive cases")
    expected_rows = ["\t".join(["Entry", name, *values]) for name, values in zip(CASES, EXPECTED, strict=True)]
    require((folder / "oracle.tsv").read_text(encoding="ascii").splitlines() == expected_rows, "oracle drift")
    owners = {}
    for name, line in zip(CASES, lines[-len(CASES):], strict=True):
        method, token, sig, flags, impl, local, il = line.split()
        require(method == "Entry::" + name and (sig, flags, impl, local) == ("00010808", "150", "0", "-"),
                f"caller shape changed for {name}")
        owners[name] = token, bytes.fromhex(il)
    return owners


def tree(entry, method, site, raw, image, key, text):
    root = [entry, image, method, site, raw, CORE_SHA, key, "System.String::" + NAMES[key]]
    yield root + ["enter"]

    def read(offset, target):
        edge = [entry, CORE_SHA, key, offset, target, CORE_SHA, target, "System.String::" + NAMES[target]]
        yield edge + ["enter"]
        if target == CHARS:
            yield [entry, CORE_SHA, CHARS, "IL_0016", "2B0001BF", CORE_SHA, "06008364",
                   "System.Runtime.CompilerServices.Unsafe::Add", "service"]
        yield edge + ["return"]

    if text is not None:
        if key == EMPTY:
            yield from read("IL_0004", LENGTH)
        else:
            # Use the locked reference's membership set to predict only which
            # edges should run. A negative unit suppresses the next loop test.
            for unit in text:
                yield from read("IL_001F", LENGTH)
                yield from read("IL_000B", CHARS)
                yield from whitespace_events(entry, WHITE, "IL_0010", "06000E3A", CORE_SHA, ord(unit))
                if unit not in POSITIVE:
                    break
            else:
                yield from read("IL_001F", LENGTH)
    yield root + ["return"]


def expected(caller, owners, mode):
    dispatch, managed = [], []
    image = digest(caller)
    for name, cases in CASES.items():
        entry = "Entry::" + name
        owner, il = owners[name]
        key, member = (EMPTY, "0A000010") if name == "Empty" else (WHITE, "0A00000E")
        selector = f"{int(owner, 16) - 1:08X}"
        padded = name == "Padded"

        def call(pc, token):
            require(il[pc:pc + 5] == b"\x28" + int(token, 16).to_bytes(4, "little"), f"wrong call in {entry}")
            dispatch.append([entry, f"IL_{pc:04X}", "28", token, entry, owner])

        for text in cases:
            call(6 if padded else 1, selector)
            if padded:
                call(0x10, "0A00000F")
                dispatch.append([entry, "IL_0010", "10011", "00000000", entry, owner])
                text = " " + (text or "") + "\t"
            pc = 0x15 if padded else 6
            site = f"IL_{pc:04X}"
            call(pc, member)
            if mode == "standalone" or (mode == "baseline" and key == WHITE):
                op = "10042" if key == WHITE else "10013"
                dispatch.append([entry, site, op, "00000000", entry, owner])
                continue
            dispatch.append(["System.String::" + NAMES[key], site, "20000", key, entry, owner])
            managed.extend(tree(entry, owner, site, member, image, key, text))
    return dispatch, managed


def check(paths, caller, owners, mode):
    wanted, events = expected(caller, owners, mode)
    actual, trace = [[line.split("\t") for line in path.read_text(encoding="utf8").splitlines()] for path in paths]
    require(actual == wanted, f"{mode} dispatch differs")
    require(trace == events, f"{mode} managed edges, service or short circuit differ")
    return len(trace)


def compare(hosts, out, caller, owners, inputs, name, mode):
    code, stdout, stderr, paths = invoke(hosts, out, caller, inputs, name, out / "oracle.tsv")
    require(code == 0 and not stderr and stdout.decode("ascii").splitlines() ==
            [f"PASS Entry::{entry} 5" for entry in CASES] + ["NovaCLR priority methods=8 rows=40 exceptions=0"],
            f"{name} values differ")
    n = check(paths, caller, owners, mode)
    print(f"{name} 40 values and {n} managed rows match on both hosts", flush=True)


def unbound(hosts, out, caller, owners, images, label):
    code, stdout, stderr, paths = invoke(hosts, out, caller, images, label, out / "oracle.tsv")
    require(code == 1 and stdout.splitlines() == [b"NovaCLR priority methods=8 rows=40 exceptions=0"],
            f"{label} unexpected success")
    failures = []
    for name, values in zip(CASES, EXPECTED, strict=True):
        token, _ = owners[name]
        site = "IL_0015" if name == "Padded" else "IL_0006"
        for argument, value in zip((0, 1, -1, -2147483648, 2147483647), values, strict=True):
            failures.append(f"Entry::{name} input={argument} expected={value} actual=-2147483648 status=5")
            failures.append(f"  invoke: 0x{token} {site}: unbound string signature [{caller.name}!Entry.{name}]")
    require(stderr.decode("ascii").splitlines() == failures, f"{label} wrong error, site or sentinel")
    require(all(path.stat().st_size == 0 for path in paths), f"{label} dispatched before rejection")
    print(label, "40 pre-execution refusals per host", flush=True)


def recovery(driver, out, caller, owners, facade, core):
    # Resolve once. Exercise both registration orders, overlapping batches, duplicate
    # images and stale handles. Groups includes every positive whitespace character.
    for name in ("Simple", "Groups", "Empty"):
        token, _ = owners[name]
        values = EXPECTED[list(CASES).index(name)]
        result = subprocess.run([driver, caller, facade, core, caller.name, name, token, "IL_0006", *values],
                                cwd=out, capture_output=True, timeout=180)
        (out / f"recovery.{name}.log").write_bytes(result.stdout + result.stderr)
        require(result.returncode == 0 and not result.stderr and
                result.stdout.splitlines()[-1:] == [b"PASS accepted=12 rejected=36 stale=1"], name + " recovery")
    print("same handles recovered in both orders for Simple, Groups and Empty", flush=True)


def validate(hosts, out, caller, facade, core, baseline=False, preferred=None, driver=None):
    owners = verify_inputs(out, core)
    if baseline:
        compare(hosts, out, caller, owners, [facade, core], "baseline", "baseline")
        return
    if preferred:
        compare(preferred, out, caller, owners, [facade, core], "preferred", "linked")
        compare(preferred, out, caller, owners, [], "old-absent", "standalone")
        compare(preferred, out, caller, owners, [core], "old-no-facade", "standalone")
    compare(hosts, out, caller, owners, [facade, core], "linked", "linked")
    compare(hosts, out, caller, owners, [core, facade], "reverse", "linked")
    unbound(hosts, out, caller, owners, [], "absent")
    unbound(hosts, out, caller, owners, [core], "no-facade")
    recovery(driver or hosts / "string_search_recovery.exe", out, caller, owners, facade, core)
    site = "0x06000002 IL_0006"
    reject(hosts, out, caller, [facade], "missing-core", "Simple", 5, site)
    reject(hosts, out, caller, [facade, core, core], "duplicate-core", "Simple", 5, site)
    bad = patch(out, "wrong-key", caller, "08B03F5F7F11D50A3A", 8, 0x3B)
    reject(hosts, out, bad, [facade, core], "wrong-key", "Simple", 5, "0x06000002 IL_0001")
    bad = patch(out, "wrong-param", caller, "040001020E", 4, 0x1C)
    reject(hosts, out, bad, [facade, core], "wrong-param", "Simple", 5, site)
    for name, pattern, offset, replacement, status, origin in (
        ("wrong-local", "0A000011" + WHITE_IL, 0, 0x0B, 5, site),
        ("static-callvirt", WHITE_IL, 12, 0xBC, 5, site),
        ("wrong-field", CHARS_IL, 16, 0x82, 5, site),
        ("wrong-width", CHARS_IL, 20, 0xD3, 3, "0x060009E1 IL_0014"),
        ("wrong-extent", "7F532500042000010000735600000A2A", 6, 1, 3, site),
    ):
        bad = patch(out, name, core, pattern, offset, replacement)
        reject(hosts, out, caller, [facade, bad], name, "Simple", status, origin)
    compare(hosts, out, caller, owners, [facade, core], "restored", "linked")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("hosts", "runtime", "out"):
        parser.add_argument("--" + name, type=Path, required=True)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--baseline", action="store_true")
    mode.add_argument("--preferred", type=Path)
    parser.add_argument("--recovery", type=Path)
    options = parser.parse_args()
    facade, core = framework(options.runtime.resolve())
    out = options.out.resolve()
    caller = prepare(out)
    preferred = options.preferred.resolve() if options.preferred else None
    driver = options.recovery.resolve() if options.recovery else None
    validate(options.hosts.resolve(), out, caller, facade, core, options.baseline, preferred, driver)


if __name__ == "__main__":
    main()
