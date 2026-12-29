"""Exercise all scalar Half.Create* closures through constrained generic calls.

Run with --out NEW --host bcl_audit_host.exe, or --replay REF --out NEW
--host bcl_audit_host.exe. Only reference generation uses the .NET SDK.
"""
import argparse
from collections import Counter
import csv
import hashlib
import json
from pathlib import Path
import shutil
import subprocess

from sum_il import IMAGES, PATCH, SDK, check_files

KINDS = {
    "Char": "char", "SByte": "sbyte", "Byte": "byte", "Int16": "short", "UInt16": "ushort",
    "Int32": "int", "UInt32": "uint", "Int64": "long", "UInt64": "ulong",
    "IntPtr": "nint", "UIntPtr": "nuint", "Single": "float", "Double": "double",
}
MODES = ("Checked", "Saturating", "Truncating")
DIRECT = {("UInt64", "Checked"), ("UIntPtr", "Saturating"), ("Double", "Truncating")}
RUNTIME = {
    "System.Private.CoreLib.dll": IMAGES["System.Private.CoreLib.dll"],
    "System.Runtime.dll": "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445",
}


def fixture():
    lines = ["using System;", "using System.Numerics;", "public static class HalfMatrix", "{"]
    methods = {}
    for mode in MODES:
        order = "D, S" if mode == "Saturating" else "S, D"
        lines.append(f"    private static D {mode}<{order}>(S x) where D : INumberBase<D> "
                     f"where S : INumberBase<S> => D.Create{mode}(x);")
        for kind, tag in KINDS.items():
            value = f"unchecked(({tag})x)"
            if kind == "Single":
                value = "BitConverter.Int32BitsToSingle(x)"
            if kind == "Double":
                value = ("x == 0 ? -0.0 : x == 1 ? 1.00048828125 : x == -1 ? -1.0004882812500002"
                         " : x < 0 ? double.NaN : 65520.0")
            if kind in ("Int64", "UInt64", "IntPtr", "UIntPtr"):
                value = f"unchecked(({tag})(x == int.MinValue ? long.MinValue : (long)x))"
            args = f"Half, {tag}" if mode == "Saturating" else f"{tag}, Half"
            for direct in (False, True):
                if direct and (kind, mode) not in DIRECT:
                    continue
                call = f"Half.Create{mode}({value})" if direct else f"{mode}<{args}>({value})"
                name = ("Direct" if direct else "Via") + kind + mode
                methods[name] = (mode, direct)
                lines.append(f"    public static int {name}(int x) => BitConverter.HalfToUInt16Bits({call});")
    lines += ["    public static void Main()", "    {"]
    for name in methods:
        cells = "\\t".join(f"{{{name}({x})}}" for x in ("0", "1", "-1", "int.MinValue", "int.MaxValue"))
        lines.append(f'        Console.WriteLine($"HalfMatrix\\t{name}\\t{cells}");')
    lines += ["    }", "}"]
    return ("\n".join(lines) + "\n").encode("ascii"), methods


def generate(data, dotnet, code):
    compiler = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / PATCH / "ref/net10.0"
    (data / "HalfMatrix.cs").write_bytes(code)
    cfg = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                              "framework": {"name": "Microsoft.NETCore.App", "version": PATCH}}}
    (data / "HalfMatrix.runtimeconfig.json").write_text(json.dumps(cfg), encoding="ascii")
    subprocess.run([dotnet, compiler, "-nologo", "-noconfig", "-nostdlib+", "-langversion:14", "-optimize+",
                    "-deterministic+", "-warnaserror+", "-out:HalfMatrix.dll",
                    *["-r:" + str(path) for path in sorted(refs.glob("*.dll"))], "HalfMatrix.cs"],
                   cwd=data, check=True, timeout=180)
    with (data / "oracle.tsv").open("xb") as stream:
        subprocess.run([dotnet, "HalfMatrix.dll"], stdout=stream, cwd=data, check=True, timeout=120)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--host", type=Path, required=True)
    parser.add_argument("--replay", type=Path)
    args = parser.parse_args()
    out = args.out.resolve()
    out.mkdir(parents=True)
    dotnet = Path(shutil.which("dotnet") or "dotnet").resolve(strict=True)
    runtime = dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH
    check_files(runtime, RUNTIME)
    code, methods = fixture()
    data = args.replay.resolve() if args.replay else out
    if not args.replay:
        generate(data, dotnet, code)
    if (data / "HalfMatrix.cs").read_bytes() != code:
        raise ValueError("stale fixture")
    caller = data / "HalfMatrix.dll"
    expected = data / "oracle.tsv"
    records = [line.split("\t") for line in expected.read_text().splitlines()]
    if [row[1] for row in records] != list(methods) or any(len(row) != 7 for row in records):
        raise ValueError("incomplete reference")
    proc = subprocess.run([args.host.resolve(), "--load", runtime / "System.Runtime.dll",
                           "--load", runtime / "System.Private.CoreLib.dll", caller, expected,
                           out / "dispatch.tsv", out / "managed.tsv"], capture_output=True, timeout=180)
    log = proc.stdout + proc.stderr
    (out / "host.log").write_bytes(log)
    print(log.decode("utf8", errors="replace")[-430:], flush=True)
    if proc.returncode or b"methods=42 rows=210 exceptions=0" not in log:
        raise ValueError("unexpected NovaCLR results")
    app = hashlib.sha256(caller.read_bytes()).hexdigest()
    core = RUNTIME["System.Private.CoreLib.dll"]
    conversions = {"System.Half::Create" + mode for mode in MODES}
    roots, helper = Counter(), 0
    with (out / "managed.tsv").open(encoding="utf8") as stream:
        for row in csv.reader(stream, delimiter="\t"):
            if len(row) != 9 or row[-1] != "enter":
                continue
            if row[7] == "System.Half::TryConvertFrom":
                helper += 1
            if row[7] not in conversions:
                continue
            name = row[0].split("::")[-1]
            mode, direct = methods[name]
            if (row[1] != app or row[5] != core or row[7] != "System.Half::Create" + mode or
                    not row[4].startswith("2B") or (not direct and row[3] != "IL_0001")):
                raise ValueError(f"unexpected conversion edge {row}")
            roots[name] += 1
    if roots != dict.fromkeys(methods, 5) or helper != 210:
        raise ValueError(f"incomplete Half paths {roots} {helper}")
    print("PASS 39 constrained closures, 3 direct controls, 210 rows and managed roots")


if __name__ == "__main__":
    main()
