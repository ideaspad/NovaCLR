"""Verify System.Text.Json.Utf8JsonWriter & JsonWriterOptions original .NET 10.0.14 IL execution.

python -B json_writer_il.py --hosts HOSTS --out NEW
Tests dual-host (priority_plain + bcl_audit_host) differential parity against SDK 10.0.403 /
.NET 10.0.14, balanced enter/return/unwind audit across System.Text.Json.dll and
System.Memory.dll (ArrayBufferWriter<byte>), strict service boundary auditing, missing-dep
refusal (zero legacy downgrade), live-IL mutation proof, and tampered-IL pre-execution refusal.
"""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys

HERE = Path(__file__).resolve().parent
REPO_AUDIT = (Path(__file__).resolve().parents[3] / "tests/compat/bcl_audit")
if (HERE / "decimal_cases.py").is_file():
    sys.path.insert(0, str(HERE))
else:
    sys.path.insert(0, str(REPO_AUDIT))

from decimal_cases import CORE, digest
from migration import ROOT, require
from string_char_edges import invoke
from sum_il import PATCH, SDK, check_files

RUNTIME = "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445"
MEMORY = "5bbec55d9b01c664055180840b651b1b1f01c15f7f45ee84192b95a09f2c355b"
WEB = "319eb068c30ae985653a31911086141f5ba26b99e0ce7ff083f455ad42d4c584"
JSON = "ff440fd7d4ae3d5a6d080c1ebaaae7d5f4145ea162ab12bf8931e92b4311f469"

REQUIRED_IMAGES = {
    "System.Private.CoreLib.dll": CORE,
    "System.Runtime.dll": RUNTIME,
    "System.Memory.dll": MEMORY,
    "System.Text.Encodings.Web.dll": WEB,
    "System.Text.Json.dll": JSON,
}

EXPECTED_JSON_IL = {
    "System.Text.Json.Utf8JsonWriter::.ctor",
    "System.Text.Json.Utf8JsonWriter::SetOptions",
    "System.Text.Json.Utf8JsonWriter::WriteStartObject",
    "System.Text.Json.Utf8JsonWriter::WriteEndObject",
    "System.Text.Json.Utf8JsonWriter::WriteStartArray",
    "System.Text.Json.Utf8JsonWriter::WriteEndArray",
    "System.Text.Json.Utf8JsonWriter::WritePropertyName",
    "System.Text.Json.Utf8JsonWriter::WriteString",
    "System.Text.Json.Utf8JsonWriter::WriteStringValue",
    "System.Text.Json.Utf8JsonWriter::WriteNumber",
    "System.Text.Json.Utf8JsonWriter::WriteNumberValue",
    "System.Text.Json.Utf8JsonWriter::WriteBoolean",
    "System.Text.Json.Utf8JsonWriter::WriteBooleanValue",
    "System.Text.Json.Utf8JsonWriter::WriteNull",
    "System.Text.Json.Utf8JsonWriter::WriteNullValue",
    "System.Text.Json.Utf8JsonWriter::Flush",
    "System.Text.Json.Utf8JsonWriter::Dispose",
    "System.Text.Json.Utf8JsonWriter::Reset",
    "System.Text.Json.Utf8JsonWriter::ResetHelper",
    "System.Text.Json.Utf8JsonWriter::Grow",
    "System.Text.Json.Utf8JsonWriter::FirstCallToGetMemory",
    "System.Text.Json.Utf8JsonWriter::TranscodeAndWrite",
    "System.Text.Json.Utf8JsonWriter::WriteStartIndented",
    "System.Text.Json.Utf8JsonWriter::WriteEndIndented",
    "System.Text.Json.Utf8JsonWriter::WriteStringEscapeValue",
    "System.Text.Json.BitStack::PushTrue",
    "System.Text.Json.BitStack::PushFalse",
    "System.Text.Json.BitStack::PushToArray",
    "System.Text.Json.BitStack::DoubleArray",
    "System.Text.Json.BitStack::Pop",
    "System.Text.Json.JsonWriterHelper::EscapeString",
    "System.Text.Json.JsonWriterHelper::EscapeNextChars",
    "System.Text.Json.JsonWriterHelper::NeedsEscaping",
    "System.Text.Json.JsonWriterHelper::WriteIndentation",
    "System.Text.Json.JsonWriterHelper::ToUtf8",
    "System.Text.Json.JsonWriterOptions::.cctor",
    "System.Text.Json.JsonWriterOptions::set_Indented",
    "System.Text.Json.JsonWriterOptions::set_IndentCharacter",
    "System.Text.Json.JsonWriterOptions::set_IndentSize",
    "System.Text.Json.JsonWriterOptions::set_NewLine",
    "System.Text.Json.JsonWriterOptions::set_MaxDepth",
    "System.Text.Json.JsonWriterOptions::set_SkipValidation",
    "System.Text.Json.JsonWriterOptions::set_Encoder",
    "System.Text.Json.ThrowHelper::GetResourceString",
    "System.Text.Json.ThrowHelper::GetInvalidOperationException",
    "System.Text.Json.ThrowHelper::ThrowObjectDisposedException_Utf8JsonWriter",
}

EXPECTED_MEMORY_IL = {
    "System.Buffers.ArrayBufferWriter`1::.ctor",
    "System.Buffers.ArrayBufferWriter`1::GetMemory",
    "System.Buffers.ArrayBufferWriter`1::Advance",
    "System.Buffers.ArrayBufferWriter`1::CheckAndResizeBuffer",
    "System.Buffers.ArrayBufferWriter`1::get_WrittenSpan",
    "System.Buffers.ArrayBufferWriter`1::get_WrittenCount",
    "System.Buffers.ArrayBufferWriter`1::Clear",
}

EXPECTED_SERVICES = {
    "System.Buffers.Text.Utf8Formatter::TryFormat",
    "System.Text.Unicode.Utf8::FromUtf16",
    "System.Text.Encodings.Web.TextEncoder::FindFirstCharacterToEncode",
    "System.Text.Encodings.Web.TextEncoder::Encode",
    "System.IO.Stream::Write",
    "System.IO.Stream::Flush",
    "System.Array::Resize",
    "System.SR::GetResourceString",
}


def resolve_cases_file(source):
    candidates = [
        source.parent.parent / "coverage/cases/JsonWriterCases.cs",
        source.parent.parent.parent / "cases/JsonWriterCases.cs",
        ROOT / "tests/compat/coverage/cases/JsonWriterCases.cs",
    ]
    for p in candidates:
        if p.is_file():
            return p
    raise RuntimeError("Could not locate JsonWriterCases.cs")


def prepare(dotnet, source, out):
    compiler = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / PATCH / "ref/net10.0"
    caller = out / "JsonWriterProbe.dll"
    cfg = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                              "framework": {"name": "Microsoft.NETCore.App", "version": PATCH}}}
    caller.with_suffix(".runtimeconfig.json").write_text(json.dumps(cfg), encoding="ascii")
    shutil.copyfile(source, out / "JsonWriterProbe.cs")
    shutil.copyfile(resolve_cases_file(source), out / "JsonWriterCases.cs")
    subprocess.run(
        [dotnet, compiler, "-nologo", "-nostdlib+", "-langversion:14", "-noconfig", "-optimize+",
         "-warnaserror+", "-deterministic+", "-out:" + caller.name,
         *["-r:" + str(ref) for ref in sorted(refs.glob("*.dll"))],
         "JsonWriterProbe.cs", "JsonWriterCases.cs"],
        cwd=out, check=True, timeout=150,
    )
    oracle = out / "oracle.tsv"
    with oracle.open("wb") as output:
        subprocess.run([dotnet, caller], cwd=out, stdout=output, check=True, timeout=90)
    rows = [row.split("\t") for row in oracle.read_text(encoding="ascii").splitlines()]
    require(len(rows) == 10 and all(len(r) == 7 and r[0] == "JsonWriterProbe" for r in rows),
            f"unexpected oracle rows: {len(rows)}")
    for _, method, *vals in rows:
        for v in vals:
            require(v not in ("-1", "-2", "-3", "-4", "-5", "-6", "-7", "-8", "-9", "-10"),
                    f"oracle sentinel failure in {method}: {vals}")
    return caller, oracle


def check_trace(files):
    dispatch_path, events_path = files
    dispatch_lines = [line.split("\t") for line in dispatch_path.read_text(encoding="utf-8").splitlines() if line]
    event_lines = [line.split("\t") for line in events_path.read_text(encoding="utf-8").splitlines() if line]

    # Verify zero legacy native Builtin::JsonWriter dispatches (no native Utf8JsonWriter/JsonWriterOptions builtin).
    for row in dispatch_lines:
        sym = row[0] if row else ""
        code = row[2] if len(row) > 2 else ""
        # 20000 / 20001 are linked-IL managed root trace markers; legacy native builtins use other codes.
        if code not in ("20000", "20001"):
            require("Utf8JsonWriter" not in sym and "JsonWriterOptions" not in sym,
                    f"unexpected legacy JSON writer dispatch: {row}")

    json_entered = Counter()
    json_exited = Counter()
    mem_entered = Counter()
    mem_exited = Counter()
    services = Counter()
    service_entered = Counter()
    stack = []
    total_events = 0

    for row in event_lines:
        if len(row) != 9:
            continue
        entry, source, caller, label, member, dest, token, symbol, event = row
        if dest not in (JSON, MEMORY) and source not in (JSON, MEMORY):
            continue
        total_events += 1
        if event == "enter":
            stack.append((dest, token, symbol))
            if dest == JSON:
                json_entered[symbol] += 1
            elif dest == MEMORY:
                mem_entered[symbol] += 1
            else:
                service_entered[symbol] += 1
        elif event in ("return", "unwind"):
            require(stack and stack[-1] == (dest, token, symbol),
                    f"unbalanced exit {event} for {symbol}, top={stack[-1] if stack else None}")
            stack.pop()
            if dest == JSON:
                json_exited[symbol] += 1
            elif dest == MEMORY:
                mem_exited[symbol] += 1
        elif event == "service":
            services[symbol] += 1
        else:
            raise AssertionError(f"unexpected event kind: {event}")

    require(not stack, f"unterminated managed frames: {stack[:5]}")
    require(json_entered == json_exited, "unbalanced System.Text.Json enter/exit")
    require(mem_entered == mem_exited, "unbalanced System.Memory enter/exit")
    for sym in EXPECTED_JSON_IL:
        require(json_entered[sym] > 0, f"missing System.Text.Json IL execution: {sym}")
    for sym in EXPECTED_MEMORY_IL:
        require(mem_entered[sym] > 0, f"missing System.Memory ArrayBufferWriter IL execution: {sym}")
    for sym in EXPECTED_SERVICES:
        require(services[sym] > 0, f"missing expected service audit event: {sym}")
        require(service_entered[sym] == 0, f"service wrongly audited as IL enter: {sym}")
    return total_events, len(json_entered), len(mem_entered), sum(services.values())


def run_dual_host(hosts, out, caller, images, tag, cases_tsv):
    """Run BOTH priority_plain.exe and bcl_audit_host.exe and verify identical exit/stdout/stderr."""
    rc, stdout, stderr, paths = invoke(hosts, out, caller, images, tag, cases_tsv)
    return (rc, stdout, stderr), paths


def find_unique_bytes(data, needle):
    idx = data.find(needle)
    require(idx != -1, f"pattern not found: {needle.hex()}")
    require(data.find(needle, idx + 1) == -1, f"pattern not unique: {needle.hex()}")
    return idx


def write_single_case(oracle, out, name, method):
    line = next(l for l in oracle.read_bytes().splitlines(True)
                if l.startswith(f"JsonWriterProbe\t{method}\t".encode()))
    p = out / f"{name}.tsv"
    p.write_bytes(line)
    return p


def check_refusals_and_tampers(hosts, out, caller, oracle, images_map):
    base_list = [
        images_map["System.Runtime.dll"],
        images_map["System.Private.CoreLib.dll"],
        images_map["System.Memory.dll"],
        images_map["System.Text.Encodings.Web.dll"],
        images_map["System.Text.Json.dll"],
    ]
    buf_tsv = write_single_case(oracle, out, "buf_only", "BufferWriterBasic")
    stream_tsv = write_single_case(oracle, out, "stream_only", "StreamBasicAndGrowth")
    lit_tsv = write_single_case(oracle, out, "lit_only", "LiteralTrueProbe")

    # 1. Missing System.Text.Json.dll -> BufferWriterBasic refused status=5, 0 events
    no_json = [p for p in base_list if p.name != "System.Text.Json.dll"]
    (rc, stdout, stderr), files = run_dual_host(hosts, out, caller, no_json, "missing_json", buf_tsv)
    require(rc == 1 and b"PASS " not in stdout and stderr.count(b"status=5") == 5, "missing_json refusal")
    require(files[1].stat().st_size == 0, "missing_json emitted events")

    # 2-5. Missing any of CoreLib / Runtime / Memory / Encodings.Web WITH System.Text.Json.dll loaded
    #      -> StreamBasicAndGrowth MUST refuse status=5 with ZERO legacy downgrade and ZERO events!
    for omit in ("System.Private.CoreLib.dll", "System.Runtime.dll", "System.Memory.dll", "System.Text.Encodings.Web.dll"):
        subset = [p for p in base_list if p.name != omit]
        tag = "missing_" + omit.replace(".dll", "").replace(".", "_")
        (rc, stdout, stderr), files = run_dual_host(hosts, out, caller, subset, tag, stream_tsv)
        require(rc == 1 and b"PASS " not in stdout and stderr.count(b"status=5") == 5, f"{tag} refusal")
        require(files[1].stat().st_size == 0, f"{tag} emitted events (possible downgrade)")

    # 6. Live-IL mutation #1: patch "true" RVA bytes ("true" -> "trux") in System.Text.Json.dll
    json_bytes = bytearray(images_map["System.Text.Json.dll"].read_bytes())
    # Unique RVA literal "true\0\0\0\0" followed by AllowList zeros or preceding pattern; locate exact "true\0\0\0\0" at file offset matching RVA 0x3A700.
    # Find via PE section mapping for RVA 0x3A700 (exact verified offset in .NET 10.0.14 System.Text.Json.dll)
    import struct
    pe_off = struct.unpack_from("<I", json_bytes, 0x3C)[0]
    nsec = struct.unpack_from("<H", json_bytes, pe_off + 6)[0]
    opt_sz = struct.unpack_from("<H", json_bytes, pe_off + 20)[0]
    sec_off = pe_off + 24 + opt_sz
    def rva_to_off(raw, rva):
        p = struct.unpack_from("<I", raw, 0x3C)[0]
        n = struct.unpack_from("<H", raw, p + 6)[0]
        o = struct.unpack_from("<H", raw, p + 20)[0]
        s = p + 24 + o
        for i in range(n):
            vsz, va, rsz, ra = struct.unpack_from("<IIII", raw, s + i * 40 + 8)
            if va <= rva < va + max(vsz, rsz):
                return ra + (rva - va)
        raise AssertionError(f"RVA {hex(rva)} unmapped")

    true_off = rva_to_off(json_bytes, 0x3A700)
    require(bytes(json_bytes[true_off:true_off + 4]) == b"true", "unexpected TrueValue RVA bytes")
    mut_true = bytearray(json_bytes)
    mut_true[true_off + 3] = ord('x')
    mut_true_path = out / "System.Text.Json.mut_true.dll"
    mut_true_path.write_bytes(mut_true)
    # Expected hash for "trux" with inputs [-3, 0, 1, 7, 42]
    def hash_bytes(bs, seed):
        h = seed
        for b in bs:
            h = ((h * 31 + b) & 0xFFFFFFFF)
        if h >= 0x80000000:
            h -= 0x100000000
        return h
    trux_tsv = out / "trux.tsv"
    trux_vals = [str(hash_bytes(b"trux", x)) for x in (0, 1, -1, -2147483648, 2147483647)]
    trux_tsv.write_text("JsonWriterProbe\tLiteralTrueProbe\t" + "\t".join(trux_vals) + "\n", encoding="ascii")
    mut_list = [*base_list[:-1], mut_true_path]
    (rc, stdout, stderr), files = run_dual_host(hosts, out, caller, mut_list, "live_mut_true", trux_tsv)
    require(rc == 0 and not stderr and b"PASS " in stdout, f"live_mut_true failed: {stderr.decode('utf-8','replace')}")

    # 7. Tampered invalid IL opcode in System.Text.Json.dll (WriteBooleanValue -> break 0x01)
    # Locate WriteBooleanValue IL (06000668, il=50): starts with ldarg.0; ldflda _options; call get_IndentedOrNotSkipValidation...
    # Patch first byte of WriteBooleanValue (via unique IL snippet from System.Text.Json.dll)
    # Even cleaner: patch first byte of JsonConstants::get_TrueValue (12-byte body: 7F BE 04 00 04 1A 73 ... 2A)
    true_getter_il = bytes.fromhex("7FBE0400041A73")
    tg_off = find_unique_bytes(json_bytes, true_getter_il)
    bad_json = bytearray(json_bytes)
    bad_json[tg_off] = 0x01  # break (unsupported IL opcode -> status=5 before execution)
    bad_json_path = out / "System.Text.Json.tampered.dll"
    bad_json_path.write_bytes(bad_json)
    (rc, stdout, stderr), files = run_dual_host(hosts, out, caller, [*base_list[:-1], bad_json_path], "tampered_json", lit_tsv)
    require(rc == 1 and b"PASS " not in stdout and stderr.count(b"status=5") == 5,
            f"tampered_json refusal failed: {stderr.decode('utf-8','replace')}")
    require(files[1].stat().st_size == 0, "tampered_json executed events")

    # 8. Tampered invalid IL opcode in System.Memory.dll (ArrayBufferWriter<T>::GetMemory -> break 0x01)
    mem_bytes = bytearray(images_map["System.Memory.dll"].read_bytes())
    # ArrayBufferWriter`1::GetMemory starts with: 02 03 28 .. 02 7B .. 02 7B .. 28 .. 2A (check unique prefix from inspect_mem_il!)
    # Unique byte sequence in CheckAndResizeBuffer: 20 00 01 00 00 (ldc.i4 256) followed by call Math.Max
    abw_il = bytes.fromhex("07200001000028")
    abw_off = find_unique_bytes(mem_bytes, abw_il)
    bad_mem = bytearray(mem_bytes)
    bad_mem[abw_off] = 0x01  # break opcode inside CheckAndResizeBuffer
    bad_mem_path = out / "System.Memory.tampered.dll"
    bad_mem_path.write_bytes(bad_mem)
    bad_mem_list = [p if p.name != "System.Memory.dll" else bad_mem_path for p in base_list]
    (rc, stdout, stderr), files = run_dual_host(hosts, out, caller, bad_mem_list, "tampered_mem", lit_tsv)
    require(rc == 1 and b"PASS " not in stdout and stderr.count(b"status=5") == 5,
            f"tampered_mem refusal failed: {stderr.decode('utf-8','replace')}")
    require(files[1].stat().st_size == 0, "tampered_mem executed events")

    # 9. Restored original images -> 100% PASS
    (rc, stdout, stderr), _ = run_dual_host(hosts, out, caller, base_list, "restored", lit_tsv)
    require(rc == 0 and not stderr and b"PASS " in stdout, "restored original images failed")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("JsonWriterProbe.cs.in"))
    options = parser.parse_args()
    hosts, out = options.hosts.resolve(), options.out.resolve()
    if out.exists():
        shutil.rmtree(out)
    out.mkdir(parents=True)
    dotnet = Path(shutil.which("dotnet")).resolve()
    runtime = dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH
    check_files(runtime, REQUIRED_IMAGES)
    images_map = {name: runtime / name for name in REQUIRED_IMAGES}
    fwd_images = [
        images_map["System.Runtime.dll"],
        images_map["System.Private.CoreLib.dll"],
        images_map["System.Memory.dll"],
        images_map["System.Text.Encodings.Web.dll"],
        images_map["System.Text.Json.dll"],
    ]
    rev_images = list(reversed(fwd_images))

    caller, oracle = prepare(dotnet, options.source, out)

    # Forward load order (dual host)
    (rc, stdout, stderr), files = run_dual_host(hosts, out, caller, fwd_images, "linked_fwd", oracle)
    require(rc == 0 and not stderr and b"methods=10 rows=50 exceptions=0" in stdout,
            f"linked_fwd failed: rc={rc}\n{stdout.decode('utf-8','replace')}\n{stderr.decode('utf-8','replace')}")
    total_events, n_json_syms, n_mem_syms, n_svc = check_trace(files)

    # Reverse load order (dual host, byte-identical output)
    (rc_r, stdout_r, stderr_r), files_r = run_dual_host(hosts, out, caller, rev_images, "linked_rev", oracle)
    require(rc_r == 0 and not stderr_r and stdout_r == stdout, "reverse load order mismatch")
    check_trace(files_r)

    # Refusal + live-IL mutation + tampered-IL controls (dual host)
    check_refusals_and_tampers(hosts, out, caller, oracle, images_map)

    print(f"Utf8JsonWriter IL OK: both hosts, 10 methods / 50 rows (fwd+rev), "
          f"{total_events} balanced audit events ({n_json_syms} System.Text.Json + {n_mem_syms} System.Memory IL symbols, "
          f"{n_svc} service calls), 9 refusal/tamper/live-mutation controls PASS")


if __name__ == "__main__":
    main()
