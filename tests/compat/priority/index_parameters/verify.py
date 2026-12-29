"""Verify PropertyInfo.GetIndexParameters reflection metadata against .NET 10.0.14, NovaCLR hosts, and managed IL audit."""

import argparse
from collections import Counter, defaultdict
from hashlib import sha256
import json
from pathlib import Path
import struct
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
DEFAULT_CASES = HERE if (HERE / "IndexParameters.cs").is_file() else HERE.parents[3] / "cases"
FX = "10.0.14"
SDK = "10.0.403"
CORE = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28"
ENTRIES = (
    "LocalMulti",
    "CrossImage",
    "CacheAndCopy",
    "WriteOnly",
    "InheritedFallback",
    "AttrDefaults",
    "MissingAndNegCache",
    "NamedAndArrays",
    "GenericClosed",
    "LocalEnumAndRef",
    "NonPublicAndOverloads",
    "NullReceiver",
)
INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)


def check(cond, msg):
    if not cond:
        raise ValueError(msg)


def invoke(folder, label, *command, missing=False):
    result = subprocess.run([str(c) for c in command], cwd=folder, capture_output=True, timeout=360)
    (folder / (label + ".out")).write_bytes(result.stdout)
    (folder / (label + ".err")).write_bytes(result.stderr)
    if missing:
        check(
            result.returncode == 1
            and b"PASS " not in result.stdout
            and b"sentinel overwritten" not in result.stderr
            and result.stderr.count(b"status=5") == len(ENTRIES) * len(INPUTS),
            f"unexpected missing-CoreLib behavior: rc={result.returncode} err={result.stderr[:800]!r}",
        )
        return []
    if result.returncode or result.stderr:
        raise RuntimeError(
            f"{label} failed rc={result.returncode}\nSTDOUT:\n{result.stdout.decode('utf-8', 'replace')[:1500]}"
            f"\nSTDERR:\n{result.stderr.decode('utf-8', 'replace')[:1500]}"
        )
    return result.stdout.decode("utf-8").splitlines()


def find_property_blob(pe_bytes, expected_hex):
    """Locate the #Blob file offset of the unique Property row matching expected_hex."""
    pe = struct.unpack_from("<I", pe_bytes, 0x3C)[0]
    nsec = struct.unpack_from("<H", pe_bytes, pe + 6)[0]
    opt = struct.unpack_from("<H", pe_bytes, pe + 20)[0]
    magic = struct.unpack_from("<H", pe_bytes, pe + 24)[0]
    dd = pe + 24 + (112 if magic == 0x20B else 96)
    cli_rva = struct.unpack_from("<I", pe_bytes, dd + 14 * 8)[0]
    secs = []
    soff = pe + 24 + opt
    for i in range(nsec):
        vs, va, rs, rp = struct.unpack_from("<IIII", pe_bytes, soff + i * 40 + 8)
        secs.append((va, max(vs, rs), rp))

    def rva2off(rva):
        for va, sz, rp in secs:
            if va <= rva < va + sz:
                return rp + (rva - va)
        raise ValueError(f"unmapped RVA {hex(rva)}")

    cli = rva2off(cli_rva)
    md = rva2off(struct.unpack_from("<I", pe_bytes, cli + 8)[0])
    vlen = struct.unpack_from("<I", pe_bytes, md + 12)[0]
    nstr = struct.unpack_from("<H", pe_bytes, md + 16 + vlen + 2)[0]
    p = md + 16 + vlen + 4
    streams = {}
    for _ in range(nstr):
        off, sz = struct.unpack_from("<II", pe_bytes, p)
        p += 8
        end = pe_bytes.index(0, p)
        name = pe_bytes[p:end].decode("ascii")
        p = (end + 4) & ~3
        streams[name] = (md + off, sz)

    blob_off, _ = streams["#Blob"]
    str_off, _ = streams["#Strings"]
    t_off, _ = streams["#~"]
    hs = pe_bytes[t_off + 6]
    valid = struct.unpack_from("<Q", pe_bytes, t_off + 8)[0]
    p = t_off + 24
    counts = {}
    for tid in range(64):
        if (valid >> tid) & 1:
            counts[tid] = struct.unpack_from("<I", pe_bytes, p)[0]
            p += 4

    si = 4 if (hs & 1) else 2
    gi = 4 if (hs & 2) else 2
    bi = 4 if (hs & 4) else 2

    def ci(tids, bits):
        m = max(counts.get(t, 0) for t in tids)
        return 2 if m < (1 << (16 - bits)) else 4

    def ti(t):
        return 2 if counts.get(t, 0) < 65536 else 4

    sizes = {
        0: 2 + si + 3 * gi,
        1: ci([0, 1, 26, 35], 2) + si + si,
        2: 4 + si + si + ci([2, 1, 27], 2) + ti(4) + ti(6),
        4: 2 + si + bi,
        6: 4 + 2 + 2 + si + bi + ti(8),
        8: 2 + 2 + si,
        9: ti(2) + ci([2, 1, 27], 2),
        10: ci([2, 1, 26, 6, 27], 3) + si + bi,
        11: 2 + ci([4, 8, 23], 2) + bi,
        12: ci([6, 4, 1, 2, 8, 9, 10, 0, 14, 23, 20, 17, 26, 27, 32, 35, 38, 39, 40, 42, 44, 43], 5)
        + ci([6, 10], 3)
        + bi,
        13: ci([4, 8], 1) + bi,
        14: 2 + ci([2, 6, 32], 2) + bi,
        15: 2 + 4 + ti(2),
        16: 4 + ti(4),
        17: bi,
        18: ti(2) + ti(20),
        20: 2 + si + ci([2, 1, 27], 2),
        21: ti(2) + ti(23),
        23: 2 + si + bi,
    }
    pos = p
    prop_off = None
    for tid in range(24):
        if tid in counts:
            if tid == 23:
                prop_off = pos
            pos += counts[tid] * sizes[tid]
    check(prop_off is not None, "missing Property table")
    hits = []
    for r in range(1, counts[23] + 1):
        ro = prop_off + (r - 1) * sizes[23]
        name_i = struct.unpack_from("<I" if si == 4 else "<H", pe_bytes, ro + 2)[0]
        sig_i = struct.unpack_from("<I" if bi == 4 else "<H", pe_bytes, ro + 2 + si)[0]
        end = pe_bytes.index(0, str_off + name_i)
        pname = pe_bytes[str_off + name_i : end].decode("utf-8")
        blen = pe_bytes[blob_off + sig_i]
        check(blen < 128, "unexpected multi-byte blob length")
        raw = pe_bytes[blob_off + sig_i + 1 : blob_off + sig_i + 1 + blen]
        if pname == "Item" and raw.hex() == expected_hex:
            hits.append(blob_off + sig_i)
    check(len(hits) == 1, f"expected unique property blob {expected_hex}, got {len(hits)}")
    return hits[0], counts[23], counts[6], counts[8]


def prepare(folder, dotnet, cases):
    exe = dotnet / "dotnet.exe"
    csc = dotnet / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    ref = dotnet / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    libs = (
        "System.Runtime",
        "System.Reflection",
        "System.Console",
        "System.Collections",
        "System.Runtime.InteropServices",
    )

    def build(name, source, *extra, executable=False):
        invoke(
            folder,
            name,
            exe,
            csc,
            "-nologo",
            "-langversion:14",
            "-nullable:enable",
            "-codepage:65001",
            "-deterministic",
            "-optimize+",
            "-warnaserror+",
            "-target:exe" if executable else "-target:library",
            *(f"-r:{ref / (lib + '.dll')}" for lib in libs),
            f"-out:{name}.dll",
            cases / source,
            *extra,
        )

    for side in ("East", "West"):
        build(side, "RemoteIndexers.cs", "-define:" + side.upper())
    build("IndexParameters", "IndexParameters.cs", "-r:East.dll", "-r:West=West.dll", executable=True)

    # Confirm colliding PropertyDef / MethodDef / Param counts across East.dll and West.dll.
    # RemoteBox<T>.Item has Property signature 28 02 13 00 13 00 08 (instance, 2 params, ret !0, args !0, int32).
    east_off, ep, em, epar = find_property_blob((folder / "East.dll").read_bytes(), "28021300130008")
    west_off, wp, wm, wpar = find_property_blob((folder / "West.dll").read_bytes(), "28021300130008")
    check((ep, em, epar) == (wp, wm, wpar), f"East/West metadata counts diverged: {(ep, em, epar)} vs {(wp, wm, wpar)}")
    check(east_off != 0 and west_off != 0, "missing generic indexer property blob")

    cfg = {
        "runtimeOptions": {
            "tfm": "net10.0",
            "rollForward": "Disable",
            "framework": {"name": "Microsoft.NETCore.App", "version": FX},
        }
    }
    (folder / "IndexParameters.runtimeconfig.json").write_text(json.dumps(cfg), encoding="utf-8")
    version, *oracle = invoke(folder, "oracle", exe, "IndexParameters.dll")
    expected = ["\t".join(["IndexParameters", name, *(str(x ^ 15) for x in INPUTS)]) for name in ENTRIES]
    check(version == FX and oracle == expected, f"unexpected .NET oracle: version={version!r} rows={oracle!r}")
    (folder / "cases.tsv").write_text("\n".join(oracle) + "\n", encoding="utf-8", newline="\n")
    return oracle, east_off


def verify_tampered_recovery(folder, host, fx, oracle, east_blob_offset):
    """Tamper East.dll's RemoteBox<T>.Item Property blob to disagree with get_Item, verify status=3 refusal and same-run recovery."""
    data = bytearray((folder / "East.dll").read_bytes())
    check(data[east_blob_offset : east_blob_offset + 8].hex() == "0728021300130008", "unexpected generic indexer blob bytes")
    # Permute parameter list in PropertyDef only (!0, int32 -> int32, !0); get_Item MethodDef stays (!0, int32).
    data[east_blob_offset + 5 : east_blob_offset + 8] = b"\x08\x13\x00"
    (folder / "TamperedEast.dll").write_bytes(data)

    by_name = {row.split("\t")[1]: row for row in oracle}
    (folder / "tampered.cases.tsv").write_text(
        by_name["GenericClosed"] + "\n" + by_name["LocalMulti"] + "\n", encoding="utf-8", newline="\n"
    )
    proc = subprocess.run(
        [
            str(host),
            "--load",
            "TamperedEast.dll",
            "--load",
            "West.dll",
            "--load",
            str(fx / "System.Runtime.dll"),
            "--load",
            str(fx / "System.Private.CoreLib.dll"),
            "IndexParameters.dll",
            "tampered.cases.tsv",
        ],
        cwd=folder,
        capture_output=True,
        timeout=180,
    )
    out = proc.stdout.decode("utf-8").splitlines()
    err = proc.stderr.decode("utf-8").splitlines()
    check(proc.returncode == 1, f"expected tampered rc=1, got {proc.returncode}")
    check(
        out == ["PASS IndexParameters::LocalMulti 5", "NovaCLR priority methods=2 rows=10 exceptions=0"],
        f"unexpected tampered recovery stdout: {out}",
    )
    check(b"sentinel overwritten" not in proc.stderr, "sentinel overwritten on tampered rejection")
    check(
        sum("status=3" in line and "IndexParameters::GenericClosed" in line and "actual=-2147483648" in line for line in err)
        == len(INPUTS),
        f"expected 5 status=3 GenericClosed refusals, got: {err}",
    )
    check(
        sum("indexer and parameter signatures disagree" in line for line in err) == len(INPUTS),
        f"expected signature disagreement diagnostic, got: {err}",
    )
    print("tampered signature rejected=5 same-run recovery=5", flush=True)


def audit(folder):
    fixture = sha256((folder / "IndexParameters.dll").read_bytes()).hexdigest()
    stack = []
    counts = Counter()
    by_case = defaultdict(Counter)
    user_entries = Counter()
    for line in (folder / "managed.tsv").read_text(encoding="utf-8").splitlines():
        row = line.split("\t")
        check(len(row) == 9, f"malformed trace row: {line}")
        root, source, caller, site, operand, dest, token, target, phase = row
        case = root.removeprefix("IndexParameters::")
        check(case in ENTRIES, f"unexpected case {root}")
        check(source in (fixture, CORE) and dest == CORE, f"unexpected image provenance: {line}")
        check(not (token == "06008989" and phase == "service"), f"abstract GetIndexParameters shortcut detected: {line}")
        if phase in ("suspend", "resume"):
            continue
        if phase == "enter":
            stack.append(row[:8])
            if token == "060087C1" and source == fixture:
                user_entries[case] += 1
        elif phase in ("return", "unwind"):
            check(stack and stack.pop() == row[:8], f"unbalanced stack at {line}")
            continue
        elif phase not in ("service", "throw"):
            raise ValueError(f"unexpected phase {phase}")
        counts[token, target, phase] += 1
        by_case[case][token, phase] += 1
    check(not stack, f"unclosed frames at end of trace: {stack[:5]}")

    required_enter = (
        ("060087C1", "System.Reflection.RuntimePropertyInfo::GetIndexParameters"),
        ("060087C2", "System.Reflection.RuntimePropertyInfo::GetIndexParametersSpan"),
        ("060087BF", "System.Reflection.RuntimePropertyInfo::GetGetMethod"),
        ("060087C0", "System.Reflection.RuntimePropertyInfo::GetSetMethod"),
        ("06008448", "System.Reflection.Associates::IncludeAccessor"),
        ("060088DB", "System.Reflection.MethodInfo::op_Equality"),
        ("060088DC", "System.Reflection.MethodInfo::op_Inequality"),
        ("0600873D", "System.Reflection.RuntimeMethodInfo::GetParametersAsSpan"),
        ("06008722", "System.Reflection.RuntimeMethodInfo::FetchNonReturnParameters"),
        ("06008725", "System.Reflection.RuntimeMethodInfo::get_Signature"),
        ("06008782", "System.Reflection.RuntimeParameterInfo::GetParameters"),
        ("06008787", "System.Reflection.RuntimeParameterInfo::.ctor"),
        ("06008788", "System.Reflection.RuntimeParameterInfo::.ctor"),
        ("0600878C", "System.Reflection.RuntimeParameterInfo::get_Name"),
        ("0600878B", "System.Reflection.RuntimeParameterInfo::get_ParameterType"),
        ("06008798", "System.Reflection.RuntimeParameterInfo::get_MetadataToken"),
        ("060084A9", "System.Reflection.MetadataToken::IsNullToken"),
        ("060087A3", "System.Reflection.RuntimePropertyInfo::get_Signature"),
        ("060002BC", "System.Array::Empty"),
        ("060002F9", "System.Array+EmptyArray`1::.cctor"),
        ("06001CEB", "System.ReadOnlySpan`1::ToArray"),
        ("0600036B", "System.Buffer::Memmove"),
        ("0600036C", "System.Buffer::BulkMoveWithWriteBarrier"),
        ("0600878D", "System.Reflection.RuntimeParameterInfo::get_HasDefaultValue"),
        ("0600878E", "System.Reflection.RuntimeParameterInfo::get_DefaultValue"),
        ("0600878F", "System.Reflection.RuntimeParameterInfo::get_RawDefaultValue"),
        ("0600848E", "System.Reflection.MdConstant::GetValue"),
        ("060084CE", "System.Reflection.MetadataImport::GetDefaultValue"),
        ("060008D1", "System.RuntimeType::GetEnumUnderlyingType"),
        ("060004D1", "System.Enum::InternalGetUnderlyingType"),
        ("0600053A", "System.Enum::.cctor"),
    )
    for tok, tgt in required_enter:
        check(counts[tok, tgt, "enter"] > 0, f"missing CoreLib IL enter for {tok} {tgt}")

    required_service = (
        ("06008784", "System.Reflection.RuntimeParameterInfo::GetParameters"),
        ("06000360", "System.Buffer::BulkMoveWithWriteBarrierInternal"),
        ("06008364", "System.Runtime.CompilerServices.Unsafe::Add"),
        ("060084CD", "System.Reflection.MetadataImport::GetDefaultValue"),
    )
    for tok, tgt in required_service:
        check(counts[tok, tgt, "service"] > 0, f"missing CoreLib service for {tok} {tgt}")

    # Every case must enter RuntimePropertyInfo.GetIndexParameters directly from IndexParameters.dll.
    for case in ENTRIES:
        check(user_entries[case] >= len(INPUTS), f"missing user GetIndexParameters enter in {case}")

    # Cache hit check in CacheAndCopy: 3 calls on p, 2 on sl, 1 on se => only 3 GetGetMethod, 1 RuntimeParameterInfo..ctor, 1 EmptyArray..cctor per input.
    cc = by_case["CacheAndCopy"]
    check(cc["060087BF", "enter"] == 3 * len(INPUTS), f"unexpected CacheAndCopy GetGetMethod count: {cc['060087BF', 'enter']}")
    check(cc["06008787", "enter"] == 1 * len(INPUTS), f"unexpected CacheAndCopy param ctor count: {cc['06008787', 'enter']}")
    check(cc["060002F9", "enter"] == 1 * len(INPUTS), f"unexpected CacheAndCopy EmptyArray.cctor count: {cc['060002F9', 'enter']}")

    # Setter fallback check in WriteOnly and InheritedFallback.
    check(by_case["WriteOnly"]["060087C0", "enter"] == 3 * len(INPUTS), "unexpected WriteOnly GetSetMethod count")
    check(by_case["InheritedFallback"]["060087C0", "enter"] == 3 * len(INPUTS), "unexpected InheritedFallback GetSetMethod count")

    # Negative default cache check in MissingAndNegCache: 14 getter calls/input, only 6 MdConstant.GetValue calls/input.
    mc = by_case["MissingAndNegCache"]
    check(mc["0600848E", "enter"] == 6 * len(INPUTS) and mc["060084CD", "service"] == 6 * len(INPUTS),
          f"unexpected MissingAndNegCache default lookup count: {mc['0600848E', 'enter']}")

    print(
        f"audit OK: GetIndexParameters={counts['060087C1', 'System.Reflection.RuntimePropertyInfo::GetIndexParameters', 'enter']} "
        f"(user={sum(user_entries.values())}, abstract_service=0) "
        f"GetGetMethod={counts['060087BF', 'System.Reflection.RuntimePropertyInfo::GetGetMethod', 'enter']} "
        f"GetSetMethod={counts['060087C0', 'System.Reflection.RuntimePropertyInfo::GetSetMethod', 'enter']} "
        f"ParamCtor={counts['06008787', 'System.Reflection.RuntimeParameterInfo::.ctor', 'enter']} "
        f"MdConstant={counts['0600848E', 'System.Reflection.MdConstant::GetValue', 'enter']} "
        f"EmptyInit={counts['060002F9', 'System.Array+EmptyArray`1::.cctor', 'enter']}",
        flush=True,
    )


def verify(folder, args):
    dotnet = args.dotnet.resolve(strict=True)
    fx = dotnet / "shared/Microsoft.NETCore.App" / FX
    check(sha256((fx / "System.Private.CoreLib.dll").read_bytes()).hexdigest() == CORE, "unexpected CoreLib SHA-256")
    oracle, east_blob_offset = prepare(folder, dotnet, args.cases.resolve(strict=True))
    plain = args.plain.resolve(strict=True)
    audit_host = args.audit.resolve(strict=True) if args.audit else None
    images = ["East.dll", "West.dll", fx / "System.Runtime.dll", fx / "System.Private.CoreLib.dll"]
    expected = [f"PASS IndexParameters::{name} {len(INPUTS)}" for name in ENTRIES] + [
        f"NovaCLR priority methods={len(ENTRIES)} rows={len(ENTRIES) * len(INPUTS)} exceptions=0"
    ]

    runs = [("plain", plain, images), ("missing", plain, images[:-1])]
    if audit_host:
        runs.insert(1, ("audit", audit_host, images[::-1]))

    for label, host, modules in runs:
        load = [opt for mod in modules for opt in ("--load", mod)]
        extra = ["raw.tsv", "managed.tsv"] if label == "audit" else []
        rows = invoke(folder, label, host, *load, "IndexParameters.dll", "cases.tsv", *extra, missing=(label == "missing"))
        if label == "missing":
            print(f"missing CoreLib rejected {len(ENTRIES) * len(INPUTS)} rows", flush=True)
            continue
        check(rows == expected, f"{label} mismatch: {rows}")
        print(f"{label} ({'reversed' if label == 'audit' else 'normal'} load): {rows[-1]}", flush=True)

    verify_tampered_recovery(folder, plain, fx, oracle, east_blob_offset)
    if audit_host:
        audit(folder)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", "--native", dest="plain", type=Path, required=True)
    parser.add_argument("--audit", type=Path)
    parser.add_argument("--cases", type=Path, default=DEFAULT_CASES)
    parser.add_argument("--dotnet", type=Path, default=Path("C:/Program Files/dotnet"))
    parser.add_argument("--output", type=Path, help="optional directory for fixture, oracle, and host logs")
    opts = parser.parse_args()
    if opts.output:
        opts.output.mkdir(parents=True, exist_ok=True)
        verify(opts.output.resolve(), opts)
    else:
        with tempfile.TemporaryDirectory(prefix="index-parameters-") as work:
            verify(Path(work), opts)
