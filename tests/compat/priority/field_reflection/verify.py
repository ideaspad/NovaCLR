"""Verify Type.GetField / Type.GetFields and FieldInfo metadata & accessors via CoreLib 10.0.14 IL."""

import argparse
from collections import Counter
from hashlib import sha256
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

FX = "10.0.14"
SDK = "10.0.403"
CORE_SHA = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28"
INPUTS = [0, 1, -1, -2147483648, 2147483647]

MASKS = {
    "SearchAndBindingFlags": (1 << 10) - 1,
    "FieldMetadataAndEquality": (1 << 6) - 1,
    "LiteralConstantsAndErrors": (1 << 7) - 1,
    "LocalStaticStorageAndErrors": (1 << 7) - 1,
    "LocalInstanceStorageAndErrors": (1 << 7) - 1,
    "ImportedStaticsColliding": (1 << 4) - 1,
    "ImportedInstancesAndCrossInheritance": (1 << 5) - 1,
    "FieldAccessorCachingAndReuse": (1 << 2) - 1,
}

ORACLE_CS = """
using System;
static class Oracle
{
    static readonly int[] Inputs = new[] { 0, 1, -1, int.MinValue, int.MaxValue };
    static void Emit(string name, Func<int, int> fn)
    {
        Console.Write("FieldReflection\\t" + name);
        for (int i = 0; i < Inputs.Length; i++)
            Console.Write("\\t" + fn(Inputs[i]));
        Console.WriteLine();
    }
    static void Main()
    {
        Emit("SearchAndBindingFlags", FieldReflection.SearchAndBindingFlags);
        Emit("FieldMetadataAndEquality", FieldReflection.FieldMetadataAndEquality);
        Emit("LiteralConstantsAndErrors", FieldReflection.LiteralConstantsAndErrors);
        Emit("LocalStaticStorageAndErrors", FieldReflection.LocalStaticStorageAndErrors);
        Emit("LocalInstanceStorageAndErrors", FieldReflection.LocalInstanceStorageAndErrors);
        Emit("ImportedStaticsColliding", FieldReflection.ImportedStaticsColliding);
        Emit("ImportedInstancesAndCrossInheritance", FieldReflection.ImportedInstancesAndCrossInheritance);
        Emit("FieldAccessorCachingAndReuse", FieldReflection.FieldAccessorCachingAndReuse);
    }
}
"""


def check(cond, msg):
    if not cond:
        raise RuntimeError(msg)


def run(cwd, *cmd, allow_fail=False):
    r = subprocess.run([str(c) for c in cmd], cwd=cwd, capture_output=True, text=True)
    if not allow_fail and r.returncode != 0:
        raise RuntimeError(
            f"command failed rc={r.returncode}: {' '.join(str(c) for c in cmd)}\n"
            f"STDOUT:\n{r.stdout}\nSTDERR:\n{r.stderr}"
        )
    return r


def parse_pe_tables(data):
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    nsec = struct.unpack_from("<H", data, pe + 6)[0]
    opt = struct.unpack_from("<H", data, pe + 20)[0]
    magic = struct.unpack_from("<H", data, pe + 24)[0]
    dd = pe + 24 + (112 if magic == 0x20B else 96)
    cli_rva = struct.unpack_from("<I", data, dd + 14 * 8)[0]
    secs = []
    soff = pe + 24 + opt
    for i in range(nsec):
        vs, va, rs, rp = struct.unpack_from("<IIII", data, soff + i * 40 + 8)
        secs.append((va, max(vs, rs), rp))

    def rva2off(r):
        for va, sz, rp in secs:
            if va <= r < va + sz:
                return rp + (r - va)
        raise ValueError(hex(r))

    cli = rva2off(cli_rva)
    md = rva2off(struct.unpack_from("<I", data, cli + 8)[0])
    vlen = struct.unpack_from("<I", data, md + 12)[0]
    nstr = struct.unpack_from("<H", data, md + 16 + vlen + 2)[0]
    p = md + 16 + vlen + 4
    streams = {}
    for _ in range(nstr):
        off, sz = struct.unpack_from("<II", data, p)
        p += 8
        end = data.index(0, p)
        nm = data[p:end].decode()
        p = (end + 4) & ~3
        streams[nm] = (md + off, sz)
    t_off, _ = streams["#~"]
    b_off, _ = streams["#Blob"]
    hs = data[t_off + 6]
    valid = struct.unpack_from("<Q", data, t_off + 8)[0]
    p = t_off + 24
    counts = {}
    for tid in range(64):
        if (valid >> tid) & 1:
            counts[tid] = struct.unpack_from("<I", data, p)[0]
            p += 4
    si = 4 if (hs & 1) else 2
    gi = 4 if (hs & 2) else 2
    bi = 4 if (hs & 4) else 2

    def ci(tids, bits):
        m = max(counts.get(t, 0) for t in tids)
        return 2 if m < (1 << (16 - bits)) else 4

    def ti(t):
        return 2 if counts.get(t, 0) < 65536 else 4

    row_sz = {
        0: 2 + si + 3 * gi,
        1: ci([0, 1, 26, 35], 2) + si + si,
        2: 4 + si + si + ci([2, 1, 27], 2) + ti(4) + ti(6),
        4: 2 + si + bi,
        6: 4 + 2 + 2 + si + bi + ti(8),
        8: 2 + 2 + si,
        9: ti(2) + ci([2, 1, 27], 2),
        10: ci([2, 1, 26, 6, 27], 3) + si + bi,
        11: 2 + ci([4, 8, 23], 2) + bi,
    }
    offs = {}
    pos = p
    for tid in range(12):
        if tid in counts:
            offs[tid] = pos
            pos += counts[tid] * row_sz[tid]
    return {"counts": counts, "offs": offs, "row_sz": row_sz, "b_off": b_off, "bi": bi, "ci_const": ci([4, 8, 23], 2)}


def tamper_constant_blob(src_path, dst_path):
    """Corrupt the first FieldDef Constant row's type tag so East.RemoteStatics.Tag mismatches its signature."""
    raw = bytearray(src_path.read_bytes())
    info = parse_pe_tables(raw)
    check(11 in info["offs"] and info["counts"][11] >= 1, "missing Constant table in East.dll")
    off = info["offs"][11]
    # Change Constant row 1 Type from I4 (0x08) to I8 (0x0a) while blob stays 4 bytes -> status=3!
    check(raw[off] == 0x08, f"expected I4 constant in row 1, got 0x{raw[off]:02x}")
    raw[off] = 0x0a
    dst_path.write_bytes(bytes(raw))


def prepare(work, cases):
    sdks = run(work, "dotnet", "--list-sdks").stdout.splitlines()
    sdk_dirs = [Path(line[len(SDK) + 2:-1]) for line in sdks if line.startswith(f"{SDK} [")]
    check(len(sdk_dirs) == 1, f"SDK {SDK} not found")
    sdk = sdk_dirs[0]
    refs = sdk.parent / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    libs = ("System.Runtime", "System.Console", "System.Reflection", "System.Collections")
    csc = [
        "dotnet", sdk / SDK / "Roslyn/bincore/csc.dll",
        "-nologo", "-noconfig", "-nostdlib+", "-langversion:14",
        "-optimize+", "-deterministic+", "-debug-", "-warnaserror+",
        *(f"-r:{refs / (lib + '.dll')}" for lib in libs),
    ]
    run(work, *csc, "-target:library", "-define:EAST", "-out:East.dll", cases / "RemoteFields.cs")
    run(work, *csc, "-target:library", "-define:WEST", "-out:West.dll", cases / "RemoteFields.cs")
    east_meta = parse_pe_tables((work / "East.dll").read_bytes())
    west_meta = parse_pe_tables((work / "West.dll").read_bytes())
    check(east_meta["counts"][2] == west_meta["counts"][2] and east_meta["counts"][4] == west_meta["counts"][4],
          f"East/West metadata counts do not collide: {east_meta['counts']} vs {west_meta['counts']}")
    run(work, *csc, "-target:library", "-out:FieldReflection.dll",
        "-r:East.dll", "-r:West.dll", cases / "FieldReflection.cs")

    (work / "Oracle.cs").write_text(ORACLE_CS, encoding="utf-8")
    run(work, *csc, "-target:exe", "-out:Oracle.dll",
        "-r:East.dll", "-r:West.dll", "-r:FieldReflection.dll", work / "Oracle.cs")
    cfg = {"runtimeOptions": {"tfm": "net10.0", "framework": {"name": "Microsoft.NETCore.App", "version": FX}}}
    (work / "Oracle.runtimeconfig.json").write_text(json.dumps(cfg), encoding="utf-8")
    oracle_lines = run(work, "dotnet", "--fx-version", FX, "Oracle.dll").stdout.splitlines()
    expected_lines = [
        "\t".join(("FieldReflection", name, *(str(x ^ mask) for x in INPUTS)))
        for name, mask in MASKS.items()
    ]
    check(oracle_lines == expected_lines,
          f".NET 10.0.14 oracle mismatch:\nGOT:\n{oracle_lines}\nEXPECTED:\n{expected_lines}")
    (work / "cases.tsv").write_text("\n".join(oracle_lines) + "\n", encoding="ascii")

    fx = sdk.parent / "shared/Microsoft.NETCore.App" / FX
    core = fx / "System.Private.CoreLib.dll"
    actual_sha = sha256(core.read_bytes()).hexdigest()
    check(actual_sha == CORE_SHA, f"CoreLib SHA mismatch: {actual_sha} != {CORE_SHA}")
    return core, fx / "System.Runtime.dll", work / "East.dll", work / "West.dll", expected_lines


def audit_managed(work):
    lines = (work / "managed.tsv").read_text(encoding="ascii").splitlines()
    check(len(lines) > 0, "empty managed.tsv")
    stack = []
    enters = Counter()
    services = Counter()
    throws = Counter()
    cache_method_enters = Counter()

    for line in lines:
        row = line.split("\t")
        check(len(row) == 9, f"malformed managed.tsv row: {line}")
        entry, source, caller, site, operand, dest, token, target, phase = row
        if phase in ("suspend", "resume"):
            continue
        if phase == "throw":
            check(dest == CORE_SHA, f"non-CoreLib throw: {line}")
            throws[entry, target] += 1
            continue
        if phase == "service":
            services[target] += 1
            continue
        if phase == "enter":
            stack.append(row[:8])
            if dest == CORE_SHA:
                enters[target] += 1
                if entry == "FieldReflection::FieldAccessorCachingAndReuse":
                    cache_method_enters[target] += 1
        elif phase in ("return", "unwind"):
            check(stack and stack.pop() == row[:8], f"unbalanced managed stack at: {line}")
        else:
            raise RuntimeError(f"unknown phase: {line}")

    check(not stack, f"unclosed frames at end of managed.tsv: {len(stack)}")

    required_enters = [
        "System.Type::GetField",
        "System.Type::GetFields",
        "System.RuntimeType::GetField",
        "System.RuntimeType::GetFields",
        "System.RuntimeType::GetFieldCandidates",
        "System.RuntimeType+RuntimeTypeCache::GetFieldList",
        "System.Reflection.FieldInfo::get_IsStatic",
        "System.Reflection.FieldInfo::get_IsInitOnly",
        "System.Reflection.FieldInfo::get_IsLiteral",
        "System.Reflection.FieldInfo::get_IsPublic",
        "System.Reflection.FieldInfo::SetValue",
        "System.Reflection.FieldInfo::op_Equality",
        "System.Reflection.MdFieldInfo::GetValue",
        "System.Reflection.MdFieldInfo::GetRawConstantValue",
        "System.Reflection.MdFieldInfo::SetValue",
        "System.Reflection.MdFieldInfo::get_FieldType",
        "System.Reflection.MdConstant::GetValue",
        "System.Reflection.RtFieldInfo::GetValue",
        "System.Reflection.RtFieldInfo::SetValue",
        "System.Reflection.RtFieldInfo::GetRawConstantValue",
        "System.Reflection.RtFieldInfo::get_FieldAccessor",
        "System.Reflection.FieldAccessor::.ctor",
        "System.Reflection.FieldAccessor::Initialize",
        "System.Reflection.FieldAccessor::GetValue",
        "System.Reflection.FieldAccessor::SetValue",
        "System.Reflection.FieldAccessor::VerifyTarget",
        "System.Reflection.FieldAccessor::VerifyInitOnly",
        "System.Reflection.FieldAccessor::CheckValue",
        "System.RuntimeFieldHandle::GetValue",
        "System.RuntimeFieldHandle::SetValue",
        "System.RuntimeType::CheckValue",
        "System.Reflection.InvokeUtils::ConvertOrWiden",
        "System.ThrowHelper::GetAmbiguousMatchException",
    ]
    missing = [name for name in required_enters if enters[name] == 0]
    check(not missing, f"missing expected CoreLib IL entries in managed.tsv: {missing}")

    # Verify FieldAccessor caching: 2 fields (fInst + fStat) * 5 inputs = 10 ctor/Initialize calls,
    # while GetValue runs 6 * 5 = 30 times and SetValue runs 5 * 5 = 25 times!
    check(cache_method_enters["System.Reflection.FieldAccessor::.ctor"] == 10,
          f"expected 10 cached FieldAccessor..ctor calls, got {cache_method_enters['System.Reflection.FieldAccessor::.ctor']}")
    check(cache_method_enters["System.Reflection.FieldAccessor::Initialize"] == 10,
          f"expected 10 cached FieldAccessor::Initialize calls, got {cache_method_enters['System.Reflection.FieldAccessor::Initialize']}")
    check(cache_method_enters["System.Reflection.FieldAccessor::GetValue"] == 30,
          f"expected 30 FieldAccessor::GetValue calls, got {cache_method_enters['System.Reflection.FieldAccessor::GetValue']}")
    check(cache_method_enters["System.Reflection.FieldAccessor::SetValue"] == 25,
          f"expected 25 FieldAccessor::SetValue calls, got {cache_method_enters['System.Reflection.FieldAccessor::SetValue']}")

    # Verify real CoreLib throws occurred across error cases
    check(sum(throws.values()) >= 80, f"expected >=80 CoreLib IL throws, got {sum(throws.values())}: {throws}")
    print(
        f"AUDIT OK: lines={len(lines)} unique_core_methods={len(enters)} "
        f"GetField={enters['System.RuntimeType::GetField']} GetFields={enters['System.RuntimeType::GetFields']} "
        f"MdGet={enters['System.Reflection.MdFieldInfo::GetValue']} "
        f"RtGet={enters['System.Reflection.RtFieldInfo::GetValue']} "
        f"RtSet={enters['System.Reflection.RtFieldInfo::SetValue']} "
        f"CacheCtor={cache_method_enters['System.Reflection.FieldAccessor::.ctor']} "
        f"CacheGet={cache_method_enters['System.Reflection.FieldAccessor::GetValue']} "
        f"throws={sum(throws.values())}"
    )


def verify(work, host, cases, audit=None):
    core, runtime_facade, east, west, expected_lines = prepare(work, cases)
    expected_pass = [f"PASS FieldReflection::{name} {len(INPUTS)}" for name in MASKS] + [
        f"NovaCLR priority methods={len(MASKS)} rows={len(MASKS) * len(INPUTS)} exceptions=0"
    ]

    # 1. Positive run (normal load order) on plain host
    loads_normal = ["--load", core, "--load", runtime_facade, "--load", east, "--load", west]
    r_plain = run(work, host, *loads_normal, "FieldReflection.dll", "cases.tsv")
    plain_lines = r_plain.stdout.splitlines()
    check(plain_lines == expected_pass, f"plain host failed:\n{r_plain.stdout}\n{r_plain.stderr}")
    print(f"PLAIN OK: methods={len(MASKS)} rows={len(MASKS) * len(INPUTS)}")

    # 2. Positive run (REVERSED load order) on audit host + strict managed.tsv verification
    if audit:
        loads_rev = ["--load", west, "--load", east, "--load", runtime_facade, "--load", core]
        r_audit = run(work, audit, *loads_rev, "FieldReflection.dll", "cases.tsv", "dispatch.tsv", "managed.tsv")
        audit_lines = r_audit.stdout.splitlines()
        check(audit_lines == expected_pass, f"audit host failed:\n{r_audit.stdout}\n{r_audit.stderr}")
        audit_managed(work)

    # 3. Missing-CoreLib refusal check: all 6 GetRawConstantValue/GetValue/SetValue methods MUST refuse (status=5),
    # while bare-load standalone compatibility for metadata/search queries remains intact.
    core_required = (
        "LiteralConstantsAndErrors",
        "LocalStaticStorageAndErrors",
        "LocalInstanceStorageAndErrors",
        "ImportedStaticsColliding",
        "ImportedInstancesAndCrossInheritance",
        "FieldAccessorCachingAndReuse",
    )
    r_nocore = run(work, host, "--load", east, "--load", west, "FieldReflection.dll", "cases.tsv", allow_fail=True)
    check(r_nocore.returncode != 0, "expected non-zero exit when CoreLib is missing")
    nocore_out = r_nocore.stdout.splitlines()
    nocore_err = r_nocore.stderr.splitlines()
    for name in core_required:
        check(not any(ln.startswith(f"PASS FieldReflection::{name} ") for ln in nocore_out),
              f"unexpected PASS for {name} without CoreLib:\n{r_nocore.stdout}")
        hits = [ln for ln in nocore_err if f"FieldReflection::{name} " in ln and "status=5" in ln]
        check(len(hits) == len(INPUTS),
              f"expected {len(INPUTS)} status=5 lines for {name} without CoreLib:\n{r_nocore.stderr}")
    status5 = sum(1 for ln in nocore_err if "status=5" in ln)
    print(f"MISSING-CORELIB REFUSAL OK: rc={r_nocore.returncode} refused_methods={len(core_required)} status5_rows={status5}")

    # 3b. Missing-dependency refusal check (East.dll omitted): imported methods MUST refuse cleanly
    east_dependent = (
        "FieldMetadataAndEquality",
        "LiteralConstantsAndErrors",
        "ImportedStaticsColliding",
        "ImportedInstancesAndCrossInheritance",
    )
    r_noeast = run(work, host, "--load", core, "--load", runtime_facade, "--load", west,
                   "FieldReflection.dll", "cases.tsv", allow_fail=True)
    check(r_noeast.returncode != 0, "expected non-zero exit when East.dll is missing")
    noeast_out = r_noeast.stdout.splitlines()
    noeast_err = r_noeast.stderr.splitlines()
    for name in east_dependent:
        check(not any(ln.startswith(f"PASS FieldReflection::{name} ") for ln in noeast_out),
              f"unexpected PASS for {name} without East.dll:\n{r_noeast.stdout}")
        hits = [ln for ln in noeast_err if f"FieldReflection::{name} " in ln and ("status=4" in ln or "status=5" in ln)]
        check(len(hits) == len(INPUTS),
              f"expected {len(INPUTS)} status=4/5 lines for {name} without East.dll:\n{r_noeast.stderr}")
    print(f"MISSING-DEP REFUSAL OK: rc={r_noeast.returncode} refused_methods={len(east_dependent)}")

    # 4. Tampered PE constant refusal + same-context recovery in ONE host run
    tampered = work / "EastTampered.dll"
    tamper_constant_blob(east, tampered)
    rec_rows = [
        ln for ln in expected_lines
        if ln.startswith(("FieldReflection\tLiteralConstantsAndErrors\t",
                          "FieldReflection\tSearchAndBindingFlags\t",
                          "FieldReflection\tLocalInstanceStorageAndErrors\t"))
    ]
    # Order: tampered failure FIRST, then two valid methods in the SAME context!
    rec_rows.sort(key=lambda s: 0 if "LiteralConstantsAndErrors" in s else 1)
    (work / "recovery.tsv").write_text("\n".join(rec_rows) + "\n", encoding="ascii")
    r_rec = run(work, host, "--load", core, "--load", runtime_facade, "--load", tampered, "--load", west,
                "FieldReflection.dll", "recovery.tsv", allow_fail=True)
    check(r_rec.returncode != 0, "expected non-zero exit when EastTampered.dll constant blob is invalid")
    rec_out = r_rec.stdout.splitlines()
    rec_err = r_rec.stderr.splitlines()
    tamp_hits = [ln for ln in rec_err if "LiteralConstantsAndErrors" in ln and "status=3" in ln]
    check(len(tamp_hits) == len(INPUTS),
          f"expected {len(INPUTS)} status=3 lines on tampered East constant:\nSTDOUT:\n{r_rec.stdout}\nSTDERR:\n{r_rec.stderr}")
    check("PASS FieldReflection::SearchAndBindingFlags 5" in rec_out and
          "PASS FieldReflection::LocalInstanceStorageAndErrors 5" in rec_out,
          f"expected same-context recovery PASS after tampered refusal:\nSTDOUT:\n{r_rec.stdout}\nSTDERR:\n{r_rec.stderr}")
    print(f"TAMPERED-PE REFUSAL + SAME-CONTEXT RECOVERY OK: status3_rows={len(tamp_hits)} recovered_methods=2")


def main():
    here = Path(__file__).resolve().parent
    default_cases = here if (here / "FieldReflection.cs").is_file() else (here.parents[3] / "cases")
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--audit", type=Path)
    parser.add_argument("--cases", type=Path, default=default_cases)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="field-reflection-") as folder:
        verify(Path(folder), args.native.resolve(strict=True), args.cases.resolve(strict=True),
               args.audit.resolve(strict=True) if args.audit else None)


if __name__ == "__main__":
    main()
