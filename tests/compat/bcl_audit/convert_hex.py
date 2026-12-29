"""Verify all 16 System.Convert hexadecimal overloads execute original .NET 10.0.14 CoreLib IL.

python -B tests/compat/bcl_audit/convert_hex.py --hosts HOSTS --out NEW
Uses the pinned Windows x64 SDK 10.0.403 and .NET 10.0.14 CoreLib.
"""
import argparse
from collections import Counter
import hashlib
import json
import os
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
from linked_events import parse_events
sys.path.pop(0)


ROOTS = {
    "0600103E": "System.Convert::FromHexString",
    "0600103F": "System.Convert::FromHexString",
    "06001040": "System.Convert::FromHexString",
    "06001041": "System.Convert::FromHexString",
    "06001042": "System.Convert::FromHexString",
    "06001043": "System.Convert::FromHexString",
    "06001044": "System.Convert::ToHexString",
    "06001045": "System.Convert::ToHexString",
    "06001046": "System.Convert::ToHexString",
    "06001047": "System.Convert::TryToHexString",
    "06001048": "System.Convert::TryToHexString",
    "06001049": "System.Convert::ToHexStringLower",
    "0600104A": "System.Convert::ToHexStringLower",
    "0600104B": "System.Convert::ToHexStringLower",
    "0600104C": "System.Convert::TryToHexStringLower",
    "0600104D": "System.Convert::TryToHexStringLower",
}

REQUIRED_HELPERS = {
    "06002B42": "System.HexConverter::ToString",
    "06002B53": "System.HexConverter+<>c::.cctor",
    "06002B54": "System.HexConverter+<>c::.ctor",
    "06002B55": "System.HexConverter+<>c::<ToString>b__7_0",
    "06002B41": "System.HexConverter::EncodeToUtf16",
    "06002B40": "System.HexConverter::EncodeToUtf8",
    "06002B3D": "System.HexConverter::ToCharsBuffer",
    "06002B3C": "System.HexConverter::ToBytesBuffer",
    "06002B46": "System.HexConverter::TryDecodeFromUtf16",
    "06002B45": "System.HexConverter::TryDecodeFromUtf8",
    "06002B49": "System.HexConverter::TryDecodeFromUtf16_Scalar",
    "06002B48": "System.HexConverter::TryDecodeFromUtf8_Scalar",
    "06002B4A": "System.HexConverter::FromChar",
    "06002B4E": "System.HexConverter::get_CharToHexLookup",
    "060009B0": "System.String::Create",
    "06000966": "System.String::FastAllocateString",
    "060009BF": "System.String::GetRawStringData",
    "0600194D": "System.MemoryExtensions::AsSpan",
    "060016B5": "System.Int32::IsEvenInteger",
    "0600064B": "System.Math::DivRem",
    "060002BC": "System.Array::Empty",
    "06000606": "System.GC::AllocateUninitializedArray",
    "06000615": "System.GC::<AllocateUninitializedArray>g__AllocateNewArrayWorker|77_0",
    "0600249F": "System.ThrowHelper::ThrowFormatException_BadHexLength",
    "0600249E": "System.ThrowHelper::ThrowFormatException_BadHexChar",
    "06002473": "System.ThrowHelper::ThrowArgumentNullException",
    "060024BD": "System.ThrowHelper::GetArgumentName",
    "06000C99": "System.ArgumentNullException::ThrowIfNull",
    "06000C9D": "System.ArgumentNullException::Throw",
    "06000CB1": "System.ArgumentOutOfRangeException::ThrowIfNegative",
    "06000CA8": "System.ArgumentOutOfRangeException::ThrowNegative",
    "06000CB5": "System.ArgumentOutOfRangeException::ThrowIfGreaterThan",
    "06000CAA": "System.ArgumentOutOfRangeException::ThrowGreater",
    "060016BB": "System.Int32::IsNegative",
    "0600165A": "System.Int32::CompareTo",
    "060021EF": "System.SR::get_Format_BadHexLength",
    "060021EE": "System.SR::get_Format_BadHexChar",
    "0600217A": "System.SR::get_ArgumentOutOfRange_Generic_MustBeNonNegative",
    "0600217C": "System.SR::get_ArgumentOutOfRange_Generic_MustBeLessOrEqual",
}

REQUIRED_SERVICES = {
    "06000965": "System.String::FastAllocateString",
    "060005CB": "System.GC::AllocateNewArray",
    "06007A83": "System.Runtime.Intrinsics.X86.Ssse3::get_IsSupported",
    "060039CE": "System.Buffers.SpanAction`2::.ctor",
    "060039CF": "System.Buffers.SpanAction`2::Invoke",
    "06001F56": "System.SR::GetResourceString",
    "06001F58": "System.SR::Format",
    "06001F59": "System.SR::Format",
    "06001310": "System.FormatException::.ctor",
    "06000C95": "System.ArgumentNullException::.ctor",
    "06000CA2": "System.ArgumentOutOfRangeException::.ctor",
}


def prepare(dotnet, source, out):
    compiler = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / PATCH / "ref/net10.0"
    caller = out / "ConvertHex.dll"
    cfg = {
        "runtimeOptions": {
            "tfm": "net10.0",
            "rollForward": "Disable",
            "framework": {"name": "Microsoft.NETCore.App", "version": PATCH},
        }
    }
    caller.with_suffix(".runtimeconfig.json").write_text(json.dumps(cfg), encoding="ascii")
    shutil.copyfile(source, out / "ConvertHex.cs")
    subprocess.run(
        [
            str(dotnet), str(compiler), "-nologo", "-nostdlib+", "-langversion:14", "-noconfig",
            "-optimize+", "-warnaserror+", "-deterministic+", "-out:" + caller.name,
            *["-r:" + str(ref) for ref in sorted(refs.glob("*.dll"))], "ConvertHex.cs",
        ],
        cwd=out, check=True, timeout=150,
    )
    o_default = subprocess.run([str(dotnet), str(caller)], cwd=out, capture_output=True, check=True, timeout=90)
    env_notier = dict(os.environ, DOTNET_TieredCompilation="0")
    o_notier = subprocess.run([str(dotnet), str(caller)], cwd=out, env=env_notier,
                              capture_output=True, check=True, timeout=90)
    require(o_default.stdout == o_notier.stdout, "oracle differs under DOTNET_TieredCompilation=0")
    oracle = out / "oracle.tsv"
    oracle.write_bytes(o_default.stdout)
    rows = [row.split("\t") for row in oracle.read_text(encoding="ascii").splitlines()]
    require(len(rows) == 10 and all(len(row) == 7 and row[0] == "Entry" for row in rows), "oracle row count")
    return caller, oracle


def virtual_overrides(core):
    # PE-verified same-image CoreLib virtual overrides entered by FastAllocateString,
    # Span<byte>..ctor(byte[]), and GC.<AllocateUninitializedArray>g__AllocateNewArrayWorker.
    pairs = []
    for caller_tok, site, decl_tok, impl_tok in (
        ("06008170", "IL_000A", "06000B0D", "060008C0"),  # TypeHandleOf -> RuntimeType::get_TypeHandle
        ("06000615", "IL_0017", "06000B0D", "060008C0"),  # AllocateNewArrayWorker -> RuntimeType::get_TypeHandle
        ("06000ACC", "IL_0001", "06000ACD", "06000880"),  # Type::get_IsValueType -> RuntimeType::IsValueTypeImpl
    ):
        impl = core.method(impl_tok)
        pairs.append((CORE, caller_tok, site, decl_tok, CORE, impl_tok, impl.full_name))
    return pairs


def check_trace(app, core, files):
    dispatch = [line.split("\t") for line in files[0].read_text(encoding="utf-8").splitlines()]
    events = [line.split("\t") for line in files[1].read_text(encoding="utf-8").splitlines()]
    # Zero legacy Builtin::ConvertValue (100B7) dispatches!
    require(not any(row[2] == "100B7" for row in dispatch), "legacy native ConvertValue 100B7 dispatch detected")
    vcalls = virtual_overrides(core)
    frames = list(parse_events(events, virtual_calls=vcalls))
    require(len(frames) > 0, "empty managed trace")

    root_counts = Counter()
    helper_counts = Counter()
    service_counts = Counter()
    throw_count = 0

    for frame in frames:
        if isinstance(frame, tuple):
            continue
        root_tok = frame.row[6]
        if root_tok not in ROOTS:
            continue
        require(frame.row[1] == app.sha and frame.row[5] == CORE, "unexpected root image identity")
        require(frame.row[7] == ROOTS[root_tok] == core.method(root_tok).full_name, "root symbol mismatch")
        root_counts[root_tok, frame.outcome] += 1
        for ev in frame.events():
            _, src, caller, site, operand, dst, tok, sym = ev.row
            require(dst == CORE, "unexpected target image")
            method = core.method(tok)
            require(sym == method.full_name, f"symbol mismatch for {tok}: {sym} vs {method.full_name}")
            if ev.event == "enter":
                if src == CORE and not operand.startswith("04"):
                    require(method.ordinary_il(), f"non-IL managed enter {sym}")
                if src == CORE:
                    helper_counts[tok] += 1
            elif ev.event == "service":
                service_counts[tok] += 1
            elif ev.event == "throw":
                throw_count += 1

    missing_roots = [tok for tok in ROOTS if root_counts[tok, "return"] + root_counts[tok, "unwind"] == 0]
    require(not missing_roots, f"missing executed Convert Hex roots: {missing_roots}")
    for tok, name in REQUIRED_HELPERS.items():
        require(core.method(tok).full_name == name and helper_counts[tok] > 0,
                f"missing managed CoreLib helper {tok} {name}")
    for tok, name in REQUIRED_SERVICES.items():
        require(core.method(tok).full_name == name and service_counts[tok] > 0,
                f"missing CoreLib service {tok} {name}")
    require(throw_count > 0, "missing managed throw events")
    return root_counts, helper_counts, service_counts, throw_count


def reject_pre(hosts, out, caller, images, label, oracle_row, status, fragment):
    sub_oracle = out / f"{label}.oracle.tsv"
    sub_oracle.write_bytes(oracle_row)
    rc, stdout, stderr, files = invoke(hosts, out, caller, images, label, sub_oracle)
    require(rc == 1 and b"PASS " not in stdout and
            stderr.count(f"actual=-2147483648 status={status}".encode()) == 5 and
            stderr.count(fragment.encode()) == 5,
            f"{label} refusal mismatch: rc={rc} stderr={stderr.decode('utf-8', 'replace')}")
    require(all(path.stat().st_size == 0 for path in files), f"{label} executed before refusal")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("ConvertHex.cs.in"))
    options = parser.parse_args()
    hosts, out = options.hosts.resolve(), options.out.resolve()
    out.mkdir(parents=True)
    dotnet = Path(shutil.which("dotnet")).resolve()
    runtime = dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH
    check_files(runtime, IMAGES)
    facade = runtime / "System.Runtime.dll"
    core_path = runtime / "System.Private.CoreLib.dll"

    caller, oracle = prepare(dotnet, options.source, out)
    oracle_lines = oracle.read_bytes().splitlines(True)
    encode_row = next(line for line in oracle_lines if line.startswith(b"Entry\tEncodeStrings\t"))
    decode_row = next(line for line in oracle_lines if line.startswith(b"Entry\tDecodeArrays\t"))

    # 1. Dual-host normal and reversed dependency load order
    rc, stdout, stderr, files_fwd = invoke(hosts, out, caller, [facade, core_path], "linked", oracle)
    require(rc == 0 and not stderr and b"methods=10 rows=50 exceptions=0" in stdout, "linked differential failed")
    rc_r, stdout_r, stderr_r, files_rev = invoke(hosts, out, caller, [core_path, facade], "reverse", oracle)
    require(rc_r == 0 and not stderr_r and stdout_r == stdout, "reverse differential failed")
    require(files_fwd[0].read_bytes() == files_rev[0].read_bytes() and
            files_fwd[1].read_bytes() == files_rev[1].read_bytes(), "forward/reverse traces differ")

    app, core = Image(caller, digest(caller)), Image(core_path, CORE)
    try:
        roots, helpers, services, throws = check_trace(app, core, files_fwd)
        total_roots = sum(roots.values())
        total_helpers = sum(helpers.values())
        print(f"AUDIT OK: 16/16 Convert Hex roots ({total_roots} calls), {len(helpers)} unique CoreLib helpers "
              f"({total_helpers} enters), {len(services)} services, {throws} throws, 0 native 100B7", flush=True)

        # 2. Refusal matrix (pre-execution status 5, zero executed bytes)
        reject_pre(hosts, out, caller, [facade], "missing-core", encode_row, 5, "assembly: missing identity")
        reject_pre(hosts, out, caller, [facade, core_path, core_path], "duplicate-core", encode_row, 5, "assembly: ambiguous identity")
        wrong_key = patch(out, "wrong-key", caller, "08B03F5F7F11D50A3A", 8, 0x3B)
        reject_pre(hosts, out, wrong_key, [facade, core_path], "wrong-key", encode_row, 5,
                   "0x06000006 IL_0008: unsupported constructed receiver")
        # EncodeStrings first binds ReadOnlySpan<byte>. Also check an entry whose
        # first external call is Convert.ToHexStringLower(byte[]) itself.
        reject_pre(hosts, out, wrong_key, [facade, core_path], "wrong-key-convert", decode_row, 5,
                   "0x06000008 IL_000D: unbound external method")

        # Tamper SIMD guard in EncodeToUtf16 (06002B41): brfalse.s (2C) -> brtrue.s (2D)
        enc16_il = core.method("06002B41").code.hex()
        bad_enc_guard = patch(out, "bad-enc-simd", core_path, enc16_il, 7, 0x2D)
        reject_pre(hosts, out, caller, [facade, bad_enc_guard], "bad-enc-simd", encode_row, 5,
                   "invalid EncodeTo SIMD guard")

        # Tamper SIMD guard in TryDecodeFromUtf16 (06002B46): brtrue.s (2D) -> brfalse.s (2C)
        dec16_il = core.method("06002B46").code.hex()
        bad_dec_guard = patch(out, "bad-dec-simd", core_path, dec16_il, 11, 0x2C)
        reject_pre(hosts, out, caller, [facade, bad_dec_guard], "bad-dec-simd", decode_row, 5,
                   "invalid TryDecode SIMD guard")

        # Tamper CharToHexLookup (06002B4E) length 0x0100 -> 0x0180 (mismatches FieldRVA extent -> status=3)
        tbl_il = core.method("06002B4E").code.hex()
        bad_tbl = patch(out, "bad-hex-table", core_path, tbl_il, 6, 0x80)
        reject_pre(hosts, out, caller, [facade, bad_tbl], "bad-hex-table", decode_row, 3,
                   "CoreLib byte extent mismatch")

        # Tamper ToCharsBuffer (06002B3D): IL_002D ldc.i4.1 (0x17) -> ldc.i4.0 (0x16)
        # Causes both char writes to hit startingIndex, leaving startingIndex+1 unwritten -> runtime status 3!
        tcb_il = core.method("06002B3D").code.hex()
        bad_tcb = patch(out, "incomplete-str", core_path, tcb_il, 0x2D, 0x16)
        sub_enc = out / "incomplete-str.oracle.tsv"
        sub_enc.write_bytes(encode_row)
        rc_i, stdout_i, stderr_i, _ = invoke(hosts, out, caller, [facade, bad_tcb], "incomplete-str", sub_enc)
        # input=0 is empty (returns String.Empty); inputs 1,-1,Min,Max fail with incomplete string construction (4 rows)
        require(rc_i == 1 and b"PASS " not in stdout_i and
                stderr_i.count(b"incomplete string construction") == 4 and
                stderr_i.count(b"status=3") == 4,
                f"incomplete-str mismatch: rc={rc_i} stderr={stderr_i.decode('utf-8', 'replace')}")

        # Live semantic IL mutation proof: in Convert.ToHexStringLower(ReadOnlySpan<byte>) (0600104B),
        # mutate `ldc.i4 0x00002020` (Casing.Lower) low byte 0x20 -> 0x00 (offset 39) -> 0x2000.
        # Verification still accepts it and execution succeeds with status=0, but inputs containing
        # hex letters A-F (-1, MinValue, MaxValue; note input=0 is "" and input=1 is 0x11 -> "11")
        # differ from the .NET 10.0.14 oracle (proving live CoreLib IL execution rather than native fallback).
        lower_il = core.method("0600104B").code.hex()
        mut_lower = patch(out, "live-casing-mut", core_path, lower_il, 39, 0x00)
        sub_mut = out / "live-casing-mut.oracle.tsv"
        sub_mut.write_bytes(encode_row)
        rc_m, stdout_m, stderr_m, files_m = invoke(hosts, out, caller, [facade, mut_lower], "live-casing-mut", sub_mut)
        require(rc_m == 1 and b"PASS " not in stdout_m and
                stderr_m.count(b"status=0") == 3 and b"status=5" not in stderr_m and
                files_m[1].stat().st_size > 0,
                f"live-casing-mut mismatch: rc={rc_m} stderr={stderr_m.decode('utf-8', 'replace')}")

        # 3. Bare-load standalone fallback control (no dependencies -> legacy native ConvertValue still works)
        bare_row = next(line for line in oracle_lines if line.startswith(b"Entry\tAllBytesRoundtrip\t"))
        bare_oracle = out / "bare.oracle.tsv"
        bare_oracle.write_bytes(bare_row)
        rc_b, stdout_b, stderr_b, files_b = invoke(hosts, out, caller, [], "bare-load", bare_oracle)
        require(rc_b == 0 and not stderr_b and b"PASS Entry::AllBytesRoundtrip 5" in stdout_b, "bare-load control failed")
        bare_disp = [line.split("\t") for line in files_b[0].read_text(encoding="utf-8").splitlines()]
        require(any(row[2] == "100B7" for row in bare_disp) and files_b[1].stat().st_size == 0,
                "bare-load did not use legacy standalone fallback")

        # 4. Restored valid run after refusals
        rc_ok, stdout_ok, stderr_ok, files_ok = invoke(hosts, out, caller, [facade, core_path], "restored", oracle)
        require(rc_ok == 0 and not stderr_ok and stdout_ok == stdout and
                files_ok[1].read_bytes() == files_fwd[1].read_bytes(), "restored run mismatch")

        # 5. Audit validator negative controls (must reject injected 100B7 or missing throw)
        bad_disp = out / "neg.dispatch.tsv"
        bad_disp.write_bytes(files_fwd[0].read_bytes() + b"Entry::EncodeStrings\tIL_0000\t100B7\t0A000001\tEntry::EncodeStrings\t06000001\n")
        caught = False
        try:
            check_trace(app, core, [bad_disp, files_fwd[1]])
        except (ValueError, RuntimeError):
            caught = True
        require(caught, "audit negative control failed to reject injected 100B7")

        bad_mng = out / "neg.managed.tsv"
        kept = [l for l in files_fwd[1].read_text(encoding="utf-8").splitlines(True) if not l.endswith("\tthrow\n")]
        bad_mng.write_text("".join(kept), encoding="utf-8")
        caught_throw = False
        try:
            check_trace(app, core, [files_fwd[0], bad_mng])
        except (ValueError, RuntimeError):
            caught_throw = True
        require(caught_throw, "audit negative control failed to reject missing throw before unwind")

        print("Convert Hex IL OK: dual-host, 10 methods / 50 rows, 16/16 roots, 8 tamper/refusal controls, live IL mutation proof, bare-load control, recovery, audit negative controls", flush=True)
    finally:
        app.close()
        core.close()


if __name__ == "__main__":
    main()
