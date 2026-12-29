"""Verify System.Text.Encoding Unicode, BigEndianUnicode, and Latin1 via .NET 10 CoreLib IL.

python -B tests/compat/bcl_audit/encoding_wide.py --hosts HOSTS --out NEW
Uses the pinned Windows x64 SDK and .NET 10.0.14 CoreLib. A nonzero exit preserves
the first mismatch and all files already emitted to NEW.
"""
import argparse
from collections import Counter
import json
from pathlib import Path
import shutil
import subprocess
import sys

from decimal_cases import CORE, IMAGES, digest
from migration import ROOT, require
from string_char_edges import invoke, patch
from sum_il import PATCH, SDK, check_files

sys.path.insert(0, str(ROOT / "tools/compat/bcl_audit"))
from joint_pe import Image
sys.path.pop(0)


EXPECTED_METHODS = [
    "UnicodeSmallAndPreamble",
    "UnicodeLargeAndSurrogates",
    "BigEndianAndOddBytes",
    "Latin1SmallAndLarge",
    "WideArraysAndSlices",
    "WideSpansTryAndStackalloc",
    "Latin1BestFitEdges",
    "WideExceptionsAndRecovery",
]

REQUIRED_CORELIB_METHODS = [
    "System.Text.Encoding::get_Unicode",
    "System.Text.Encoding::get_BigEndianUnicode",
    "System.Text.Encoding::get_Latin1",
    "System.Text.UnicodeEncoding::GetPreamble",
    "System.Text.UnicodeEncoding::get_Preamble",
    "System.Text.UnicodeEncoding::GetByteCount",
    "System.Text.UnicodeEncoding::GetBytes",
    "System.Text.UnicodeEncoding::GetCharCount",
    "System.Text.UnicodeEncoding::GetChars",
    "System.Text.UnicodeEncoding::GetString",
    "System.Text.Latin1Encoding::get_Preamble",
    "System.Text.Latin1Encoding::GetByteCountCommon",
    "System.Text.Latin1Encoding::GetBytesCommon",
    "System.Text.Latin1Encoding::GetCharsCommon",
    "System.Text.Latin1Encoding::GetString",
    "System.Text.Latin1Utility::NarrowUtf16ToLatin1",
    "System.Text.Latin1Utility::WidenLatin1ToUtf16",
    "System.Text.Latin1Utility::GetIndexOfFirstNonLatin1Char_Default",
    "System.Text.EncoderLatin1BestFitFallbackBuffer::TryBestFit",
    "System.Text.EncoderLatin1BestFitFallbackBuffer::get_ArrayCharBestFit",
    "System.Text.DecoderReplacementFallbackBuffer::Fallback",
    "System.String::CreateStringFromEncoding",
    "System.ThrowHelper::ThrowArgumentNullException",
    "System.ThrowHelper::ThrowArgumentOutOfRangeException",
    "System.Text.Encoding::ThrowBytesOverflow",
    "System.Text.Encoding::ThrowCharsOverflow",
]


def prepare(dotnet, source, out):
    compiler = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / PATCH / "ref/net10.0"
    caller = out / "EncodingWide.dll"
    cfg = {
        "runtimeOptions": {
            "tfm": "net10.0",
            "rollForward": "Disable",
            "framework": {"name": "Microsoft.NETCore.App", "version": PATCH},
        }
    }
    caller.with_suffix(".runtimeconfig.json").write_text(json.dumps(cfg), encoding="ascii")
    shutil.copyfile(source, out / "EncodingWide.cs")
    subprocess.run(
        [
            dotnet, compiler, "-nologo", "-nostdlib+", "-langversion:14", "-noconfig",
            "-optimize+", "-warnaserror+", "-deterministic+", "-out:" + caller.name,
            *["-r:" + str(ref) for ref in sorted(refs.glob("*.dll"))],
            "EncodingWide.cs",
        ],
        cwd=out,
        check=True,
        timeout=150,
    )
    oracle = out / "oracle.tsv"
    with oracle.open("xb") as output:
        subprocess.run([dotnet, caller], cwd=out, stdout=output, check=True, timeout=90)
    rows = [row.split("\t") for row in oracle.read_text(encoding="ascii").splitlines()]
    require(
        len(rows) == len(EXPECTED_METHODS)
        and [row[1] for row in rows] == EXPECTED_METHODS
        and all(len(row) == 7 and row[0] == "Entry" for row in rows),
        "oracle row shape",
    )
    return caller, oracle


def check_trace(app, core, files):
    dispatch, events = [
        [line.split("\t") for line in path.read_text(encoding="utf-8").splitlines() if line]
        for path in files
    ]
    require(not any(row[2] == "100E4" for row in dispatch), "legacy 100E4 TextCodec dispatch")
    roots, nested, services = Counter(), Counter(), Counter()
    stack = []
    unwind_count = 0
    for entry, source, caller, label, member, destination, token, symbol, event in events:
        if source != CORE and not symbol.startswith(
            ("System.Text.Encoding::", "System.Text.UnicodeEncoding", "System.Text.Latin1Encoding")
        ):
            continue
        if source == CORE and not stack:
            continue
        require(source in (app.sha, CORE) and destination == CORE, "unexpected image identity")
        owner = app if source == app.sha else core
        _, _ = owner.site(caller, label, member)
        method = core.method(token)
        require(symbol == method.full_name and event in ("enter", "return", "unwind", "service"), symbol)
        key = (entry, source, caller, label, member, token)
        if source == app.sha:
            roots[symbol, event] += 1
        else:
            if event in ("enter", "service"):
                require(stack and stack[-1][-1] == caller, "incorrect managed parent " + symbol)
            if event == "service":
                services[token, symbol] += 1
            else:
                nested[symbol, event] += 1
        if event == "enter":
            require(method.ordinary_il(), "non-IL target " + symbol)
            stack.append(key)
        elif event != "service":
            require(stack and stack.pop() == key, "mismatched managed exit " + symbol)
            if event == "unwind":
                unwind_count += 1
    require(not stack, "unterminated managed call")
    require(unwind_count > 0, "expected caught exception unwinds")
    all_entered = Counter()
    for (sym, ev), cnt in roots.items():
        if ev == "enter":
            all_entered[sym] += cnt
    for (sym, ev), cnt in nested.items():
        if ev == "enter":
            all_entered[sym] += cnt
    for sym in REQUIRED_CORELIB_METHODS:
        require(all_entered[sym] > 0, "missing expected CoreLib IL method: " + sym)
    allocator = core.method("06000965")
    require(
        allocator.impl == 0x1000
        and not allocator.rva
        and services["06000965", "System.String::FastAllocateString"] > 0
        and all_entered["System.String::FastAllocateString"] > 0,
        "missing CoreLib FastAllocateString service boundary",
    )
    return len(dispatch), len(events), sum(all_entered.values()), unwind_count, len(all_entered)


def reject_and_bare(hosts, out, caller, oracle, images, core):
    small = out / "small.tsv"
    small.write_bytes(
        next(
            line
            for line in oracle.read_bytes().splitlines(True)
            if line.startswith(b"Entry\tUnicodeSmallAndPreamble\t")
        )
    )

    def expect_refusal(label, deps, app_path=caller, status=5):
        rc, stdout, stderr, files = invoke(hosts, out, app_path, deps, label, small)
        require(
            rc == 1
            and b"PASS " not in stdout
            and stderr.count(b"Entry::UnicodeSmallAndPreamble input=") == 5
            and stderr.count(f"actual=-2147483648 status={status}".encode()) == 5
            and b"sentinel overwritten" not in stderr
            and all(path.stat().st_size == 0 for path in files),
            label + " refusal",
        )

    # 1. Missing CoreLib when System.Runtime facade is loaded -> pre-execution refusal.
    expect_refusal("missing_corelib", [images[0]])
    # 2. Duplicate CoreLib -> pre-execution refusal.
    expect_refusal("duplicate_corelib", [images[0], images[1], images[1]])
    # 3. Tampered caller System.Runtime PublicKeyToken -> pre-execution refusal.
    caller_bytes = caller.read_bytes()
    rt_key = bytes.fromhex("b03f5f7f11d50a3a")
    require(caller_bytes.count(rt_key) >= 1, "System.Runtime key token not found")
    bad_caller = out / "tampered_caller.dll"
    bad_caller.write_bytes(caller_bytes.replace(rt_key, bytes.fromhex("b03f5f7f11d50a3b")))
    expect_refusal("tampered_caller_key", images, bad_caller)
    # 4. Tampered CoreLib Encoding::get_Unicode field token -> pre-execution status=5 refusal.
    uni_il = core.method("06004A17").code.hex()
    bad_core_fld = patch(out, "bad_core_fld", images[1], uni_il, 1, 0x60)
    expect_refusal("tampered_core_field", [images[0], bad_core_fld])
    # 5. Tampered CoreLib Latin1Encoding::GetCharsCommon call target -> pre-execution status=5 refusal.
    lat_il = core.method("06004A9F").code.hex()
    bad_core_tok = patch(out, "bad_core_tok", images[1], lat_il, 16, 0x01)
    expect_refusal("tampered_core_call", [images[0], bad_core_tok])
    # 6. Malformed CoreLib Encoding::get_Unicode opcode -> pre-execution status=3 refusal.
    bad_core_op = patch(out, "bad_core_op", images[1], uni_il, 0, 0x70)
    expect_refusal("tampered_core_opcode", [images[0], bad_core_op], status=3)
    # 7. CoreLib without System.Runtime facade -> pre-execution status=5 refusal.
    expect_refusal("missing_facade", [images[1]])

    # 8. Bare-load preservation: standalone [] without dependencies must keep passing.
    rc, stdout, stderr, _ = invoke(hosts, out, caller, [], "bare_none", small)
    require(rc == 0 and not stderr and b"PASS Entry::UnicodeSmallAndPreamble 5" in stdout, "bare_none standalone")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("EncodingWide.cs.in"))
    options = parser.parse_args()
    hosts, out = options.hosts.resolve(), options.out.resolve()
    out.mkdir(parents=True)
    dotnet = Path(shutil.which("dotnet")).resolve()
    runtime = dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH
    check_files(runtime, IMAGES)
    images = [runtime / "System.Runtime.dll", runtime / "System.Private.CoreLib.dll"]
    caller, oracle = prepare(dotnet, options.source, out)
    rc, stdout, stderr, files = invoke(hosts, out, caller, images, "linked", oracle)
    summary = f"methods={len(EXPECTED_METHODS)} rows={len(EXPECTED_METHODS) * 5} exceptions=0".encode()
    require(rc == 0 and not stderr and summary in stdout, "encoding wide differential")
    app, core = Image(caller, digest(caller)), Image(images[1], CORE)
    try:
        disp_n, ev_n, entered_n, unwind_n, uniq_n = check_trace(app, core, files)
        reject_and_bare(hosts, out, caller, oracle, images, core)
    finally:
        app.close()
        core.close()
    print(
        f"Encoding Wide (Unicode/BigEndianUnicode/Latin1) IL OK, both hosts, 40 rows, 0 legacy 100E4, "
        f"dispatch={disp_n}, managed={ev_n}, entered={entered_n}, unwinds={unwind_n}, "
        f"unique_il_methods={uniq_n}, 7 refusals, 1 bare-load"
    )


if __name__ == "__main__":
    main()
