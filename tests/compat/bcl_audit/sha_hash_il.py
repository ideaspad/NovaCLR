"""Check SHA256/SHA512 HashData and TryHashData original .NET 10.0.14 IL execution.

python -B tests/compat/bcl_audit/sha_hash_il.py --hosts HOSTS --out NEW

Verifies:
1. Fresh Roslyn C# 14 compilation + .NET 10.0.14 oracle ground truth (10 methods / 50 rows).
2. Dual-host parity (priority_plain == bcl_audit_host byte-identical) in both forward and
   reverse dependency load order.
3. Managed IL audit trace balance (enter == return + unwind), pinned assembly SHA-256 digests,
   genuine System.Security.Cryptography.dll IL symbols, and authentic CNG bcrypt.dll + CoreLib
   service boundaries.
4. Comprehensive refusal, live-IL mutation (including forcing the non-pseudo-handle CNG
   OpenAlgorithmProvider/GetProperty/CreateHash/HashData/FinishHash/DestroyHash fallback IL
   path AND deterministic digest-length threshold mutation), and bind-time tamper controls
   (invalid opcode 0x01 in primary path, invalid opcode 0x01 in cold fallback path, forged
   PublicKeyToken, corrupted ImplMap entry) across BOTH hosts.
"""
import argparse
from collections import Counter
from hashlib import sha256
import json
from pathlib import Path
import shutil
import struct
import subprocess
import sys

PATCH = "10.0.14"
SDK = "10.0.403"

PINNED = {
    "System.Private.CoreLib.dll": "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28",
    "System.Runtime.dll": "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445",
    "System.Security.Cryptography.dll": "b043b1ed136164fd69606a9e7f26f1fc05d0c7cb888c0c00e3b58544623cc7e5",
}

EXPECTED_PRIMARY_ENTER = {
    "06000D22::System.Security.Cryptography.SHA256::HashData",
    "06000D23::System.Security.Cryptography.SHA256::HashData",
    "06000D24::System.Security.Cryptography.SHA256::HashData",
    "06000D25::System.Security.Cryptography.SHA256::TryHashData",
    "06000D62::System.Security.Cryptography.SHA512::HashData",
    "06000D63::System.Security.Cryptography.SHA512::HashData",
    "06000D64::System.Security.Cryptography.SHA512::HashData",
    "06000D65::System.Security.Cryptography.SHA512::TryHashData",
    "060011FB::System.Security.Cryptography.HashProviderDispenser+OneShotHashProvider::HashData",
    "060011FC::System.Security.Cryptography.HashProviderDispenser+OneShotHashProvider::HashDataUsingPseudoHandle",
    "06000035::Interop+BCrypt::get_PseudoHandlesSupported",
    "06000078::Interop+BCrypt::.cctor",
    "060001E2::Internal.Cryptography.Helpers::GetNonNullPinnableReference",
    "06000228::System.SR::get_Argument_DestinationTooShort",
    "06000219::System.SR::GetResourceString",
    "06000218::System.SR::UsingResourceKeys",
    "0600021C::System.SR::get_ResourceManager",
    "06000319::System.SR::.cctor",
    "06000217::System.SR::GetUsingResourceKeysSwitchValue",
}

EXPECTED_PRIMARY_SERVICES = {
    "0600005C::Interop+BCrypt::BCryptHash",
    "06000606::System.GC::AllocateUninitializedArray",
    "06000C99::System.ArgumentNullException::ThrowIfNull",
    "06001C1F::System.OperatingSystem::IsWindowsVersionAtLeast",
    "06000C0E::System.AppContext::TryGetSwitch",
    "06002C7D::System.Resources.ResourceManager::GetString",
}

EXPECTED_FALLBACK_ENTER = {
    "06000093::Interop+BCrypt+BCryptAlgorithmCache::GetCachedBCryptAlgorithmHandle",
    "06000095::Interop+BCrypt+BCryptAlgorithmCache::.cctor",
    "06000064::Interop+BCrypt::BCryptOpenAlgorithmProvider",
    "06000063::Interop+BCrypt::BCryptOpenAlgorithmProvider",
    "0600005B::Interop+BCrypt::BCryptGetDWordProperty",
    "0600005A::Interop+BCrypt::BCryptGetProperty",
    "060011FD::System.Security.Cryptography.HashProviderDispenser+OneShotHashProvider::HashUpdateAndFinish",
    "06000037::Interop+BCrypt::BCryptCreateHash",
    "0600005D::Interop+BCrypt::BCryptHashData",
    "06000053::Interop+BCrypt::BCryptFinishHash",
}

EXPECTED_FALLBACK_SERVICES = {
    "0600008F::Interop+BCrypt::<BCryptOpenAlgorithmProvider>g____PInvoke|60_0",
    "0600008A::Interop+BCrypt::<BCryptGetProperty>g____PInvoke|50_0",
    "06000079::Interop+BCrypt::<BCryptCreateHash>g____PInvoke|10_0",
    "0600008B::Interop+BCrypt::<BCryptHashData>g____PInvoke|53_0",
    "06000085::Interop+BCrypt::<BCryptFinishHash>g____PInvoke|42_0",
}


def require(cond, msg):
    if not cond:
        raise AssertionError(msg)


def digest(path: Path) -> str:
    return sha256(path.read_bytes()).hexdigest()


def find_dotnet() -> Path:
    exe = shutil.which("dotnet")
    require(exe is not None, "dotnet executable not found on PATH")
    return Path(exe).resolve()


def parse_pe_il_offsets(data: bytes):
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    nsec = struct.unpack_from("<H", data, pe + 6)[0]
    opt = struct.unpack_from("<H", data, pe + 20)[0]
    magic = struct.unpack_from("<H", data, pe + 24)[0]
    dd = pe + 24 + (112 if magic == 0x20B else 96)
    cli_rva = struct.unpack_from("<I", data, dd + 14 * 8)[0]
    secs = []
    soff = pe + 24 + opt
    for i in range(nsec):
        vsize, vaddr, rsize, rptr = struct.unpack_from("<IIII", data, soff + i * 40 + 8)
        secs.append((vaddr, max(vsize, rsize), rptr))

    def r2o(rva):
        for va, vs, rp in secs:
            if va <= rva < va + vs:
                return rp + (rva - va)
        raise ValueError(f"unmapped RVA 0x{rva:x}")

    cli = r2o(cli_rva)
    md = r2o(struct.unpack_from("<I", data, cli + 8)[0])
    vlen = struct.unpack_from("<I", data, md + 12)[0]
    p = md + 16 + ((vlen + 3) & ~3) + 2
    nstr = struct.unpack_from("<H", data, p)[0]
    p += 2
    streams = {}
    for _ in range(nstr):
        so, ss = struct.unpack_from("<II", data, p)
        p += 8
        e = data.index(b"\0", p)
        name = data[p:e].decode("ascii")
        p = (e + 4) & ~3
        streams[name] = (md + so, ss)

    so, _ = streams["#Strings"]
    bo, _ = streams["#Blob"]
    to, _ = streams["#~"]
    hs = data[to + 6]
    valid = struct.unpack_from("<Q", data, to + 8)[0]
    rows = [0] * 64
    q = to + 24
    for t in range(64):
        if valid & (1 << t):
            rows[t] = struct.unpack_from("<I", data, q)[0]
            q += 4
    ssz = 4 if hs & 1 else 2
    gsz = 4 if hs & 2 else 2
    bsz = 4 if hs & 4 else 2

    def idx(t):
        return 4 if rows[t] >= 65536 else 2

    def cidx(ts, bits):
        return 4 if max(rows[t] for t in ts) >= (1 << (16 - bits)) else 2

    rsz = {
        0: 2 + ssz + gsz * 3,
        1: cidx([0, 26, 35, 1], 2) + ssz * 2,
        2: 4 + ssz * 2 + cidx([2, 1, 27], 2) + idx(4) + idx(6),
        4: 2 + ssz + bsz,
        6: 4 + 4 + ssz + bsz + idx(8),
        8: 4 + ssz,
        9: idx(2) + cidx([2, 1, 27], 2),
        10: cidx([2, 1, 26, 6, 27], 3) + ssz + bsz,
        11: 2 + cidx([4, 8, 23], 2) + bsz,
        12: cidx([6, 4, 1, 2, 8, 9, 10, 0, 14, 23, 20, 17, 26, 27, 32, 35, 38, 39, 40, 42, 44, 43], 5)
            + cidx([6, 10], 3) + bsz,
        13: cidx([4, 8], 1) + bsz,
        14: 2 + cidx([2, 6, 32], 2) + bsz,
        15: 6 + idx(2),
        16: 4 + idx(4),
        17: bsz,
        18: idx(2) + idx(20),
        20: 2 + ssz + cidx([2, 1, 27], 2),
        21: idx(2) + idx(23),
        23: 2 + ssz + bsz,
        24: 2 + idx(6) + cidx([20, 23], 1),
        25: idx(2) + cidx([6, 10], 1) * 2,
        26: ssz,
        27: bsz,
        28: 2 + cidx([4, 6], 1) + ssz + idx(26),
        29: 4 + idx(4),
        32: 16 + bsz + ssz * 2,
        35: 12 + bsz + ssz * 2 + bsz,
        38: 4 + ssz + bsz,
        39: 8 + ssz * 2 + cidx([38, 35, 39], 2),
        40: 8 + ssz + cidx([38, 35], 2),
        41: idx(2) * 2,
        42: 4 + cidx([2, 6], 1) + ssz,
        43: cidx([6, 10], 1) + bsz,
        44: idx(42) + cidx([2, 1, 27], 2),
    }
    toff = {}
    for t in range(64):
        if rows[t]:
            toff[t] = q
            q += rows[t] * rsz[t]

    def ri(off, sz):
        return struct.unpack_from("<I" if sz == 4 else "<H", data, off)[0]

    def method_il_start(rid: int):
        o = toff[6] + (rid - 1) * rsz[6]
        rva = struct.unpack_from("<I", data, o)[0]
        require(rva != 0, f"method 0x06{rid:06X} has no IL")
        io = r2o(rva)
        b0 = data[io]
        if (b0 & 3) == 2:
            return io + 1, b0 >> 2
        hdr = (struct.unpack_from("<H", data, io)[0] >> 12) * 4
        csz = struct.unpack_from("<I", data, io + 4)[0]
        return io + hdr, csz

    # Assembly public key blob offset for identity tamper
    asm_o = toff[32]
    pk_idx = ri(asm_o + 16, bsz)
    pk_off = bo + pk_idx + 1  # skip 1-byte or 2-byte length
    if data[bo + pk_idx] >= 0x80:
        pk_off = bo + pk_idx + 2

    # ImplMap row for BCryptHash (method 0x0600005C)
    impl_import_str_off = None
    mf_sz = cidx([4, 6], 1)
    for r in range(1, rows[28] + 1):
        o = toff[28] + (r - 1) * rsz[28]
        mf = ri(o + 2, mf_sz)
        if mf == ((0x005C << 1) | 1):
            s_idx = ri(o + 2 + mf_sz, ssz)
            impl_import_str_off = so + s_idx
            break

    return method_il_start, pk_off, impl_import_str_off


def run_host(host: Path, deps, app: Path, cases: Path, audit_files=None):
    cmd = [str(host)]
    for d in deps:
        cmd += ["--load", str(d)]
    cmd += [str(app), str(cases)]
    if audit_files is not None:
        cmd += [str(audit_files[0]), str(audit_files[1])]
    return subprocess.run(cmd, capture_output=True, text=True, timeout=180)


def check_audit_trace(managed_path: Path, expected_enters, expected_services,
                      expected_crypto_sha: str, forbid_services=()):
    lines = managed_path.read_text(encoding="utf-8").splitlines()
    require(len(lines) > 0, "empty managed audit trace")
    events = Counter()
    enter_syms = Counter()
    service_syms = Counter()
    crypto_targets = 0
    for line in lines:
        cols = line.split("\t")
        require(len(cols) == 9, f"malformed audit row: {line}")
        _entry, _src, _caller, _il, _op, dst, tok, sym, ev = cols
        events[ev] += 1
        key = f"{tok}::{sym}"
        if ev == "enter":
            enter_syms[key] += 1
        elif ev == "service":
            service_syms[key] += 1
        if dst == expected_crypto_sha:
            crypto_targets += 1
    require(events["enter"] == events["return"] + events["unwind"],
            f"unbalanced events: {dict(events)}")
    require(crypto_targets > 0, f"no events targeted crypto sha {expected_crypto_sha}")
    missing_enter = sorted(expected_enters - set(enter_syms))
    require(not missing_enter, f"missing expected IL enter symbols: {missing_enter}")
    missing_svc = sorted(expected_services - set(service_syms))
    require(not missing_svc, f"missing expected service symbols: {missing_svc}")
    for bad in forbid_services:
        require(bad not in service_syms, f"forbidden service symbol executed: {bad}")
    return len(lines), dict(events), enter_syms, service_syms


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--hosts", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--cases", type=Path, default=None)
    args = ap.parse_args()

    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    here = Path(__file__).resolve().parent
    cases_cs = args.cases or (here.parent / "coverage/cases/ShaHashCases.cs")
    probe_in = here / "ShaHashProbe.cs.in"
    require(cases_cs.is_file() and probe_in.is_file(), f"missing sources: {cases_cs}, {probe_in}")

    dotnet = find_dotnet()
    fx = dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH
    deps = {name: fx / name for name in PINNED}
    for name, expected in PINNED.items():
        actual = digest(deps[name])
        require(actual == expected, f"{name} digest mismatch: {actual} != {expected}")

    # Compile ShaHashProbe.dll with Roslyn C# 14 against exact .NET 10.0.14 ref pack
    compiler = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / PATCH / "ref/net10.0"
    app = out / "ShaHashProbe.dll"
    cfg = {
        "runtimeOptions": {
            "tfm": "net10.0",
            "rollForward": "Disable",
            "framework": {"name": "Microsoft.NETCore.App", "version": PATCH},
        }
    }
    app.with_suffix(".runtimeconfig.json").write_text(json.dumps(cfg), encoding="ascii")
    shutil.copyfile(cases_cs, out / "ShaHashCases.cs")
    shutil.copyfile(probe_in, out / "ShaHashProbe.cs")
    subprocess.run(
        [
            str(dotnet), str(compiler), "-nologo", "-nostdlib+", "-langversion:14", "-noconfig",
            "-optimize+", "-warnaserror+", "-deterministic+", "-nullable:enable",
            "-out:" + app.name,
            *["-r:" + str(ref) for ref in sorted(refs.glob("*.dll"))],
            "ShaHashCases.cs", "ShaHashProbe.cs",
        ],
        cwd=out, check=True, timeout=150,
    )
    oracle_path = out / "oracle.tsv"
    oracle_run = subprocess.run([str(dotnet), str(app)], cwd=out, capture_output=True, text=True, check=True)
    oracle_path.write_text(oracle_run.stdout, encoding="ascii")
    rows = [r.split("\t") for r in oracle_run.stdout.splitlines()]
    require(len(rows) == 10 and all(len(r) == 7 for r in rows), f"unexpected oracle rows: {len(rows)}")
    print(f"PASS oracle (.NET {PATCH} / SDK {SDK}): 10 methods / 50 rows")

    plain = args.hosts / "priority_plain.exe"
    audit = args.hosts / "bcl_audit_host.exe"
    require(plain.is_file() and audit.is_file(), f"missing hosts in {args.hosts}")

    fwd_deps = [deps["System.Private.CoreLib.dll"], deps["System.Runtime.dll"], deps["System.Security.Cryptography.dll"]]
    rev_deps = list(reversed(fwd_deps))

    # 1. Dual-host forward + reverse load order parity + audit balance
    for tag, dlist in [("forward", fwd_deps), ("reverse", rev_deps)]:
        rp = run_host(plain, dlist, app, oracle_path)
        ra = run_host(audit, dlist, app, oracle_path, (out / f"dispatch_{tag}.tsv", out / f"managed_{tag}.tsv"))
        require(rp.returncode == 0, f"plain {tag} failed:\n{rp.stdout}\n{rp.stderr}")
        require(ra.returncode == 0, f"audit {tag} failed:\n{ra.stdout}\n{ra.stderr}")
        require(rp.stdout == ra.stdout, f"dual-host stdout mismatch ({tag})")
        total, evs, _, svcs = check_audit_trace(
            out / f"managed_{tag}.tsv",
            EXPECTED_PRIMARY_ENTER,
            EXPECTED_PRIMARY_SERVICES,
            PINNED["System.Security.Cryptography.dll"],
        )
        print(f"PASS dual-host ({tag}): 10/10 methods 50/50 rows, audit lines={total}, events={evs}, "
              f"BCryptHash={svcs['0600005C::Interop+BCrypt::BCryptHash']}")

    # 2. Refusal controls (missing deps) — BOTH hosts must refuse pre-execution with status=5 and 0 events
    refusal_matrix = [
        ("bare_no_deps", []),
        ("missing_crypto", [deps["System.Private.CoreLib.dll"], deps["System.Runtime.dll"]]),
        ("missing_corelib", [deps["System.Runtime.dll"], deps["System.Security.Cryptography.dll"]]),
        ("missing_runtime", [deps["System.Private.CoreLib.dll"], deps["System.Security.Cryptography.dll"]]),
    ]
    for tag, dlist in refusal_matrix:
        for hname, hpath in [("plain", plain), ("audit", audit)]:
            af = (out / f"dispatch_{tag}.tsv", out / f"managed_{tag}.tsv") if hname == "audit" else None
            r = run_host(hpath, dlist, app, oracle_path, af)
            require(r.returncode != 0, f"{tag} ({hname}) unexpectedly passed")
            require("status=5" in r.stderr, f"{tag} ({hname}) expected status=5:\n{r.stderr[:400]}")
            if af is not None:
                mlines = af[1].read_text(encoding="utf-8").splitlines() if af[1].exists() else []
                sha_ev = [l for l in mlines if "SHA256" in l or "SHA512" in l or "BCrypt" in l]
                require(len(sha_ev) == 0, f"{tag} emitted {len(sha_ev)} SHA/BCrypt audit events before refusal!")
        print(f"PASS refusal ({tag}): dual-host status=5, 0 SHA/BCrypt events")

    # Prepare mutated / tampered System.Security.Cryptography.dll images
    orig_bytes = deps["System.Security.Cryptography.dll"].read_bytes()
    il_start, pk_off, impl_off = parse_pe_il_offsets(orig_bytes)

    # 3. Live-IL Mutation #1: Flip Interop+BCrypt::.cctor (0x06000078) ldc.i4.s 10 -> 99
    # Forces PseudoHandlesSupported = false, executing the full genuine CNG fallback IL path!
    cctor_off, _ = il_start(0x0078)
    require(orig_bytes[cctor_off] == 0x1F and orig_bytes[cctor_off + 1] == 0x0A,
            f"unexpected BCrypt..cctor bytes: {orig_bytes[cctor_off:cctor_off+4].hex()}")
    fb_bytes = bytearray(orig_bytes)
    fb_bytes[cctor_off + 1] = 0x63  # Windows 99 -> IsWindowsVersionAtLeast returns false!
    fb_dll = out / "Crypto_FallbackPath.dll"
    fb_dll.write_bytes(bytes(fb_bytes))
    fb_sha = digest(fb_dll)
    fb_deps = [deps["System.Private.CoreLib.dll"], deps["System.Runtime.dll"], fb_dll]
    rp = run_host(plain, fb_deps, app, oracle_path)
    ra = run_host(audit, fb_deps, app, oracle_path, (out / "dispatch_fallback.tsv", out / "managed_fallback.tsv"))
    require(rp.returncode == 0 and ra.returncode == 0 and rp.stdout == ra.stdout,
            f"fallback live-IL mutation failed:\n{rp.stderr}\n{ra.stderr}")
    fb_total, fb_evs, _, fb_svcs = check_audit_trace(
        out / "managed_fallback.tsv",
        EXPECTED_FALLBACK_ENTER,
        EXPECTED_FALLBACK_SERVICES,
        fb_sha,
        forbid_services=("0600005C::Interop+BCrypt::BCryptHash",),
    )
    print(f"PASS live-IL mutation #1 (non-pseudo-handle CNG fallback path): 10/10 methods 50/50 rows, "
          f"audit lines={fb_total}, events={fb_evs}, BCryptHash=0, "
          f"OpenAlg={fb_svcs['0600008F::Interop+BCrypt::<BCryptOpenAlgorithmProvider>g____PInvoke|60_0']}, "
          f"CreateHash={fb_svcs['06000079::Interop+BCrypt::<BCryptCreateHash>g____PInvoke|10_0']}, "
          f"HashData={fb_svcs['0600008B::Interop+BCrypt::<BCryptHashData>g____PInvoke|53_0']}, "
          f"FinishHash={fb_svcs['06000085::Interop+BCrypt::<BCryptFinishHash>g____PInvoke|42_0']}")

    # 4. Live-IL Mutation #2: Mutate SHA256::TryHashData (0x06000D25) length check 32 -> 33
    # Deterministic observable behavior change proving live IL drives execution!
    try256_off, _ = il_start(0x0D25)
    require(orig_bytes[try256_off + 7] == 0x1F and orig_bytes[try256_off + 8] == 32,
            f"unexpected SHA256::TryHashData bytes at +7: {orig_bytes[try256_off+7:try256_off+10].hex()}")
    mut_bytes = bytearray(orig_bytes)
    mut_bytes[try256_off + 8] = 33
    mut_dll = out / "Crypto_LiveMut33.dll"
    mut_dll.write_bytes(bytes(mut_bytes))
    mut_deps = [deps["System.Private.CoreLib.dll"], deps["System.Runtime.dll"], mut_dll]
    # Run just Sha256EmptyAndAbcArray (allocates 32 bytes -> now throws ArgumentException!)
    single_case = out / "single_256.tsv"
    single_case.write_text(oracle_run.stdout.splitlines()[0] + "\n", encoding="ascii")
    for hname, hpath in [("plain", plain), ("audit", audit)]:
        af = (out / "dispatch_mut33.tsv", out / "managed_mut33.tsv") if hname == "audit" else None
        r = run_host(hpath, mut_deps, app, single_case, af)
        require(r.returncode != 0 and "status=6" in r.stderr and "ArgumentException" in r.stderr,
                f"live-IL mutation #2 ({hname}) did not throw ArgumentException:\n{r.stderr[:500]}")
    print("PASS live-IL mutation #2 (SHA256::TryHashData 32->33): deterministic ArgumentException on BOTH hosts")

    # 5. Tamper controls (ALL pre-execution refusal status=5, 0 SHA/BCrypt events on BOTH hosts!)
    tampers = []
    # 5a. Invalid opcode 0x01 in primary path (OneShotHashProvider::HashDataUsingPseudoHandle 0x060011FC)
    p_off, _ = il_start(0x11FC)
    b = bytearray(orig_bytes)
    b[p_off] = 0x01
    tampers.append(("tamper_primary_op01", b))

    # 5b. Invalid opcode 0x01 in cold fallback path (OneShotHashProvider::HashUpdateAndFinish 0x060011FD)
    f_off, _ = il_start(0x11FD)
    b = bytearray(orig_bytes)
    b[f_off] = 0x01
    tampers.append(("tamper_fallback_op01", b))

    # 5c. Forged PublicKeyToken (flip 1 byte in Assembly PublicKey blob)
    b = bytearray(orig_bytes)
    b[pk_off] ^= 0x01
    tampers.append(("tamper_forged_pkt", b))

    # 5d. Corrupted ImplMap import name on BCryptHash (BCryptHash -> XCryptHash)
    require(impl_off is not None and orig_bytes[impl_off:impl_off + 10] == b"BCryptHash",
            "could not locate BCryptHash ImplMap string")
    b = bytearray(orig_bytes)
    b[impl_off] = ord("X")
    tampers.append(("tamper_implmap_name", b))

    for tag, tbytes in tampers:
        tdll = out / f"{tag}.dll"
        tdll.write_bytes(bytes(tbytes))
        tdeps = [deps["System.Private.CoreLib.dll"], deps["System.Runtime.dll"], tdll]
        for hname, hpath in [("plain", plain), ("audit", audit)]:
            af = (out / f"dispatch_{tag}.tsv", out / f"managed_{tag}.tsv") if hname == "audit" else None
            r = run_host(hpath, tdeps, app, single_case, af)
            require(r.returncode != 0 and "status=5" in r.stderr,
                    f"{tag} ({hname}) did not refuse with status=5:\n{r.stderr[:400]}")
            if af is not None:
                mlines = af[1].read_text(encoding="utf-8").splitlines() if af[1].exists() else []
                sha_ev = [l for l in mlines if "SHA256" in l or "SHA512" in l or "BCrypt" in l]
                require(len(sha_ev) == 0, f"{tag} emitted {len(sha_ev)} SHA/BCrypt audit events!")
        print(f"PASS tamper refusal ({tag}): dual-host pre-execution status=5, 0 SHA/BCrypt events")

    # 6. Restored clean images verification
    rp = run_host(plain, fwd_deps, app, oracle_path)
    ra = run_host(audit, fwd_deps, app, oracle_path, (out / "dispatch_restored.tsv", out / "managed_restored.tsv"))
    require(rp.returncode == 0 and ra.returncode == 0 and rp.stdout == ra.stdout,
            "restored verification failed")
    print("PASS restored original .NET 10.0.14 images: 10/10 methods 50/50 rows dual-host PASS")
    print("ALL SHA256/SHA512 IL AUDIT CHECKS PASSED")


if __name__ == "__main__":
    main()
