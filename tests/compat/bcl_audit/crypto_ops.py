"""Audit CryptographicOperations and RandomNumberGenerator original .NET 10.0.14 IL.

python -I -B tests/compat/bcl_audit/crypto_ops.py --hosts HOSTS --out NEW
Verifies dual-host parity (priority_plain + bcl_audit_host) against SDK 10.0.403 /
.NET 10.0.14, exact Crypto + CoreLib IL call graphs, strict "service" auditing on
Interop+BCrypt::BCryptGenRandom and QCall Buffer::ZeroMemoryInternal, refusal on
missing/tampered dependencies, live-IL mutation proof, and real OS NTSTATUS error path.
"""
import argparse
from collections import Counter
import json
from pathlib import Path
import shutil
import subprocess
import sys

HERE = Path(__file__).resolve().parent
AUDIT_DIR = HERE
if str(AUDIT_DIR) not in sys.path:
    sys.path.insert(0, str(AUDIT_DIR))

from decimal_cases import CORE, IMAGES, digest
from migration import ROOT, require
from string_char_edges import invoke, patch
from sum_il import PATCH, SDK, check_files

sys.path.insert(0, str(ROOT / "tools/compat/bcl_audit"))
from joint_pe import Image
sys.path.pop(0)

CRYPTO_SHA = "b043b1ed136164fd69606a9e7f26f1fc05d0c7cb888c0c00e3b58544623cc7e5"

CRYPTO_ROOTS = {
    "060007D9": "System.Security.Cryptography.CryptographicOperations::FixedTimeEquals",
    "060007DA": "System.Security.Cryptography.CryptographicOperations::ZeroMemory",
    "06000BD3": "System.Security.Cryptography.RandomNumberGenerator::Fill",
    "06000BD4": "System.Security.Cryptography.RandomNumberGenerator::GetInt32",
    "06000BD5": "System.Security.Cryptography.RandomNumberGenerator::GetInt32",
}

CRYPTO_NESTED = {
    "06000BE4": "System.Security.Cryptography.RandomNumberGeneratorImplementation::FillSpan",
    "06000BEB": "System.Security.Cryptography.RandomNumberGeneratorImplementation::GetBytes",
    "06000231": "System.SR::get_Argument_InvalidRandomRange",
}

CORE_NESTED = {
    "06001CDA": "System.ReadOnlySpan`1::get_Length",
    "06001CD9": "System.ReadOnlySpan`1::get_Item",
    "06001E84": "System.Span`1::Clear",
    "06001EAC": "System.SpanHelpers::ClearWithoutReferences",
    "0600036A": "System.Buffer::ZeroMemoryInternal",
    "06001E7A": "System.Span`1::get_Length",
    "06001E83": "System.Span`1::GetPinnableReference",
    "06001E77": "System.Span`1::.ctor",
    "06001E78": "System.Span`1::.ctor",
    "06007BAB": "System.Runtime.InteropServices.MemoryMarshal::AsBytes",
    "06007BAE": "System.Runtime.InteropServices.MemoryMarshal::GetReference",
    "06000CB2": "System.ArgumentOutOfRangeException::ThrowIfNegativeOrZero",
    "060016BB": "System.Int32::IsNegative",
    "060016C3": "System.Int32::System.Numerics.INumberBase<System.Int32>.IsZero",
    "06000CA9": "System.ArgumentOutOfRangeException::ThrowNegativeOrZero",
    "0600217B": "System.SR::get_ArgumentOutOfRange_Generic_MustBeNonNegativeNonZero",
}

STRICT_SERVICES = {
    (CRYPTO_SHA, "06000055"): "Interop+BCrypt::BCryptGenRandom",
    (CRYPTO_SHA, "06000219"): "System.SR::GetResourceString",
    (CORE, "0600035E"): "System.Buffer::ZeroMemoryInternal",
    (CORE, "06001F56"): "System.SR::GetResourceString",
    (CORE, "06001F58"): "System.SR::Format",
}


def prepare(dotnet, source, out):
    compiler = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / PATCH / "ref/net10.0"
    caller = out / "CryptoProbe.dll"
    cfg = {
        "runtimeOptions": {
            "tfm": "net10.0",
            "rollForward": "Disable",
            "framework": {"name": "Microsoft.NETCore.App", "version": PATCH},
        }
    }
    caller.with_suffix(".runtimeconfig.json").write_text(json.dumps(cfg), encoding="ascii")
    shutil.copyfile(source, out / "CryptoProbe.cs")
    subprocess.run(
        [
            dotnet, compiler, "-nologo", "-nostdlib+", "-langversion:14", "-noconfig", "-optimize+",
            "-warnaserror+", "-deterministic+", "-out:" + caller.name,
            *["-r:" + str(ref) for ref in sorted(refs.glob("*.dll"))], "CryptoProbe.cs",
        ],
        cwd=out, check=True, timeout=150,
    )
    oracle = out / "oracle.tsv"
    with oracle.open("xb") as output:
        subprocess.run([dotnet, caller], cwd=out, stdout=output, check=True, timeout=90)
    rows = [row.split("\t") for row in oracle.read_text(encoding="ascii").splitlines()]
    require(len(rows) == 8 and all(len(row) == 7 and row[0] == "Entry" for row in rows), "oracle row count")
    return caller, oracle


def check_trace(app, crypto, core, files):
    dispatch, events = [
        [line.split("\t") for line in path.read_text(encoding="utf-8").splitlines()]
        for path in files
    ]
    # Zero legacy native BinaryOp::FixedTimeEquals / ClearSensitive (10050) calls on CryptoProbe!
    require(not any(row[2] == "10050" and row[3] in ("00000011", "00000012") for row in dispatch),
            "legacy native CryptographicOperations dispatch detected")

    roots = Counter()
    nested = Counter()
    services = Counter()
    stack = []
    for entry, source, caller, label, member, destination, token, symbol, event in events:
        if source == app.sha and destination != CRYPTO_SHA:
            continue
        if source not in (app.sha, CRYPTO_SHA, CORE):
            continue
        if source == CORE and not stack:
            continue
        require(destination in (CRYPTO_SHA, CORE), f"unexpected destination {destination} for {symbol}")
        target_img = crypto if destination == CRYPTO_SHA else core
        method = target_img.method(token)
        require(symbol == method.full_name and event in ("enter", "return", "unwind", "service"),
                f"mismatch {symbol} vs {method.full_name} ({event})")
        key = (entry, source, caller, label, member, destination, token)
        if source == app.sha:
            require(destination == CRYPTO_SHA and token in CRYPTO_ROOTS and symbol == CRYPTO_ROOTS[token],
                    f"unexpected crypto root {token} {symbol}")
            roots[token, event] += 1
        else:
            if event in ("enter", "service"):
                require(stack and stack[-1][-1] == caller, f"incorrect managed parent for {symbol}: caller={caller} stack={stack[-1] if stack else None}")
            if event == "service":
                services[destination, token] += 1
            else:
                nested[destination, token, event] += 1
        if event == "enter":
            require(method.ordinary_il(), f"non-IL target entered: {symbol}")
            stack.append(key)
        elif event != "service":
            require(stack and stack.pop() == key, f"mismatched managed exit {key}")
    require(not stack, f"unterminated managed stack: {stack}")

    # Every root must be entered and balanced (enter == return + unwind)
    for tok, name in CRYPTO_ROOTS.items():
        en = roots[tok, "enter"]
        ret = roots[tok, "return"]
        unw = roots[tok, "unwind"]
        require(en > 0 and en == ret + unw, f"root balance {name}: enter={en} return={ret} unwind={unw}")
    # GetInt32(int) and GetInt32(int,int) both unwind on GetInt32ExceptionsAndRecovery (5 rows each)
    require(roots["06000BD5", "unwind"] == 5, f"expected 5 GetInt32(int) unwinds, got {roots['06000BD5', 'unwind']}")
    require(roots["06000BD4", "unwind"] == 5, f"expected 5 GetInt32(int,int) unwinds, got {roots['06000BD4', 'unwind']}")

    # Every expected Crypto & CoreLib nested IL method must have executed with balanced exits
    for tok, name in CRYPTO_NESTED.items():
        en = nested[CRYPTO_SHA, tok, "enter"]
        ret = nested[CRYPTO_SHA, tok, "return"]
        unw = nested[CRYPTO_SHA, tok, "unwind"]
        require(en > 0 and en == ret + unw, f"crypto nested {name}: en={en} ret={ret} unw={unw}")
    for tok, name in CORE_NESTED.items():
        en = nested[CORE, tok, "enter"]
        ret = nested[CORE, tok, "return"]
        unw = nested[CORE, tok, "unwind"]
        require(en > 0 and en == ret + unw, f"core nested {name}: en={en} ret={ret} unw={unw}")

    # Strict service checks: BCryptGenRandom + QCall Buffer_Clear + SR services MUST be service-only
    for (img_sha, tok), name in STRICT_SERVICES.items():
        svc = services[img_sha, tok]
        en = nested[img_sha, tok, "enter"]
        ret = nested[img_sha, tok, "return"]
        unw = nested[img_sha, tok, "unwind"]
        require(svc > 0 and en == 0 and ret == 0 and unw == 0,
                f"service boundary {name}: svc={svc} en={en} ret={ret} unw={unw}")
    # Also verify BCryptGenRandom metadata really is P/Invoke (impl=0x80, rva=0)
    bcrypt_m = crypto.method("06000055")
    require(bcrypt_m.impl == 0x80 and not bcrypt_m.rva, "BCryptGenRandom must be P/Invoke")
    return {
        "roots": sum(v for (_, ev), v in roots.items() if ev == "enter"),
        "crypto_nested": sum(v for (img, _, ev), v in nested.items() if img == CRYPTO_SHA and ev == "enter"),
        "core_nested": sum(v for (img, _, ev), v in nested.items() if img == CORE and ev == "enter"),
        "bcrypt_calls": services[CRYPTO_SHA, "06000055"],
        "qcall_zero_calls": services[CORE, "0600035E"],
        "total_events": len(events),
    }


def row_tsv(oracle, out, name, method):
    p = out / f"{name}.tsv"
    p.write_bytes(next(line for line in oracle.read_bytes().splitlines(True)
                       if line.startswith(f"Entry\t{method}\t".encode())))
    return p


def check_controls(hosts, out, caller, oracle, images, crypto, core):
    rt, core_path, crypto_path = images
    fill_tsv = row_tsv(oracle, out, "only_fill", "FillBytes")
    fixed_tsv = row_tsv(oracle, out, "only_fixed", "FixedTimeBasic")
    zero_tsv = row_tsv(oracle, out, "only_zero", "ZeroSlices")
    exc_tsv = row_tsv(oracle, out, "only_exc", "GetInt32ExceptionsAndRecovery")

    # 1. Missing System.Security.Cryptography.dll refuses RandomNumberGenerator.Fill (status=5, 0 events)
    rc, stdout, stderr, files = invoke(hosts, out, caller, [rt, core_path], "no_crypto", fill_tsv)
    require(rc == 1 and b"PASS " not in stdout and stderr.count(b"status=5") == 5 and
            all(p.stat().st_size == 0 for p in files), "no_crypto refusal failed")

    # 2. Missing CoreLib with Crypto loaded refuses ALL methods (even FixedTimeBasic & ZeroSlices — NO legacy downgrade!)
    rc, stdout, stderr, files = invoke(hosts, out, caller, [rt, crypto_path], "no_core", oracle)
    require(rc == 1 and b"PASS " not in stdout and stderr.count(b"status=5") == 40 and
            b"crypto requires System.Private.CoreLib" in stderr and
            all(p.stat().st_size == 0 for p in files), "no_core refusal failed")

    # 3. Missing System.Runtime with Crypto + CoreLib loaded refuses ALL methods (status=5, 0 events)
    rc, stdout, stderr, files = invoke(hosts, out, caller, [core_path, crypto_path], "no_runtime", oracle)
    require(rc == 1 and b"PASS " not in stdout and stderr.count(b"status=5") == 40 and
            b"crypto requires System.Runtime" in stderr and
            all(p.stat().st_size == 0 for p in files), "no_runtime refusal failed")

    # 4. Live-IL mutation control: flip ldc.i4.0 (0x16) -> ldc.i4.1 (0x17) at IL_003F of FixedTimeEquals (060007D9)
    fte_hex = crypto.method("060007D9").code.hex()
    require(crypto.method("060007D9").code[0x3F] == 0x16, "unexpected FixedTimeEquals IL_003F byte")
    mut_fte = patch(out, "mut_fte_live", crypto_path, fte_hex, 0x3F, 0x17)
    rc, stdout, stderr, files = invoke(hosts, out, caller, [rt, core_path, mut_fte], "mut_fte_live", fixed_tsv)
    require(rc == 1 and b"PASS " not in stdout and stderr.count(b"actual=-1") == 5 and
            b"status=0" in stderr and files[1].stat().st_size > 0,
            f"live-IL FixedTimeEquals mutation failed: stderr={stderr!r}")

    # 5. Tampered P/Invoke DLL name: BCrypt.dll -> XCrypt.dll in System.Security.Cryptography.dll
    raw_crypto = crypto_path.read_bytes()
    needle = b"\x00BCrypt.dll\x00"
    require(raw_crypto.count(needle) >= 1, "BCrypt.dll metadata string not found")
    bad_dll = out / "tamper_bcrypt_dll.dll"
    bad_dll.write_bytes(raw_crypto.replace(needle, b"\x00XCrypt.dll\x00"))
    rc, stdout, stderr, files = invoke(hosts, out, caller, [rt, core_path, bad_dll], "tamper_bcrypt_dll", fill_tsv)
    require(rc == 1 and b"PASS " not in stdout and stderr.count(b"status=5") == 5 and
            b"invalid crypto P/Invoke ImplMap" in stderr and
            all(p.stat().st_size == 0 for p in files), "tampered BCrypt.dll refusal failed")

    # 6. Real OS BCryptGenRandom flag mutation: ldc.i4.2 (0x18) -> ldc.i4.7 (0x1D) at IL_0007 of GetBytes (06000BEB)
    # Windows BCryptGenRandom rejects invalid dwFlags=7 with STATUS_INVALID_PARAMETER, proving real OS call + CreateCryptographicException throw!
    gb_hex = crypto.method("06000BEB").code.hex()
    require(crypto.method("06000BEB").code[7] == 0x18, "unexpected GetBytes IL_0007 byte")
    mut_flag = patch(out, "mut_bcrypt_flag", crypto_path, gb_hex, 7, 0x1D)
    rc, stdout, stderr, files = invoke(hosts, out, caller, [rt, core_path, mut_flag], "mut_bcrypt_flag", fill_tsv)
    require(rc == 1 and b"PASS " not in stdout and stderr.count(b"status=6") == 5 and
            b"System.Security.Cryptography.CryptographicException" in stderr,
            f"real OS BCrypt invalid-flag CryptographicException check failed: stderr={stderr!r}")

    # 7. Tampered CoreLib SpanHelpers::ClearWithoutReferences (corrupt Buffer::ZeroMemoryInternal token byte)
    cwr_hex = core.method("06001EAC").code.hex()
    mut_cwr = patch(out, "mut_clear", core_path, cwr_hex, 0x168, 0xFF)
    rc, stdout, stderr, files = invoke(hosts, out, caller, [rt, mut_cwr, crypto_path], "mut_clear", zero_tsv)
    require(rc == 1 and b"PASS " not in stdout and stderr.count(b"status=5") == 5 and
            all(p.stat().st_size == 0 for p in files), "tampered ClearWithoutReferences refusal failed")

    # 8. Tampered CoreLib ThrowIfNegativeOrZero (corrupt constrained TypeSpec byte)
    tinz_hex = core.method("06000CB2").code.hex()
    mut_tinz = patch(out, "mut_tinz", core_path, tinz_hex, 3, 0xFF)
    rc, stdout, stderr, files = invoke(hosts, out, caller, [rt, mut_tinz, crypto_path], "mut_tinz", exc_tsv)
    require(rc == 1 and b"PASS " not in stdout and stderr.count(b"status=5") == 5 and
            all(p.stat().st_size == 0 for p in files), "tampered ThrowIfNegativeOrZero refusal failed")

    # 9. Restored original images still pass all 40 rows cleanly
    rc, stdout, stderr, _ = invoke(hosts, out, caller, images, "restored", oracle)
    require(rc == 0 and not stderr and b"methods=8 rows=40 exceptions=0" in stdout, "restored run failed")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("CryptoProbe.cs.in"))
    options = parser.parse_args()
    hosts, out = options.hosts.resolve(), options.out.resolve()
    out.mkdir(parents=True)
    dotnet = Path(shutil.which("dotnet")).resolve()
    runtime = dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH
    check_files(runtime, {**IMAGES, "System.Security.Cryptography.dll": CRYPTO_SHA})
    images = [
        runtime / "System.Runtime.dll",
        runtime / "System.Private.CoreLib.dll",
        runtime / "System.Security.Cryptography.dll",
    ]
    caller, oracle = prepare(dotnet, options.source, out)
    rc, stdout, stderr, files = invoke(hosts, out, caller, images, "linked", oracle)
    require(rc == 0 and not stderr and b"methods=8 rows=40 exceptions=0" in stdout,
            f"crypto differential failed: rc={rc} stdout={stdout!r} stderr={stderr!r}")
    app = Image(caller, digest(caller))
    crypto = Image(images[2], CRYPTO_SHA)
    core = Image(images[1], CORE)
    try:
        stats = check_trace(app, crypto, core, files)
        check_controls(hosts, out, caller, oracle, images, crypto, core)
    finally:
        app.close()
        crypto.close()
        core.close()
    print(
        f"Crypto IL OK, both hosts, 8 methods / 40 rows, "
        f"roots={stats['roots']} crypto_nested={stats['crypto_nested']} core_nested={stats['core_nested']} "
        f"bcrypt_svc={stats['bcrypt_calls']} qcall_zero_svc={stats['qcall_zero_calls']} "
        f"events={stats['total_events']}, 8 negative/tamper controls + restored PASS"
    )


if __name__ == "__main__":
    main()
