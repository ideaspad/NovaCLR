"""Differential, dual-load-order, dual-host, and adversarial verification for generic delegate variance and cross-assembly generic events."""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
SDK = "10.0.403"
RUNTIME = "10.0.14"
INPUTS = (0, 1, -1, -(1 << 31), (1 << 31) - 1)
ENTRIES = (
    "FuncCovariance",
    "ActionContravariance",
    "ConverterComparisonPredicate",
    "MethodGroupVariance",
    "InvariantAndValueTypeChecks",
    "MulticastVarianceAndMismatch",
    "CrossAssemblyInstanceEvents",
    "CrossAssemblyStaticEventsIsolation",
    "CrossAssemblyVariantEvents",
    "CrossCallStaticEventPublish",
    "CrossCallStaticEventConsume",
    "CrossCallStaticEventCleanup",
    "Recover",
)


def parse_pe_metadata(data: bytes):
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    nsec = struct.unpack_from("<H", data, pe + 6)[0]
    opt = struct.unpack_from("<H", data, pe + 20)[0]
    magic = struct.unpack_from("<H", data, pe + 24)[0]
    dd = pe + 24 + (112 if magic == 0x20B else 96)
    cli_rva = struct.unpack_from("<I", data, dd + 14 * 8)[0]
    secs = [struct.unpack_from("<8sIIIIIIHHI", data, pe + 24 + opt + i * 40) for i in range(nsec)]

    def r2o(rva):
        for s in secs:
            if s[2] <= rva < s[2] + max(s[1], s[3]):
                return rva - s[2] + s[4]
        raise ValueError(f"Unmapped RVA 0x{rva:x}")

    cli = r2o(cli_rva)
    md_rva = struct.unpack_from("<I", data, cli + 8)[0]
    md = r2o(md_rva)
    vlen = struct.unpack_from("<I", data, md + 12)[0]
    ns = struct.unpack_from("<H", data, md + 16 + ((vlen + 3) & ~3) + 2)[0]
    pos = md + 16 + ((vlen + 3) & ~3) + 4
    streams = {}
    for _ in range(ns):
        off, sz = struct.unpack_from("<II", data, pos)
        pos += 8
        end = data.index(0, pos)
        name = data[pos:end].decode("ascii")
        pos = (end + 4) & ~3
        streams[name] = (md + off, sz)

    t0, _ = streams["#~"]
    str0, _ = streams["#Strings"]
    heap = data[t0 + 6]
    str_sz = 4 if (heap & 1) else 2
    guid_sz = 4 if (heap & 2) else 2
    blob_sz = 4 if (heap & 4) else 2
    valid = struct.unpack_from("<Q", data, t0 + 8)[0]
    counts = {}
    p = t0 + 24
    for tid in range(64):
        if valid & (1 << tid):
            counts[tid] = struct.unpack_from("<I", data, p)[0]
            p += 4

    def idx_sz(tid):
        return 4 if counts.get(tid, 0) >= 65536 else 2

    def coded_sz(tids, bits):
        lim = 1 << (16 - bits)
        return 4 if max((counts.get(t, 0) for t in tids), default=0) >= lim else 2

    row_sizes = {
        0: 2 + str_sz + guid_sz * 3,
        1: coded_sz([0, 26, 35, 1], 2) + str_sz * 2,
        2: 4 + str_sz * 2 + coded_sz([2, 1, 27], 2) + idx_sz(4) + idx_sz(6),
        4: 2 + str_sz + blob_sz,
        6: 4 + 2 + 2 + str_sz + blob_sz + idx_sz(8),
        8: 2 + 2 + str_sz,
        9: idx_sz(2) + coded_sz([2, 1, 27], 2),
        10: coded_sz([2, 1, 26, 6, 27], 3) + str_sz + blob_sz,
        11: 2 + coded_sz([4, 8, 23], 2) + blob_sz,
        12: coded_sz([6, 4, 1, 2, 8, 9, 10, 0, 14, 23, 20, 17, 26, 27, 32, 35, 38, 39, 40, 42, 44, 43], 5)
            + coded_sz([6, 10], 3) + blob_sz,
        13: coded_sz([4, 8], 1) + blob_sz,
        14: 2 + coded_sz([2, 6, 32], 2) + blob_sz,
        15: 2 + 4 + idx_sz(2),
        16: 4 + idx_sz(4),
        17: blob_sz,
        18: idx_sz(2) + idx_sz(20),
        20: 2 + str_sz + coded_sz([2, 1, 27], 2),
        21: idx_sz(2) + idx_sz(23),
        23: 2 + str_sz + blob_sz,
        24: 2 + idx_sz(6) + coded_sz([20, 23], 1),
        25: idx_sz(2) + coded_sz([6, 10], 1) * 2,
        26: str_sz,
        27: blob_sz,
        28: 2 + coded_sz([4, 6], 1) + str_sz + idx_sz(26),
        29: 4 + idx_sz(4),
        32: 4 + 2 * 4 + 4 + blob_sz + str_sz * 2,
        35: 2 * 4 + 4 + blob_sz + str_sz * 2 + blob_sz,
        41: idx_sz(2) * 2,
        42: 2 + 2 + coded_sz([2, 6], 1) + str_sz,
        43: coded_sz([6, 10], 1) + blob_sz,
        44: idx_sz(42) + coded_sz([2, 1, 27], 2),
    }
    offsets = {}
    for tid in range(64):
        if tid in counts:
            offsets[tid] = p
            p += counts[tid] * row_sizes[tid]

    def read_str(idx):
        end = data.index(0, str0 + idx)
        return data[str0 + idx:end].decode("utf-8")

    def read_u(off, sz):
        return struct.unpack_from("<I" if sz == 4 else "<H", data, off)[0]

    methods = {}
    m_off = offsets[6]
    m_sz = row_sizes[6]
    for rid in range(1, counts[6] + 1):
        row = m_off + (rid - 1) * m_sz
        rva = struct.unpack_from("<I", data, row)[0]
        flags = struct.unpack_from("<H", data, row + 6)[0]
        name = read_str(read_u(row + 8, str_sz))
        il_off, il_len = (0, 0)
        if rva:
            hdr = r2o(rva)
            b0 = data[hdr]
            if (b0 & 3) == 2:
                il_off, il_len = hdr + 1, b0 >> 2
            elif (b0 & 3) == 3:
                hdr_sz = (data[hdr + 1] >> 4) * 4
                il_off = hdr + hdr_sz
                il_len = struct.unpack_from("<I", data, hdr + 4)[0]
        methods[name] = {
            "rid": rid,
            "token": 0x06000000 | rid,
            "row_off": row,
            "flags": flags,
            "il_off": il_off,
            "il_len": il_len,
        }

    fields = {}
    if 4 in counts:
        f_off = offsets[4]
        f_sz = row_sizes[4]
        for rid in range(1, counts[4] + 1):
            row = f_off + (rid - 1) * f_sz
            flags = struct.unpack_from("<H", data, row)[0]
            name = read_str(read_u(row + 2, str_sz))
            fields[name] = {"rid": rid, "row_off": row, "flags": flags}

    return methods, fields


def nop_castclass(dll_bytes: bytes, method_name: str) -> bytes:
    methods, _ = parse_pe_metadata(dll_bytes)
    m = methods[method_name]
    buf = bytearray(dll_bytes)
    il = buf[m["il_off"]:m["il_off"] + m["il_len"]]
    idx = il.find(b"\x74")
    if idx < 0 or idx + 5 > len(il) or il[idx + 4] != 0x1B:
        raise RuntimeError(f"Expected castclass TypeSpec (0x74 .. 0x1B) in {method_name}, IL={il.hex()}")
    for i in range(5):
        buf[m["il_off"] + idx + i] = 0x00
    return bytes(buf)


def tamper_method_group_ldftn(dll_bytes: bytes) -> bytes:
    methods, _ = parse_pe_metadata(dll_bytes)
    m = methods["BadMethodGroup"]
    dog_tok = struct.pack("<I", methods["MakeDog"]["token"])
    animal_tok = struct.pack("<I", methods["MakeAnimal"]["token"])
    buf = bytearray(dll_bytes)
    il = buf[m["il_off"]:m["il_off"] + m["il_len"]]
    needle = b"\xfe\x06" + dog_tok
    idx = il.find(needle)
    if idx < 0:
        raise RuntimeError(f"Missing ldftn MakeDog in BadMethodGroup, IL={il.hex()}")
    buf[m["il_off"] + idx + 2:m["il_off"] + idx + 6] = animal_tok
    return bytes(buf)


def set_field_initonly(dll_bytes: bytes, field_name: str) -> bytes:
    _, fields = parse_pe_metadata(dll_bytes)
    f = fields[field_name]
    buf = bytearray(dll_bytes)
    struct.pack_into("<H", buf, f["row_off"], f["flags"] | 0x0020)
    return bytes(buf)


def set_method_private(dll_bytes: bytes, method_name: str) -> bytes:
    methods, _ = parse_pe_metadata(dll_bytes)
    m = methods[method_name]
    buf = bytearray(dll_bytes)
    struct.pack_into("<H", buf, m["row_off"] + 6, (m["flags"] & ~0x0007) | 0x0001)
    return bytes(buf)


def run_cmd(work: Path, label: str, cmd, env, expect_rc=0):
    proc = subprocess.run([str(c) for c in cmd], cwd=work, env=env, capture_output=True, text=True, timeout=180)
    (work / f"{label}.out").write_text(proc.stdout, encoding="utf-8")
    (work / f"{label}.err").write_text(proc.stderr, encoding="utf-8")
    if expect_rc is not None and proc.returncode != expect_rc:
        raise RuntimeError(
            f"{label} returned {proc.returncode} (expected {expect_rc})\nSTDOUT:\n{proc.stdout}\nSTDERR:\n{proc.stderr}"
        )
    return proc


def check_refusal_and_recovery(work: Path, hosts: dict, label: str, loads: list, entry_dll: Path,
                               bad_owner: str, bad_method: str, expect_statuses: set, env: dict):
    recover_vals = "\t".join(str(((x ^ 0x4E4E) + (1 << 31)) % (1 << 32) - (1 << 31)) for x in INPUTS)
    tsv = work / f"{label}.tsv"
    tsv.write_text(
        f"{bad_owner}\t{bad_method}\t0\t0\t0\t0\t0\n"
        f"{bad_owner}\tRecover\t{recover_vals}\n",
        encoding="ascii",
    )
    for mode, exe in hosts.items():
        if mode == "trace":
            continue
        cmd = [exe]
        for dep in loads:
            cmd.extend(["--load", dep])
        cmd.extend([entry_dll, tsv])
        if mode == "audit":
            cmd.extend([work / f"{label}-{mode}-trace.tsv", work / f"{label}-{mode}-managed.tsv"])
        proc = run_cmd(work, f"neg-{label}-{mode}", cmd, env, expect_rc=1)
        out_lines = proc.stdout.splitlines()
        err_lines = proc.stderr.splitlines()
        pass_recover = f"PASS {bad_owner}::Recover {len(INPUTS)}"
        if pass_recover not in out_lines:
            raise RuntimeError(f"[{label}/{mode}] Same-context recovery FAILED:\nOUT:{proc.stdout}\nERR:{proc.stderr}")
        if any(f"PASS {bad_owner}::{bad_method}" in l for l in out_lines):
            raise RuntimeError(f"[{label}/{mode}] Bad method unexpectedly PASSED:\n{proc.stdout}")
        statuses = set()
        for line in err_lines:
            if f"{bad_owner}::{bad_method}" in line and "status=" in line:
                statuses.add(int(line.split("status=")[1].split()[0]))
        if not statuses or not statuses.issubset(expect_statuses):
            raise RuntimeError(
                f"[{label}/{mode}] Unexpected refusal statuses {statuses} (expected subset of {expect_statuses})\n"
                f"STDERR:\n{proc.stderr}"
            )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--native", type=Path)
    parser.add_argument("--audit", type=Path)
    parser.add_argument("--baseline", type=Path, help="Optional frozenNY20 priority_plain.exe for baseline comparison")
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()

    hosts = {"plain": args.plain.resolve(strict=True)}
    if args.native:
        hosts["trace"] = args.native.resolve(strict=True)
    if args.audit:
        hosts["audit"] = args.audit.resolve(strict=True)

    if args.output:
        work = args.output.resolve()
        work.mkdir(parents=True, exist_ok=True)
        temp_ctx = None
    else:
        temp_ctx = tempfile.TemporaryDirectory(prefix="delegate-variance-")
        work = Path(temp_ctx.name)

    try:
        dotnet = Path(shutil.which("dotnet")).resolve(strict=True)
        compiler = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
        ref = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / RUNTIME / "ref/net10.0"
        fx = dotnet.parent / "shared/Microsoft.NETCore.App" / RUNTIME
        env = dict(
            os.environ,
            DOTNET_CLI_TELEMETRY_OPTOUT="1",
            DOTNET_NOLOGO="1",
            TMP=str(work),
            TEMP=str(work),
            DOTNET_CLI_HOME=str(work / ".dotnet"),
            NUGET_PACKAGES=str(work / ".nuget"),
        )

        def build(name: str, src: str, target: str, *refs: str):
            cmd = [
                dotnet, compiler, "/nostdlib+", "/nologo", "/optimize+", "/deterministic+",
                "/langversion:14",
                f"/reference:{ref}/System.Runtime.dll",
                f"/reference:{ref}/System.Console.dll",
                f"/reference:{ref}/System.Threading.dll",
                *(f"/reference:{work / (r + '.dll')}" for r in refs),
                f"/target:{target}",
                f"/out:{work / (name + '.dll')}",
                HERE / src,
            ]
            run_cmd(work, f"build-{name}", cmd, env, expect_rc=0)

        build("Shared", "Shared.cs", "library")
        build("AuxLib", "AuxLib.cs", "library")
        build("Client", "Client.cs", "exe", "Shared", "AuxLib")
        build("Negatives", "Negatives.cs", "library", "Shared")

        (work / "Client.runtimeconfig.json").write_text(
            '{"runtimeOptions":{"tfm":"net10.0","framework":{"name":"Microsoft.NETCore.App",'
            '"version":"' + RUNTIME + '"},"rollForward":"Disable"}}',
            encoding="ascii",
        )

        oracle = run_cmd(work, "oracle", [dotnet, "--fx-version", RUNTIME, work / "Client.dll"], env, expect_rc=0)
        rows = oracle.stdout.splitlines()
        if len(rows) != len(ENTRIES):
            raise RuntimeError(f"Expected {len(ENTRIES)} oracle rows, got {len(rows)}:\n{oracle.stdout}")
        for expected_name, row in zip(ENTRIES, rows):
            owner, name, *vals = row.split("\t")
            if owner != "Client" or name != expected_name or len(vals) != len(INPUTS):
                raise RuntimeError(f"Malformed oracle row: {row}")
            for v in vals:
                iv = int(v)
                if not (-(1 << 31) <= iv < (1 << 31)):
                    raise RuntimeError(f"Out of range value {iv} in {row}")
        cases_tsv = work / "cases.tsv"
        cases_tsv.write_text("\n".join(rows) + "\n", encoding="ascii")

        expected_out = [f"PASS Client::{m} {len(INPUTS)}" for m in ENTRIES]
        expected_out.append(f"NovaCLR priority methods={len(ENTRIES)} rows={len(ENTRIES) * len(INPUTS)} exceptions=0")

        shared_dll = work / "Shared.dll"
        aux_dll = work / "AuxLib.dll"
        client_dll = work / "Client.dll"
        sys_rt = fx / "System.Runtime.dll"
        corelib = fx / "System.Private.CoreLib.dll"

        # 1. Optional baseline comparison against frozenNY20.
        if args.baseline:
            base_proc = run_cmd(
                work,
                "baseline",
                [args.baseline.resolve(strict=True), "--load", sys_rt, "--load", corelib,
                 "--load", shared_dll, "--load", aux_dll, client_dll, cases_tsv],
                env,
                expect_rc=1,
            )
            base_pass = [l for l in base_proc.stdout.splitlines() if l.startswith("PASS ")]
            print(f"baseline frozenNY20: rc={base_proc.returncode} passed={len(base_pass)}/{len(ENTRIES)} ({base_pass})")

        # 2. Positive dual-load-order & multi-host verification.
        load_orders = [
            ("Shared-AuxLib", [sys_rt, corelib, shared_dll, aux_dll]),
            ("AuxLib-Shared", [sys_rt, corelib, aux_dll, shared_dll]),
        ]
        canonical_traces = {}
        canonical_audit = None
        for mode, exe in hosts.items():
            for order_name, deps in load_orders:
                tag = f"pos-{mode}-{order_name}"
                cmd = [exe]
                for dep in deps:
                    cmd.extend(["--load", dep])
                cmd.extend([client_dll, cases_tsv])
                trace_path = None
                audit_path = None
                if mode in ("trace", "audit"):
                    trace_path = work / f"{tag}-trace.tsv"
                    cmd.append(trace_path)
                if mode == "audit":
                    audit_path = work / f"{tag}-managed.tsv"
                    cmd.append(audit_path)
                proc = run_cmd(work, tag, cmd, env, expect_rc=0)
                if proc.stdout.splitlines() != expected_out or proc.stderr:
                    raise RuntimeError(f"[{tag}] Mismatch:\nOUT:\n{proc.stdout}\nERR:\n{proc.stderr}")
                if trace_path:
                    tb = trace_path.read_bytes()
                    if not tb:
                        raise RuntimeError(f"[{tag}] Empty trace log")
                    if mode in canonical_traces and canonical_traces[mode] != tb:
                        raise RuntimeError(f"[{tag}] Trace differed across load order")
                    canonical_traces[mode] = tb
                if audit_path:
                    ab = audit_path.read_bytes()
                    if not ab:
                        raise RuntimeError(f"[{tag}] Empty managed audit log")
                    if canonical_audit is not None and canonical_audit != ab:
                        raise RuntimeError(f"[{tag}] Managed audit differed across load order")
                    canonical_audit = ab
            print(f"POSITIVE {mode}: 2 load orders x {len(ENTRIES)} methods ({len(ENTRIES) * len(INPUTS)} rows/order) PASS")

        # 3. Verify untampered Negatives.dll throws InvalidCastException (status=6) before tampering removes casts.
        neg_orig = (work / "Negatives.dll").read_bytes()
        shared_orig = shared_dll.read_bytes()

        # 4. Adversarial IL & metadata tamper refusals + same-context recovery on plain & audit hosts.
        refusal_cases = []
        for method in (
            "BadFuncDowncast",
            "BadActionUpcast",
            "BadValueTypeVariance",
            "BadCrossFamilyConverter",
            "BadCrossFamilyPredicate",
            "BadInvariantEventHandler",
        ):
            tampered = work / f"neg_{method}.dll"
            tampered.write_bytes(nop_castclass(neg_orig, method))
            refusal_cases.append((method, [sys_rt, corelib, shared_dll], tampered, "NegativeCases", method, {3}))

        tampered_mg = work / "neg_BadMethodGroup.dll"
        tampered_mg.write_bytes(tamper_method_group_ldftn(neg_orig))
        refusal_cases.append(("BadMethodGroup", [sys_rt, corelib, shared_dll], tampered_mg, "NegativeCases", "BadMethodGroup", {3}))

        shared_ro_inst = work / "Shared_ro_inst.dll"
        shared_ro_inst.write_bytes(set_field_initonly(shared_orig, "OnInt"))
        refusal_cases.append((
            "ReadOnlyInstanceEventField",
            [sys_rt, corelib, shared_ro_inst, aux_dll],
            client_dll,
            "Client",
            "CrossAssemblyInstanceEvents",
            {3},
        ))

        shared_ro_stat = work / "Shared_ro_stat.dll"
        shared_ro_stat.write_bytes(set_field_initonly(shared_orig, "OnGlobal"))
        refusal_cases.append((
            "ReadOnlyStaticEventField",
            [sys_rt, corelib, shared_ro_stat, aux_dll],
            client_dll,
            "Client",
            "CrossAssemblyStaticEventsIsolation",
            {3},
        ))

        shared_priv_acc = work / "Shared_priv_acc.dll"
        shared_priv_acc.write_bytes(set_method_private(shared_orig, "add_OnInt"))
        refusal_cases.append((
            "PrivateEventAccessor",
            [sys_rt, corelib, shared_priv_acc, aux_dll],
            client_dll,
            "Client",
            "CrossAssemblyInstanceEvents",
            {3},
        ))

        refusal_cases.append((
            "MissingSharedDep",
            [sys_rt, corelib, aux_dll],
            client_dll,
            "Client",
            "FuncCovariance",
            {4, 5},
        ))

        for label, deps, dll, owner, method, statuses in refusal_cases:
            check_refusal_and_recovery(work, hosts, label, deps, dll, owner, method, statuses, env)

        print(
            f"delegate_variance SDK={SDK} runtime={RUNTIME} hosts={','.join(hosts)} orders=2 "
            f"per_host_matched={2 * len(ENTRIES) * len(INPUTS)} "
            f"refusal_cases={len(refusal_cases)} recovered={len(refusal_cases) * len(INPUTS)}"
        )
    finally:
        if temp_ctx is not None:
            temp_ctx.cleanup()


if __name__ == "__main__":
    main()
