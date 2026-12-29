"""Verify String.PadLeft/PadRight and String.Trim/TrimStart/TrimEnd(char[]) on original .NET 10.0.14 CoreLib IL.

python -B tests/compat/bcl_audit/string_trim_pad.py --hosts HOSTS --out NEW
Uses the pinned Windows x64 .NET SDK 10.0.403 and .NET 10.0.14 CoreLib.
Verifies dual-host differential behavior, managed/dispatch trace provenance,
reversed dependency order, bare-load compatibility, and tampered CoreLib refusals.
"""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[3]
if not (ROOT / "tests/compat/bcl_audit/decimal_cases.py").is_file():
    ROOT = Path("F:/NovaCLR")
sys.path[:0] = [
    str(ROOT / "tests/compat/bcl_audit"),
    str(ROOT / "tools/compat/bcl_audit"),
    str(ROOT / "tools/compat/coverage"),
]
from decimal_cases import CORE, IMAGES, digest
from joint_pe import Image
from migration import require
from string_char_edges import invoke, patch
from sum_il import PATCH, SDK, check_files


ROOTS = {
    "06000A1B": ("PadLeft", "20010e08", 40, 5),
    "06000A1C": ("PadLeft", "20020e0803", 35, 10),
    "06000A1D": ("PadRight", "20010e08", 25, 5),
    "06000A1E": ("PadRight", "20020e0803", 30, 5),
    "06000A4F": ("Trim", "20010e1d03", 40, 0),
    "06000A53": ("TrimStart", "20010e1d03", 15, 0),
    "06000A57": ("TrimEnd", "20010e1d03", 15, 0),
    "06000A4D": ("Trim", "20000e", 5, 0),
    "06000A4E": ("Trim", "20010e03", 5, 0),
    "06000A51": ("TrimStart", "20000e", 5, 0),
    "06000A52": ("TrimStart", "20010e03", 10, 0),
    "06000A55": ("TrimEnd", "20000e", 5, 0),
    "06000A56": ("TrimEnd", "20010e03", 5, 0),
}

MANAGED_CHILDREN = {
    "06000A1C": ("System.String::PadLeft", 40, 5),
    "06000A1E": ("System.String::PadRight", 25, 5),
    "06001E78": ("System.Span`1::.ctor", 53, 0),
    "06001E85": ("System.Span`1::Fill", 53, 0),
    "06001EBC": ("System.SpanHelpers::Fill", 53, 0),
    "06000966": ("System.String::FastAllocateString", 88, 0),
    "0600036B": ("System.Buffer::Memmove", 88, 0),
    "06001EAB": ("System.SpanHelpers::Memmove", 88, 0),
    "06000CB1": ("System.ArgumentOutOfRangeException::ThrowIfNegative", 130, 25),
    "06000CA8": ("System.ArgumentOutOfRangeException::ThrowNegative", 25, 25),
    "060016BB": ("System.Int32::IsNegative", 130, 0),
    "0600217A": ("System.SR::get_ArgumentOutOfRange_Generic_MustBeNonNegative", 25, 0),
    "06000A59": ("System.String::TrimWhiteSpaceHelper", 38, 0),
    "06000A5A": ("System.String::TrimHelper", 61, 0),
    "06000A5B": ("System.String::CreateTrimmedString", 99, 0),
    "06000A46": ("System.String::InternalSubString", 35, 0),
    "06000E3A": ("System.Char::IsWhiteSpace", 82, 0),
    "0600337F": ("System.Globalization.CharUnicodeInfo::GetIsWhiteSpace", 15, 0),
}

LEGACY_FORBIDDEN = {"10032", "10033", "10034", "10035", "10036", "1009A"}


def prepare(dotnet, source, out):
    compiler = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / PATCH / "ref/net10.0"
    caller = out / "StringTrimPad.dll"
    cfg = {
        "runtimeOptions": {
            "tfm": "net10.0",
            "rollForward": "Disable",
            "framework": {"name": "Microsoft.NETCore.App", "version": PATCH},
        }
    }
    caller.with_suffix(".runtimeconfig.json").write_text(json.dumps(cfg), encoding="ascii")
    shutil.copyfile(source, out / "StringTrimPad.cs")
    subprocess.run(
        [
            dotnet, compiler, "-nologo", "-nostdlib+", "-langversion:14", "-noconfig",
            "-optimize+", "-warnaserror+", "-deterministic+", "-out:" + caller.name,
            *["-r:" + str(ref) for ref in sorted(refs.glob("*.dll"))],
            "StringTrimPad.cs",
        ],
        cwd=out,
        check=True,
        timeout=150,
    )
    oracle = out / "oracle.tsv"
    res = subprocess.run([dotnet, caller], cwd=out, capture_output=True, text=True, check=True, timeout=90)
    oracle.write_text(res.stdout.replace("\r\n", "\n"), encoding="utf-8")
    rows = [row.split("\t") for row in oracle.read_text(encoding="ascii").splitlines()]
    require(len(rows) == 15 and all(len(row) == 7 and row[0] == "Entry" for row in rows), "oracle row count")
    return caller, oracle


def check_trace(app, core, files):
    dispatch, events = [
        [line.split("\t") for line in path.read_text(encoding="utf-8").splitlines()]
        for path in files
    ]
    bad = [row for row in dispatch if row[2] in LEGACY_FORBIDDEN]
    require(not bad, f"legacy Pad/Trim native dispatch found: {bad[:5]}")

    roots, nested = Counter(), Counter()
    stack = []
    for entry, source, caller, label, member, destination, token, symbol, event in events:
        if source != CORE and token not in ROOTS:
            continue
        if source == CORE and not stack:
            continue  # independent get_Length / get_Chars / Equals in test harness
        require(source in (app.sha, CORE) and destination == CORE, "unexpected image identity")
        owner = app if source == app.sha else core
        _, ref = owner.site(caller, label, member)
        method = core.method(token)
        require(symbol == method.full_name and event in ("enter", "return", "unwind", "service"), symbol)
        key = (entry, source, caller, label, member, token)
        if source == app.sha:
            name, signature, _, _ = ROOTS[token]
            require(
                ref == (name, signature, "") and symbol == "System.String::" + name and
                method.signature.hex() == signature,
                f"wrong root {token} {ref}",
            )
            roots[token, event] += 1
        else:
            if event in ("enter", "service"):
                require(stack and stack[-1][-1] == caller, "incorrect managed parent " + symbol)
            nested[token, event] += 1
        if event == "enter":
            require(method.ordinary_il(), "non-IL target " + symbol)
            stack.append(key)
        elif event != "service":
            require(stack and stack.pop() == key, "mismatched managed exit " + symbol)
    require(not stack, "unterminated managed call")

    for token, (_, _, calls, failures) in ROOTS.items():
        got = (roots[token, "enter"], roots[token, "return"], roots[token, "unwind"])
        exp = (calls, calls - failures, failures)
        require(got == exp, f"root trace mismatch for {token}: got={got} exp={exp}")

    for token, (symbol, enters, unwinds) in MANAGED_CHILDREN.items():
        got = (nested[token, "enter"], nested[token, "return"], nested[token, "unwind"])
        exp = (enters, enters - unwinds, unwinds)
        require(core.method(token).full_name == symbol and got == exp,
                f"child trace mismatch for {token} {symbol}: got={got} exp={exp}")

    allocator = core.method("06000965")
    require(
        allocator.impl == 0x1000 and not allocator.rva and
        nested["06000965", "service"] == 88 and not nested["06000965", "enter"],
        "wrong string allocator service boundary",
    )
    require(
        nested["06002E19", "service"] == 53 and not nested["06002E19", "enter"],
        "wrong Vector.get_IsHardwareAccelerated service boundary",
    )
    require(
        nested["06008134", "service"] == 141 and not nested["06008134", "enter"],
        "wrong RuntimeHelpers.IsReferenceOrContainsReferences service boundary",
    )


def check_bare_load(hosts, out, caller, oracle):
    # Bare-load (no CoreLib registered) must still execute Pad/Trim via legacy handlers
    # for non-detail cases so standalone bare-load compatibility is preserved.
    bare_methods = {"PadLeftDefault", "PadLeftChar", "PadRightDefault", "PadRightChar",
                    "PadEmpty", "PadIdentity", "TrimArrayBoth", "TrimArrayStart",
                    "TrimArrayEnd", "TrimArrayIdentity", "TrimBasic"}
    bare_oracle = out / "bare.tsv"
    lines = [
        line for line in oracle.read_text(encoding="ascii").splitlines(True)
        if line.split("\t")[1] in bare_methods
    ]
    bare_oracle.write_text("".join(lines), encoding="ascii")
    rc, stdout, stderr, files = invoke(hosts, out, caller, [], "bare", bare_oracle)
    require(rc == 0 and not stderr and b"methods=11 rows=55 exceptions=0" in stdout,
            f"bare-load compatibility failed: rc={rc} stderr={stderr!r}")
    require(files[1].stat().st_size == 0, "bare-load unexpectedly emitted managed trace")


def check_refusals(hosts, out, caller, oracle, images, core):
    def one_row(method_name):
        p = out / f"row_{method_name}.tsv"
        p.write_bytes(next(
            line for line in oracle.read_bytes().splitlines(True)
            if line.startswith(f"Entry\t{method_name}\t".encode())
        ))
        return p

    # 1. Tampered SpanHelpers.Fill capability guard: brtrue (0x3a) -> brfalse (0x39) at IL_0005.
    fill_hex = core.method("06001EBC").code.hex()
    img1 = patch(out, "fill_guard", images[1], fill_hex, 5, 0x39)
    rc, stdout, stderr, files = invoke(hosts, out, caller, [images[0], img1], "fill_guard", one_row("PadLeftDefault"))
    require(
        rc == 1 and b"PASS " not in stdout and
        stderr.count(b"Entry::PadLeftDefault input=") == 5 and
        stderr.count(b"actual=-2147483648 status=5") == 5 and
        stderr.count(b"invalid SpanHelpers.Fill capability guards") == 5 and
        all(f.stat().st_size == 0 for f in files),
        f"fill_guard refusal failed: {stderr!r}",
    )

    # 2. Tampered PadLeft(int, char) incomplete fill: ldloc.1 (0x07) -> ldc.i4.0 (0x16) before newobj Span..ctor.
    pad_hex = core.method("06000A1C").code.hex()
    img2 = patch(out, "pad_incomplete", images[1], pad_hex, 0x29, 0x16)
    rc, stdout, stderr, _ = invoke(hosts, out, caller, [images[0], img2], "pad_incomplete", one_row("PadLeftChar"))
    require(
        rc == 1 and b"PASS " not in stdout and
        stderr.count(b"Entry::PadLeftChar input=") == 3 and
        stderr.count(b"actual=-2147483648 status=3") == 3 and
        stderr.count(b"invalid string initialization extent") == 3,
        f"pad_incomplete refusal failed: {stderr!r}",
    )

    # 3. Tampered Trim(char[]) ldelema TypeDef token: change low byte of 0200010B (0x0B) to 0x0C.
    trim_arr_hex = core.method("06000A4F").code.hex()
    img3 = patch(out, "trim_elem", images[1], trim_arr_hex, 0x12, 0x0C)
    rc, stdout, stderr, files = invoke(hosts, out, caller, [images[0], img3], "trim_elem", one_row("TrimArrayBoth"))
    require(
        rc == 1 and b"PASS " not in stdout and
        stderr.count(b"Entry::TrimArrayBoth input=") == 5 and
        stderr.count(b"actual=-2147483648 status=5") == 5 and
        stderr.count(b"invalid Trim array element type") == 5 and
        all(f.stat().st_size == 0 for f in files),
        f"trim_elem refusal failed: {stderr!r}",
    )

    # 4. Tampered TrimHelper offset stride: ldc.i4.2 (0x18) -> ldc.i4.1 (0x17) at IL_0025 causes unaligned Char* offset.
    trim_helper_hex = core.method("06000A5A").code.hex()
    img4 = patch(out, "trim_stride", images[1], trim_helper_hex, 0x25, 0x17)
    rc, stdout, stderr, _ = invoke(hosts, out, caller, [images[0], img4], "trim_stride", one_row("TrimArrayBoth"))
    require(
        rc == 1 and b"PASS " not in stdout and
        b"actual=-2147483648 status=3" in stderr and
        b"unaligned Trim character offset" in stderr,
        f"trim_stride refusal failed: {stderr!r}",
    )

    # 5. Missing System.Runtime.dll when CoreLib alone is loaded: PadLeft/Trim still fail or refuse cleanly
    # (no silent mismatch on PadDetails when CoreLib is loaded without System.Runtime).
    rc, stdout, stderr, _ = invoke(hosts, out, caller, [images[1]], "core_only", one_row("PadDetails"))
    require(rc == 1 and b"PASS " not in stdout, f"core_only check unexpected pass: {stdout!r}")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("StringTrimPad.cs.in"))
    options = parser.parse_args()
    hosts, out = options.hosts.resolve(), options.out.resolve()
    out.mkdir(parents=True)
    dotnet = Path(shutil.which("dotnet")).resolve()
    runtime = dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH
    check_files(runtime, IMAGES)
    images = [runtime / "System.Runtime.dll", runtime / "System.Private.CoreLib.dll"]
    caller, oracle = prepare(dotnet, options.source, out)

    # Forward load order
    rc, stdout, stderr, files = invoke(hosts, out, caller, images, "linked", oracle)
    require(rc == 0 and not stderr and b"methods=15 rows=75 exceptions=0" in stdout,
            f"forward differential failed: rc={rc} stderr={stderr!r}")

    # Reversed load order (CoreLib before System.Runtime)
    rc_rev, stdout_rev, stderr_rev, files_rev = invoke(hosts, out, caller, [images[1], images[0]], "reverse", oracle)
    require(rc_rev == 0 and stdout_rev == stdout and not stderr_rev, "reverse load order differed")

    app, core = Image(caller, digest(caller)), Image(images[1], CORE)
    try:
        check_trace(app, core, files)
        check_trace(app, core, files_rev)
        check_bare_load(hosts, out, caller, oracle)
        check_refusals(hosts, out, caller, oracle, images, core)
    finally:
        app.close()
        core.close()
    print("String Trim/Pad IL OK: both hosts, 15 methods / 75 rows, forward+reverse traces, bare-load, 5 refusal controls")


if __name__ == "__main__":
    main()
