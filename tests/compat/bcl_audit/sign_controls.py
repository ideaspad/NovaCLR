"""Verify adjacent Sign overloads and constrained INumber<T>.Sign dispatches.

From the root pass --baseline HOSTS --removed HOSTS --runtime FX --out FRESH.
Builds its own .NET 10.0.14 oracle. An intact fallback must retain dispatches
in both the ordinary and audit builds. No full Priority ledger is produced.
"""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

from decimal_cases import INPUTS, PROJECT, digest, invoke
from external_cases import build
from migration import require
from scalar_cases import framework


METHODS = {
    "GenericSingle": "Generic(x == 1 ? float.NaN : (float)x)",
    "GenericDouble": "Generic(x == 1 ? double.NaN : (double)x)",
    "GenericInt32": "Generic(x)",
    "WrappedHalf": "Half.Sign((Half)(float)x)",
    "WrappedHalfNaN": "Half.Sign(Half.NaN)",
    "WrappedNative": "NFloat.Sign((NFloat)(double)x)",
    "WrappedNativeNaN": "NFloat.Sign(NFloat.NaN)",
    "Integral": "Math.Sign(x)",
    "Integral64": "Math.Sign((long)x)",
    "Decimal": "Math.Sign((decimal)x)",
}


def prepare(folder):
    code = ["using System;", "using System.Numerics;", "using System.Runtime.InteropServices;",
            "public static class Entry {",
            "    static int Generic<T>(T value) where T : INumber<T> => T.Sign(value);"]
    for name, value in METHODS.items():
        code.append(f"""    public static int {name}(int x) {{
        try {{ return {value}; }}
        catch (OverflowException) {{ return -29; }}
        catch (ArithmeticException) {{ return 17; }}
    }}""")
    code.append(r"""    public static void Main() {
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14") throw new Exception();
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        void Row(string name, Converter<int,int> f) {
            Console.WriteLine("Entry\t" + name + "\t" + string.Join("\t", Array.ConvertAll(inputs, f)));
        }""")
    code += [f"        Row(nameof({name}), {name});" for name in METHODS]
    caller = build(folder / "caller", "SignControls", "\n".join([*code, "    }", "}"]),
                   "<OutputType>Exe</OutputType>" + PROJECT)
    result = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                            capture_output=True, check=True, timeout=90)
    (folder / "oracle.tsv").write_bytes(result.stdout)
    return caller


def retained_routes(dispatch):
    # Match the generic adapter and its closed operand separately from
    # the ordinary Half and NFloat overloads. All other calls are compared
    # verbatim, including adjacent integer and decimal implementations.
    expected = {
        "GenericSingle": ("10119", "0C00004D"),
        "GenericDouble": ("10119", "0D00004D"),
        "GenericInt32": ("10119", "0000004D"),
        "WrappedHalf": ("100E5", "00000181"),
        "WrappedHalfNaN": ("100E5", "00000181"),
        "WrappedNative": ("100E5", "00000184"),
        "WrappedNativeNaN": ("100E5", "00000184"),
    }
    seen = Counter()
    for owner, _, code, operand, entry, _ in dispatch:
        key = entry.removeprefix("Entry::")
        if code == "10119" or (code == "100E5" and operand in ("00000181", "00000184")):
            require(expected.get(key) == (code, operand), "wrong retained Sign operand")
            require(owner == ("Entry::Generic" if code == "10119" else entry), "wrong retained Sign caller")
            seen[key] += 1
    require(seen == {name: len(INPUTS) for name in expected}, "missing retained Sign route")


def verify(before, after, runtime, fixture, out):
    fx = framework(runtime)
    caller = fixture / "caller/bin/Release/net10.0/SignControls.dll"
    rows = {}
    for line in (fixture / "oracle.tsv").read_text(encoding="utf8").splitlines():
        owner, key, *values = line.split("\t")
        require(owner == "Entry" and key not in rows and len(values) == len(INPUTS), "wrong Sign result set")
        rows[key] = list(map(int, values))
    require(rows.keys() == METHODS.keys(), "incomplete controls")
    files = [caller, fixture / "oracle.tsv", *fx, *(d / n for d in (before, after)
                                              for n in ("priority_plain.exe", "bcl_audit_host.exe"))]
    hashes = {p: digest(p) for p in files}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p}\n" for p, h in hashes.items()), encoding="utf8")
    base = None
    for phase, hosts in (("baseline", before), ("removed", after)):
        actual, dispatch, managed = invoke(hosts, out, phase, fx, caller, rows)
        retained_routes(dispatch)
        result = actual, dispatch, managed.read_bytes()
        if base is None:
            base = result
        require(result == base, phase + " changed controls")
        for key, expected in rows.items():
            require([actual[key, x] for x in INPUTS] == [(v, 0) for v in expected], phase + " wrong " + key)
        print("PASS", phase, len(actual), "rows", len(dispatch), "dispatches", len(result[2].splitlines()),
              "managed events", flush=True)
    require(all(digest(p) == h for p, h in hashes.items()), "changed inputs")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for field in ("baseline", "removed", "runtime", "out"):
        parser.add_argument("--" + field, type=Path, required=True)
    args = parser.parse_args()
    args.out = args.out.resolve()
    args.out.mkdir(parents=True)
    prepare(args.out)
    verify(args.baseline, args.removed, args.runtime, args.out, args.out)
