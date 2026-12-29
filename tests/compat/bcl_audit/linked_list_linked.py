"""TASK-039/054: Differential, BCL-IL audit, GC/cycle, refusal, IL-mutation & C-ABI recovery test for LinkedList<T>."""
import argparse
from collections import Counter
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tools/compat/bcl_audit"))
from linked_events import LinkedEvent, LinkedFrame, parse_events

CORE_SHA = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28"
RT_SHA   = "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445"
COL_SHA  = "78d429a901a73a09cda6037befaa56b79bfa557000b2a69ba1c1210253c0b21d"

METHODS = (
    "IntCoreOps", "StringCoreOps", "EnumerableCtors", "CopyToAndBounds",
    "ExceptionsAndOwnership", "EnumerationAndVersion",
    "GcRootingAndCycleReclamation", "ObjectIdentityFieldsAndCasts",
)
INPUTS = (0, 1, -1, -2147483648, 2147483647)


def digest(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def require(cond: bool, msg: str) -> None:
    if not cond:
        raise AssertionError(msg)


def compile_cs(cs: Path, out_dll: Path, target: str = "exe") -> None:
    sdk = sorted(Path(r"C:\Program Files\dotnet\sdk").iterdir())[-1]
    ref = Path(r"C:\Program Files\dotnet\packs\Microsoft.NETCore.App.Ref\10.0.14\ref\net10.0")
    refs = [f"/r:{p}" for p in sorted(ref.glob("*.dll"))]
    cmd = [
        "dotnet", str(sdk / "Roslyn/bincore/csc.dll"),
        "/nologo", f"/target:{target}", "/optimize+", "/langversion:14",
        f"/out:{out_dll}", *refs, str(cs),
    ]
    r = subprocess.run(cmd, capture_output=True, text=True)
    require(r.returncode == 0, f"csc failed for {cs}:\n{r.stdout}\n{r.stderr}")
    if target == "exe":
        rc = out_dll.with_suffix(".runtimeconfig.json")
        rc.write_text(json.dumps({
            "runtimeOptions": {
                "tfm": "net10.0",
                "framework": {"name": "Microsoft.NETCore.App", "version": "10.0.14"}
            }
        }), encoding="utf-8")


def run_dual(hosts: Path, deps: list[Path], dll: Path, cases: Path, out: Path, tag: str):
    dep_args = []
    for d in deps:
        dep_args += ["--load", str(d)]
    plain = subprocess.run([str(hosts / "priority_plain.exe"), *dep_args, str(dll), str(cases)],
                           capture_output=True, timeout=180)
    disp = out / f"{tag}.dispatch.tsv"
    mng = out / f"{tag}.managed.tsv"
    audit = subprocess.run([str(hosts / "bcl_audit_host.exe"), *dep_args, str(dll), str(cases), str(disp), str(mng)],
                           capture_output=True, timeout=180)
    plain_log = plain.stdout + plain.stderr
    audit_log = audit.stdout + audit.stderr
    (out / f"{tag}.plain.log").write_bytes(plain_log)
    (out / f"{tag}.audit.log").write_bytes(audit_log)
    require(plain.returncode == audit.returncode and plain_log == audit_log,
            f"dual-host mismatch on {tag}: plain={plain.returncode} audit={audit.returncode}\n"
            f"---PLAIN---\n{plain_log.decode('utf-8','replace')[:1000]}\n---AUDIT---\n{audit_log.decode('utf-8','replace')[:1000]}")
    return plain.returncode, plain_log.decode("utf-8", "replace"), disp, mng


def walk_frames(frames):
    counts = Counter()
    throws = Counter()
    services = Counter()
    total_events = 0
    for root in frames:
        for ev in root.events():
            total_events += 1
            target_sha, token, name = ev.row[5], ev.row[6], ev.row[7]
            if ev.event == "enter":
                counts[(target_sha, token, name)] += 1
            elif ev.event == "throw":
                throws[(target_sha, name)] += 1
            elif ev.event == "service":
                services[(target_sha, name)] += 1
    return total_events, counts, throws, services


def run_recovery_exe(rec_exe: Path, runtime: Path, tampered_col: Path, cases_dll: Path):
    r = subprocess.run([
        str(rec_exe),
        str(runtime / "System.Private.CoreLib.dll"),
        str(runtime / "System.Runtime.dll"),
        str(runtime / "System.Collections.dll"),
        str(tampered_col),
        str(cases_dll),
    ], capture_output=True, text=True, timeout=120)
    require(r.returncode == 0, f"recovery exe failed rc={r.returncode}:\n{r.stdout}\n{r.stderr}")
    print(f"[recovery] {r.stdout.strip()}")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--runtime", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--recovery", type=Path, default=None)
    parser.add_argument("--source", type=Path, default=Path(__file__).resolve().with_name("LinkedListCases.cs"))
    args = parser.parse_args()

    out = args.out.resolve()
    if out.exists():
        shutil.rmtree(out)
    out.mkdir(parents=True)

    core = args.runtime / "System.Private.CoreLib.dll"
    rt   = args.runtime / "System.Runtime.dll"
    col  = args.runtime / "System.Collections.dll"
    require(digest(core) == CORE_SHA, "CoreLib sha256 mismatch")
    require(digest(rt) == RT_SHA, "Runtime sha256 mismatch")
    require(digest(col) == COL_SHA, "Collections sha256 mismatch")
    print("[framework] pinned .NET 10.0.14 DLL digests OK")

    # 1. Compile and run .NET 10.0.14 reference oracle
    cases_cs = args.source.resolve()
    cases_dll = out / "LinkedListCases.dll"
    compile_cs(cases_cs, cases_dll, "exe")
    oracle = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", str(cases_dll)],
                            capture_output=True, text=True, timeout=120)
    require(oracle.returncode == 0, f"oracle failed:\n{oracle.stdout}\n{oracle.stderr}")
    err_lines = oracle.stderr.strip().splitlines()
    require(len(err_lines) == 2 and digest(Path(err_lines[0])) == CORE_SHA and digest(Path(err_lines[1])) == COL_SHA,
            f"unexpected oracle runtime paths: {err_lines}")
    expected_lines = [
        f"Entry\t{m}\t" + "\t".join([str(801 + i)] * 5) for i, m in enumerate(METHODS)
    ]
    got_lines = oracle.stdout.strip().splitlines()
    require(got_lines == expected_lines, f"oracle mismatch:\ngot={got_lines}\nwant={expected_lines}")
    cases_tsv = out / "cases.tsv"
    cases_tsv.write_text("\n".join(expected_lines) + "\n", encoding="ascii")
    print(f"[oracle] .NET 10.0.14 PASS 8/8 methods (40/40 rows), LinkedListCases.dll sha256={digest(cases_dll)}")

    # 3. Positive dual-host forward & reverse load order
    rc_f, log_f, _, mng_f = run_dual(args.hosts, [core, rt, col], cases_dll, cases_tsv, out, "forward")
    require(rc_f == 0, f"forward failed:\n{log_f}")
    for m in METHODS:
        require(f"PASS Entry::{m} 5" in log_f, f"missing PASS for {m}:\n{log_f}")
    rc_r, log_r, _, mng_r = run_dual(args.hosts, [col, rt, core], cases_dll, cases_tsv, out, "reverse")
    require(rc_r == 0 and log_r == log_f, f"reverse order mismatch:\n{log_r}")

    rows = [l.split("\t") for l in mng_f.read_text(encoding="utf-8").splitlines() if l]
    frames = list(parse_events(rows))
    total_events, counts, throws, services = walk_frames(frames)
    col_enters = sum(v for (sha, _, _), v in counts.items() if sha == COL_SHA)
    core_enters = sum(v for (sha, _, _), v in counts.items() if sha == CORE_SHA)
    col_methods = {name for (sha, _, name) in counts if sha == COL_SHA}
    core_methods = {name for (sha, _, name) in counts if sha == CORE_SHA}
    require(col_enters > 0 and core_enters > 0, f"expected both Collections & CoreLib IL enters: {col_enters}, {core_enters}")
    for must in (
        "System.Collections.Generic.LinkedList`1::.ctor",
        "System.Collections.Generic.LinkedList`1::AddFirst",
        "System.Collections.Generic.LinkedList`1::AddLast",
        "System.Collections.Generic.LinkedList`1::AddBefore",
        "System.Collections.Generic.LinkedList`1::AddAfter",
        "System.Collections.Generic.LinkedList`1::InternalInsertNodeBefore",
        "System.Collections.Generic.LinkedList`1::InternalInsertNodeToEmptyList",
        "System.Collections.Generic.LinkedList`1::InternalRemoveNode",
        "System.Collections.Generic.LinkedList`1::ValidateNode",
        "System.Collections.Generic.LinkedList`1::ValidateNewNode",
        "System.Collections.Generic.LinkedList`1::Find",
        "System.Collections.Generic.LinkedList`1::FindLast",
        "System.Collections.Generic.LinkedList`1::Contains",
        "System.Collections.Generic.LinkedList`1::CopyTo",
        "System.Collections.Generic.LinkedList`1::Clear",
        "System.Collections.Generic.LinkedList`1::Remove",
        "System.Collections.Generic.LinkedList`1::RemoveFirst",
        "System.Collections.Generic.LinkedList`1::RemoveLast",
        "System.Collections.Generic.LinkedList`1::GetEnumerator",
        "System.Collections.Generic.LinkedListNode`1::Invalidate",
        "System.Collections.Generic.LinkedList`1+Enumerator::MoveNext",
        "System.Collections.Generic.LinkedList`1+Enumerator::Dispose",
        "System.SR::GetResourceString",
        "System.SR::get_ResourceManager",
    ):
        require(must in col_methods, f"missing Collections IL enter: {must}")
    for must in (
        "System.ArgumentNullException::ThrowIfNull",
        "System.ArgumentOutOfRangeException::ThrowIfNegative",
        "System.Int32::IsNegative",
        "System.Collections.Generic.EqualityComparer`1::get_Default",
        "System.Collections.Generic.GenericEqualityComparer`1::Equals",
        "System.Int32::Equals",
        "System.String::Equals",
    ):
        require(must in core_methods, f"missing CoreLib IL enter: {must}")
    print(f"[audit] forward==reverse PASS 8/8 (40/40 rows): total_events={total_events}, "
          f"root_frames={len(frames)}, collections_enters={col_enters} ({len(col_methods)} distinct), "
          f"corelib_enters={core_enters} ({len(core_methods)} distinct), throws={sum(throws.values())}")

    # 4. Refusal suites (missing deps + tampered Collections IL/PKT)
    one_tsv = out / "one.tsv"
    one_tsv.write_text("Entry\tIntCoreOps\t801\t801\t801\t801\t801\nEntry\tStringCoreOps\t802\t802\t802\t802\t802\n", encoding="ascii")
    for label, dep_list in (
        ("bare_load", []),
        ("missing_collections", [core, rt]),
        ("missing_corelib", [rt, col]),
    ):
        rc, log, _, mng = run_dual(args.hosts, dep_list, cases_dll, one_tsv, out, f"refuse_{label}")
        require(rc != 0 and log.count("status=5") == 10 and not mng.read_text(encoding="utf-8").strip(),
                f"refusal {label} unexpected:\n{log}")
        print(f"[refusal:{label}] cleanly refused 10/10 status=5, 0 managed events")

    # Tamper 1: flip opcode in LinkedList`1::get_Count (RVA 0x21334 -> file offset)
    col_bytes = bytearray(col.read_bytes())
    # Find LinkedList`1::get_Count IL bytes: tiny header (0x1E = 7 bytes? wait: 02 7B 3A 00 00 0A 2A)
    sig_get_count = bytes([0x02, 0x7B, 0x3A, 0x00, 0x00, 0x0A, 0x2A])
    idx = col_bytes.find(sig_get_count)
    require(idx > 0 and col_bytes.find(sig_get_count, idx + 1) == -1, "unique get_Count IL not found")
    bad_il = bytearray(col_bytes)
    bad_il[idx + 6] = 0x00  # corrupt ret -> nop
    bad_il_path = out / "System.Collections.bad_il.dll"
    bad_il_path.write_bytes(bad_il)
    rc, log, _, mng = run_dual(args.hosts, [core, rt, bad_il_path], cases_dll, one_tsv, out, "refuse_bad_il")
    require(rc != 0 and log.count("status=5") == 10 and not mng.read_text(encoding="utf-8").strip(),
            f"bad_il refusal failed:\n{log}")
    print("[refusal:tampered_il] cleanly refused 10/10 status=5, 0 managed events")

    # Tamper 2: mutate PublicKeyToken bytes in System.Collections.dll Assembly public key blob
    # Find AssemblyRef/PublicKey bytes (flip byte in the 160-byte ECMA/MSFT public key in #Blob)
    bad_pkt = bytearray(col_bytes)
    # Locate the MSFT public key header 00 24 00 00 04 80 00 00 94 00 00 00 06 02 00 00
    pk_hdr = bytes.fromhex("00240000048000009400000006020000")
    pk_idx = bad_pkt.find(pk_hdr)
    require(pk_idx > 0, "PublicKey header not found")
    bad_pkt[pk_idx + 24] ^= 0x01
    bad_pkt_path = out / "System.Collections.bad_pkt.dll"
    bad_pkt_path.write_bytes(bad_pkt)
    rc, log, _, mng = run_dual(args.hosts, [core, rt, bad_pkt_path], cases_dll, one_tsv, out, "refuse_bad_pkt")
    require(rc != 0 and log.count("status=5") == 10 and not mng.read_text(encoding="utf-8").strip(),
            f"bad_pkt refusal failed:\n{log}")
    print("[refusal:tampered_pkt] cleanly refused 10/10 status=5, 0 managed events")

    # 5. Observable semantic mutation proof: mutate UserString "node" -> "nodX" inside System.Collections.dll!
    # "node" in UTF-16LE with length prefix 0x09 (4 chars * 2 + 1)
    us_node = bytes([0x09]) + "node".encode("utf-16le") + bytes([0x00])
    us_idx = col_bytes.find(us_node)
    require(us_idx > 0 and col_bytes.find(us_node, us_idx + 1) == -1, "unique UserString 'node' not found")
    mut_col = bytearray(col_bytes)
    mut_col[us_idx + 1 + 6] = ord('X')  # "node" -> "nodX"
    mut_col_path = out / "System.Collections.mut_us.dll"
    mut_col_path.write_bytes(mut_col)
    ex_tsv = out / "ex.tsv"
    ex_tsv.write_text("Entry\tExceptionsAndOwnership\t805\t805\t805\t805\t805\n", encoding="ascii")
    rc, log, _, _ = run_dual(args.hosts, [core, rt, mut_col_path], cases_dll, ex_tsv, out, "semantic_mutation")
    # ExceptionsAndOwnership checks e.ParamName != "node" -> returns -22 with status=0!
    require(rc != 0 and log.count("actual=-22 status=0") == 5,
            f"semantic mutation proof did not produce expected actual=-22:\n{log}")
    print("[mutation_proof] mutating System.Collections.dll UserString 'node'->'nodX' observed actual=-22 (5/5 status=0)!")

    # 6. C ABI same-context positive + refusal + recovery test
    if args.recovery:
        run_recovery_exe(args.recovery.resolve(), args.runtime, bad_il_path, cases_dll)
    print("ALL LINKEDLIST TESTS PASSED!")


if __name__ == "__main__":
    main()
