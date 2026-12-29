"""Verify all 12 System.Convert Base64 overloads execute original .NET 10.0.14 CoreLib IL.

python -B tests/compat/bcl_audit/convert_base64.py --hosts HOSTS --out NEW
Uses the pinned Windows x64 SDK 10.0.403 and .NET 10.0.14 CoreLib.
"""
import argparse
from collections import Counter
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
    "0600102B": "System.Convert::ToBase64String",
    "0600102C": "System.Convert::ToBase64String",
    "0600102D": "System.Convert::ToBase64String",
    "0600102E": "System.Convert::ToBase64String",
    "0600102F": "System.Convert::ToBase64String",
    "06001030": "System.Convert::ToBase64CharArray",
    "06001031": "System.Convert::ToBase64CharArray",
    "06001032": "System.Convert::TryToBase64Chars",
    "06001036": "System.Convert::FromBase64String",
    "06001037": "System.Convert::TryFromBase64String",
    "06001038": "System.Convert::TryFromBase64Chars",
    "0600103B": "System.Convert::FromBase64CharArray",
}

REQUIRED_HELPERS = {
    "06001034": "System.Convert::ConvertToBase64Array",
    "06001035": "System.Convert::ToBase64_CalculateAndValidateOutputLength",
    "06001039": "System.Convert::CopyToTempBufferWithoutWhiteSpace",
    "0600103A": "System.Convert::IsSpace",
    "0600103C": "System.Convert::FromBase64CharPtr",
    "0600103D": "System.Convert::FromBase64_ComputeResultLength",
    "06000EED": "System.Convert::TryDecodeFromUtf16",
    "06000EEE": "System.Convert::Decode",
    "06000EEF": "System.Convert::WriteThreeLowOrderBytes",
    "06000EF0": "System.Convert::get_DecodingMap",
    "060002BC": "System.Array::Empty",
    "0600064C": "System.Math::DivRem",
    "06000966": "System.String::FastAllocateString",
    "060009BE": "System.String::GetPinnableReference",
    "0600194D": "System.MemoryExtensions::AsSpan",
    "06007BAE": "System.Runtime.InteropServices.MemoryMarshal::GetReference",
    "06007BAF": "System.Runtime.InteropServices.MemoryMarshal::GetReference",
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
    "06001FA1": "System.SR::get_Arg_EnumIllegalVal",
    "060021E3": "System.SR::get_Format_BadBase64Char",
    "0600217A": "System.SR::get_ArgumentOutOfRange_Generic_MustBeNonNegative",
    "0600217C": "System.SR::get_ArgumentOutOfRange_Generic_MustBeLessOrEqual",
}

REQUIRED_SERVICES = {
    "06000965": "System.String::FastAllocateString",
    "06004F37": "System.Runtime.Intrinsics.Vector128::get_IsHardwareAccelerated",
    "06008134": "System.Runtime.CompilerServices.RuntimeHelpers::IsReferenceOrContainsReferences",
    "06008363": "System.Runtime.CompilerServices.Unsafe::Add",
    "06008364": "System.Runtime.CompilerServices.Unsafe::Add",
    "06008382": "System.Runtime.CompilerServices.Unsafe::NullRef",
    "06007BA9": "System.Runtime.InteropServices.MemoryMarshal::GetArrayDataReference",
    "06001F56": "System.SR::GetResourceString",
    "06001F57": "System.SR::Format",
    "06001F58": "System.SR::Format",
    "06001F59": "System.SR::Format",
    "06001310": "System.FormatException::.ctor",
    "06000C95": "System.ArgumentNullException::.ctor",
    "06000C8A": "System.ArgumentException::.ctor",
    "06000CA2": "System.ArgumentOutOfRangeException::.ctor",
}


def prepare(dotnet, source, out):
    compiler = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / PATCH / "ref/net10.0"
    caller = out / "ConvertBase64.dll"
    cfg = {
        "runtimeOptions": {
            "tfm": "net10.0",
            "rollForward": "Disable",
            "framework": {"name": "Microsoft.NETCore.App", "version": PATCH},
        }
    }
    caller.with_suffix(".runtimeconfig.json").write_text(json.dumps(cfg), encoding="ascii")
    shutil.copyfile(source, out / "ConvertBase64.cs")
    subprocess.run(
        [
            str(dotnet), str(compiler), "-nologo", "-nostdlib+", "-langversion:14", "-noconfig",
            "-optimize+", "-warnaserror+", "-deterministic+", "-out:" + caller.name,
            *["-r:" + str(ref) for ref in sorted(refs.glob("*.dll"))], "ConvertBase64.cs",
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
    pairs = []
    for caller_tok, site, decl_tok, impl_tok in (
        ("06008170", "IL_000A", "06000B0D", "060008C0"),  # TypeHandleOf -> RuntimeType::get_TypeHandle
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
                if src == CORE:
                    require(method.ordinary_il(), f"non-IL managed enter {sym}")
                    helper_counts[tok] += 1
            elif ev.event == "service":
                service_counts[tok] += 1
            elif ev.event == "throw":
                throw_count += 1

    missing_roots = [tok for tok in ROOTS if root_counts[tok, "return"] + root_counts[tok, "unwind"] == 0]
    require(not missing_roots, f"missing executed Convert Base64 roots: {missing_roots}")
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
            fragment.encode() in stderr,
            f"{label} refusal mismatch: rc={rc} stderr={stderr.decode('utf-8', 'replace')}")
    require(all(path.stat().st_size == 0 for path in files), f"{label} executed before refusal")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("ConvertBase64.cs.in"))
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
    decode_row = next(line for line in oracle_lines if line.startswith(b"Entry\tDecodeStringsAndArrays\t"))

    # 1. Dual-host normal and reversed dependency load order
    rc, stdout, stderr, files_fwd = invoke(hosts, out, caller, [facade, core_path], "linked", oracle)
    require(rc == 0 and not stderr and b"methods=10 rows=50 exceptions=0" in stdout,
            f"linked differential failed: rc={rc} stderr={stderr.decode('utf-8', 'replace')}")
    rc_r, stdout_r, stderr_r, files_rev = invoke(hosts, out, caller, [core_path, facade], "reverse", oracle)
    require(rc_r == 0 and not stderr_r and stdout_r == stdout, "reverse differential failed")
    require(files_fwd[1].read_bytes() == files_rev[1].read_bytes(), "forward/reverse managed traces differ")
    # Note: System.SpanHelpers::Memmove inside String.Substring may take either copy direction depending
    # on process heap address ordering; verify all Convert Base64 dispatches and full managed trace match.
    b64_fwd = [l for l in files_fwd[0].read_text(encoding="utf-8").splitlines() if "Base64" in l]
    b64_rev = [l for l in files_rev[0].read_text(encoding="utf-8").splitlines() if "Base64" in l]
    require(b64_fwd == b64_rev and len(b64_fwd) > 0, "forward/reverse Convert Base64 dispatch traces differ")

    app, core = Image(caller, digest(caller)), Image(core_path, CORE)
    try:
        roots, helpers, services, throws = check_trace(app, core, files_fwd)
        total_roots = sum(roots.values())
        total_helpers = sum(helpers.values())
        print(f"AUDIT OK: 12/12 Convert Base64 roots ({total_roots} calls), {len(helpers)} unique CoreLib helpers "
              f"({total_helpers} enters), {len(services)} services, {throws} throws, 0 native 100B7", flush=True)

        # 2. Refusal & tamper matrix (pre-execution status 5/3 with zero executed bytes)
        reject_pre(hosts, out, caller, [facade], "missing-core", encode_row, 5, "assembly: missing identity")
        reject_pre(hosts, out, caller, [facade, core_path, core_path], "duplicate-core", encode_row, 5,
                   "assembly: ambiguous identity")
        wrong_key = patch(out, "wrong-key", caller, "08B03F5F7F11D50A3A", 8, 0x3B)
        reject_pre(hosts, out, wrong_key, [facade, core_path], "wrong-key", encode_row, 5,
                   "unsupported constructed receiver")

        # Tamper SIMD guard in ToBase64String(ROS) (0600102F): IL_004C brfalse.s (2C) -> brtrue.s (2D)
        to_span_il = core.method("0600102F").code.hex()
        bad_simd = patch(out, "bad-b64-simd", core_path, to_span_il, 0x4C, 0x2D)
        reject_pre(hosts, out, caller, [facade, bad_simd], "bad-b64-simd", encode_row, 5, "invalid Base64 SIMD guard")

        # Tamper ConvertToBase64Array (06001034) encode table length 65 (0x41) -> 64 (0x40) at IL_0014
        conv_il = core.method("06001034").code.hex()
        bad_enc_tbl = patch(out, "bad-enc-table", core_path, conv_il, 0x14, 0x40)
        reject_pre(hosts, out, caller, [facade, bad_enc_tbl], "bad-enc-table", encode_row, 5,
                   "invalid Base64 encode table pattern")

        # Tamper get_DecodingMap (06000EF0) length 0x0100 -> 0x0180 (FieldRVA extent mismatch -> status=3)
        dec_m = core.method("06000EF0")
        dec_raw = bytearray(core_path.read_bytes())
        dec_pos = core.offset(dec_m.rva) + 1  # tiny IL header (1 byte)
        require(bytes(dec_raw[dec_pos:dec_pos + len(dec_m.code)]) == dec_m.code and dec_raw[dec_pos + 6] == 0x00,
                "bad-dec-table offset drift")
        dec_raw[dec_pos + 6] = 0x80
        bad_dec_tbl = out / "bad-dec-table.dll"
        bad_dec_tbl.write_bytes(dec_raw)
        reject_pre(hosts, out, caller, [facade, bad_dec_tbl], "bad-dec-table", decode_row, 3,
                   "CoreLib byte extent mismatch")

        # Tamper ConvertToBase64Array (06001034) IL_0075 ldc.i4.1 (0x17) -> ldc.i4.0 (0x16)
        # Causes char j+1 to overwrite char j, leaving j+1 unwritten -> runtime status=3 incomplete string construction!
        bad_str = patch(out, "incomplete-str", core_path, conv_il, 0x75, 0x16)
        sub_enc = out / "incomplete-str.oracle.tsv"
        sub_enc.write_bytes(encode_row)
        rc_i, stdout_i, stderr_i, _ = invoke(hosts, out, caller, [facade, bad_str], "incomplete-str", sub_enc)
        # Inputs 1 (encodes b3), Min (57 bytes), Max (100 bytes) hit main loop -> 3 status=3 errors
        require(rc_i == 1 and b"PASS " not in stdout_i and
                stderr_i.count(b"incomplete string construction") == 3 and
                stderr_i.count(b"status=3") == 3,
                f"incomplete-str mismatch: rc={rc_i} stderr={stderr_i.decode('utf-8', 'replace')}")

        # Live semantic IL mutation proof: in ConvertToBase64Array (06001034), mutate the 76-char line wrap
        # constant `ldc.i4.s 76` (0x4C at IL_0038) -> `ldc.i4.s 72` (0x48). Verification accepts it and
        # execution succeeds with status=0, but the 3 inputs with >=76-char InsertLineBreaks output
        # (1 via b58/b76, MinValue via 57B, MaxValue via 100B) produce different hashes (proving live CoreLib IL).
        mut_wrap = patch(out, "live-wrap-mut", core_path, conv_il, 0x38, 0x48)
        sub_mut = out / "live-wrap-mut.oracle.tsv"
        sub_mut.write_bytes(encode_row)
        rc_m, stdout_m, stderr_m, files_m = invoke(hosts, out, caller, [facade, mut_wrap], "live-wrap-mut", sub_mut)
        require(rc_m == 1 and b"PASS " not in stdout_m and
                stderr_m.count(b"status=0") >= 2 and b"status=5" not in stderr_m and
                files_m[1].stat().st_size > 0,
                f"live-wrap-mut mismatch: rc={rc_m} stderr={stderr_m.decode('utf-8', 'replace')}")

        # 3. Bare-load standalone fallback control (no dependencies -> legacy native ConvertValue still works)
        bare_oracle = out / "bare.oracle.tsv"
        bare_oracle.write_bytes(encode_row)
        rc_b, stdout_b, stderr_b, files_b = invoke(hosts, out, caller, [], "bare-load", bare_oracle)
        require(rc_b == 0 and not stderr_b and b"PASS Entry::EncodeStrings 5" in stdout_b, "bare-load control failed")
        bare_disp = [line.split("\t") for line in files_b[0].read_text(encoding="utf-8").splitlines()]
        require(any(row[2] == "100B7" for row in bare_disp) and files_b[1].stat().st_size == 0,
                "bare-load did not use legacy standalone fallback")

        # 4. Restored valid run after refusals
        rc_ok, stdout_ok, stderr_ok, files_ok = invoke(hosts, out, caller, [facade, core_path], "restored", oracle)
        require(rc_ok == 0 and not stderr_ok and stdout_ok == stdout and
                files_ok[1].read_bytes() == files_fwd[1].read_bytes(), "restored run mismatch")

        # 5. Audit negative controls (must reject injected 100B7 or stripped throw)
        bad_disp = out / "neg.dispatch.tsv"
        bad_disp.write_bytes(files_fwd[0].read_bytes() +
                             b"Entry::EncodeStrings\tIL_0000\t100B7\t0A000001\tEntry::EncodeStrings\t06000001\n")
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

        print("Convert Base64 IL OK: dual-host, 10 methods / 50 rows, 12/12 roots, 7 tamper/refusal controls, "
              "live IL mutation proof, bare-load control, recovery, audit negative controls", flush=True)
    finally:
        app.close()
        core.close()


if __name__ == "__main__":
    main()
