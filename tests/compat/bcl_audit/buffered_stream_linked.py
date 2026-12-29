"""TASK-044/054. Audit System.IO.BufferedStream & derived Stream subclasses via original .NET 10.0.14 CoreLib IL.

python -B tests/compat/bcl_audit/buffered_stream_linked.py --hosts HOSTS --runtime FX --out NEW [--baseline FROZEN]
"""
import argparse
from collections import Counter
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

_ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(_ROOT / "tools" / "compat" / "bcl_audit"))

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from linked_events import LinkedFrame
from migration import require
from stream_fixture import caller_arguments, compile_caller
from sync_slots import SYNC_CALLS

ENTRIES = (
    "MemoryLifecycle",
    "DerivedCoalescingAndModes",
    "SpanStackAndPolymorphic",
    "ExactExceptionsAndRecovery",
    "GcRootsLifecycle",
)

# Exact PE-verified Stream/BufferedStream/Type callvirt -> override edges in .NET 10.0.14 CoreLib (69d56e12...).
BS_VIRTUAL_SLOTS = (
    ("06000ACC", "IL_0001", "06000ACD", "06000880", "System.RuntimeType::IsValueTypeImpl"),
    ("0600910E", "IL_0008", "0600910F", "06009217", "System.IO.BufferedStream::CopyTo"),
    ("0600910F", "IL_0008", "06009103", "060091EF", "System.IO.BufferedStream::get_CanRead"),
    ("0600910F", "IL_0010", "06009104", "060091F0", "System.IO.BufferedStream::get_CanWrite"),
    ("0600910F", "IL_003E", "0600913C", "0600920C", "System.IO.BufferedStream::Write"),
    ("0600910F", "IL_0049", "06009135", "06009201", "System.IO.BufferedStream::Read"),
    ("06009114", "IL_0007", "06009105", "060091F1", "System.IO.BufferedStream::get_CanSeek"),
    ("06009114", "IL_000F", "06009107", "060091F2", "System.IO.BufferedStream::get_Length"),
    ("06009114", "IL_0016", "06009108", "060091F3", "System.IO.BufferedStream::get_Position"),
    ("06009116", "IL_0002", "06009117", "060091F5", "System.IO.BufferedStream::Dispose"),
    ("06009136", "IL_001C", "06009135", "06009201", "System.IO.BufferedStream::Read"),
    ("06009137", "IL_000B", "06009135", "06009201", "System.IO.BufferedStream::Read"),
    ("0600913B", "IL_000D", "06009136", "06009202", "System.IO.BufferedStream::Read"),
    ("0600913D", "IL_0029", "0600913C", "0600920C", "System.IO.BufferedStream::Write"),
    ("0600913E", "IL_000D", "0600913C", "0600920C", "System.IO.BufferedStream::Write"),
    ("06009143", "IL_0017", "06009104", "060091F0", "System.IO.BufferedStream::get_CanWrite"),
    ("06009143", "IL_001F", "06009103", "060091EF", "System.IO.BufferedStream::get_CanRead"),
    ("060091E6", "IL_0042", "06009103", "060091EF", "System.IO.BufferedStream::get_CanRead"),
    ("060091E6", "IL_004F", "06009104", "060091F0", "System.IO.BufferedStream::get_CanWrite"),
    ("060091E8", "IL_0006", "06009105", "060091F1", "System.IO.BufferedStream::get_CanSeek"),
    ("060091E9", "IL_0006", "06009103", "060091EF", "System.IO.BufferedStream::get_CanRead"),
    ("060091EA", "IL_0006", "06009104", "060091F0", "System.IO.BufferedStream::get_CanWrite"),
    ("060091EF", "IL_000E", "06009103", "060091EF", "System.IO.BufferedStream::get_CanRead"),
    ("060091F0", "IL_000E", "06009104", "060091F0", "System.IO.BufferedStream::get_CanWrite"),
    ("060091F1", "IL_000E", "06009105", "060091F1", "System.IO.BufferedStream::get_CanSeek"),
    ("060091F2", "IL_001B", "06009107", "060091F2", "System.IO.BufferedStream::get_Length"),
    ("060091F3", "IL_0012", "06009108", "060091F3", "System.IO.BufferedStream::get_Position"),
    ("060091F4", "IL_0010", "06009133", "06009215", "System.IO.BufferedStream::Seek"),
    ("060091F5", "IL_000C", "06009119", "060091F7", "System.IO.BufferedStream::Flush"),
    ("060091F7", "IL_002A", "06009105", "060091F1", "System.IO.BufferedStream::get_CanSeek"),
    ("060091F7", "IL_003D", "06009104", "060091F0", "System.IO.BufferedStream::get_CanWrite"),
    ("060091F7", "IL_004A", "06009119", "060091F7", "System.IO.BufferedStream::Flush"),
    ("060091F7", "IL_0056", "06009104", "060091F0", "System.IO.BufferedStream::get_CanWrite"),
    ("060091F7", "IL_0063", "06009119", "060091F7", "System.IO.BufferedStream::Flush"),
    ("060091FA", "IL_0024", "06009133", "06009215", "System.IO.BufferedStream::Seek"),
    ("060091FB", "IL_0025", "06009105", "060091F1", "System.IO.BufferedStream::get_CanSeek"),
    ("060091FC", "IL_0013", "0600913C", "0600920C", "System.IO.BufferedStream::Write"),
    ("060091FC", "IL_0025", "06009119", "060091F7", "System.IO.BufferedStream::Flush"),
    ("06009201", "IL_0065", "06009135", "06009201", "System.IO.BufferedStream::Read"),
    ("06009201", "IL_0087", "06009135", "06009201", "System.IO.BufferedStream::Read"),
    ("06009202", "IL_0063", "06009136", "06009202", "System.IO.BufferedStream::Read"),
    ("06009202", "IL_0085", "06009135", "06009201", "System.IO.BufferedStream::Read"),
    ("06009209", "IL_0035", "06009135", "06009201", "System.IO.BufferedStream::Read"),
    ("0600920C", "IL_0070", "0600913C", "0600920C", "System.IO.BufferedStream::Write"),
    ("0600920C", "IL_00D1", "0600913C", "0600920C", "System.IO.BufferedStream::Write"),
    ("0600920C", "IL_00F1", "0600913C", "0600920C", "System.IO.BufferedStream::Write"),
    ("0600920C", "IL_0106", "0600913C", "0600920C", "System.IO.BufferedStream::Write"),
    ("0600920D", "IL_007B", "0600913C", "0600920C", "System.IO.BufferedStream::Write"),
    ("0600920D", "IL_00E4", "0600913C", "0600920C", "System.IO.BufferedStream::Write"),
    ("0600920D", "IL_0104", "0600913C", "0600920C", "System.IO.BufferedStream::Write"),
    ("0600920D", "IL_0117", "0600913D", "0600920D", "System.IO.BufferedStream::Write"),
    ("06009214", "IL_0043", "0600913C", "0600920C", "System.IO.BufferedStream::Write"),
    ("06009215", "IL_0023", "06009133", "06009215", "System.IO.BufferedStream::Seek"),
    ("06009215", "IL_0050", "06009108", "060091F3", "System.IO.BufferedStream::get_Position"),
    ("06009215", "IL_005E", "06009133", "06009215", "System.IO.BufferedStream::Seek"),
    ("06009215", "IL_009B", "06009133", "06009215", "System.IO.BufferedStream::Seek"),
    ("06009216", "IL_0020", "06009119", "060091F7", "System.IO.BufferedStream::Flush"),
    ("06009216", "IL_002C", "06009134", "06009216", "System.IO.BufferedStream::SetLength"),
    ("06009217", "IL_0033", "0600913C", "0600920C", "System.IO.BufferedStream::Write"),
    ("06009217", "IL_0061", "0600910F", "06009217", "System.IO.BufferedStream::CopyTo"),
)

VIRTUAL_CALLS = SYNC_CALLS | frozenset(
    (CORE, caller, pc, slot, CORE, target, name)
    for caller, pc, slot, target, name in BS_VIRTUAL_SLOTS
)

REQUIRED_CORELIB_METHODS = {
    "System.IO.BufferedStream::.ctor",
    "System.IO.BufferedStream::get_UnderlyingStream",
    "System.IO.BufferedStream::get_BufferSize",
    "System.IO.BufferedStream::get_CanRead",
    "System.IO.BufferedStream::get_CanWrite",
    "System.IO.BufferedStream::get_CanSeek",
    "System.IO.BufferedStream::get_Length",
    "System.IO.BufferedStream::get_Position",
    "System.IO.BufferedStream::set_Position",
    "System.IO.BufferedStream::Flush",
    "System.IO.BufferedStream::FlushWrite",
    "System.IO.BufferedStream::FlushRead",
    "System.IO.BufferedStream::ClearReadBufferBeforeWrite",
    "System.IO.BufferedStream::EnsureBufferAllocated",
    "System.IO.BufferedStream::EnsureNotClosed",
    "System.IO.BufferedStream::Read",
    "System.IO.BufferedStream::Write",
    "System.IO.BufferedStream::ReadByte",
    "System.IO.BufferedStream::WriteByte",
    "System.IO.BufferedStream::Seek",
    "System.IO.BufferedStream::SetLength",
    "System.IO.BufferedStream::CopyTo",
    "System.IO.BufferedStream::Dispose",
    "System.IO.Stream::Dispose",
    "System.IO.Stream::Close",
    "System.IO.Stream::CopyTo",
    "System.IO.Stream::ReadExactly",
    "System.IO.Stream::ReadAtLeast",
    "System.IO.Stream::ReadAtLeastCore",
}


def reference(out, caller):
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                          check=True, capture_output=True, timeout=120)
    (out / "oracle.tsv").write_bytes(proc.stdout)
    rows = [line.split("\t") for line in proc.stdout.decode().splitlines()]
    require([r[1] for r in rows] == list(ENTRIES) and all(r[0] == "Entry" and len(r) == 7 for r in rows),
            f"unexpected oracle rows: {rows}")
    expected = {r[1]: tuple(map(int, r[2:])) for r in rows}
    require(all(min(v) >= 0 for v in expected.values()), f"negative sentinel in oracle: {expected}")
    return expected


def check_audit(result, expected):
    values, dispatch, frames = result
    for name, row in expected.items():
        for x, v in zip(INPUTS, row, strict=True):
            got = values[name, x]
            require(got == (v, 0), f"mismatch {name}({x}): got={got} expected=({v}, 0)")

    # Zero legacy BufferedStream (100E2) on framework runs!
    legacy_bs = [
        r for r in dispatch
        if r[2] == "100E2" and (r[0].startswith("System.IO.BufferedStream::") or r[3] in ("000014B4", "000014B5"))
    ]
    require(not legacy_bs, f"unexpected legacy BufferedStream dispatch: {legacy_bs[:5]}")

    entered = Counter()
    callbacks = Counter()
    throws = Counter()
    for root in frames:
        if not isinstance(root, LinkedFrame):
            continue
        for ev in root.events():
            if ev.event == "enter" and ev.row[5] == CORE:
                entered[ev.row[7]] += 1
            elif ev.event in ("callback", "callback-return", "callback-unwind"):
                callbacks[(ev.event, ev.row[7])] += 1
            elif ev.event == "throw" and ev.row[5] == CORE:
                throws[ev.row[7]] += 1

    missing = REQUIRED_CORELIB_METHODS - set(entered)
    require(not missing, f"missing CoreLib IL methods in audit trace: {sorted(missing)}")
    require(any(ev == "callback" and nm.startswith("TrackingStream::") for ev, nm in callbacks),
            "missing TrackingStream callback events")
    require(any(ev == "callback-unwind" and nm == "TrackingStream::Flush" for ev, nm in callbacks),
            "missing TrackingStream::Flush callback-unwind during BufferedStream.Dispose(bool)")
    require(any(ev == "callback" and nm == "SpanTrackingStream::Read" for ev, nm in callbacks),
            "missing SpanTrackingStream::Read direct span callback")
    require(any(ev == "callback" and nm == "SpanTrackingStream::Write" for ev, nm in callbacks),
            "missing SpanTrackingStream::Write direct span callback")
    require(len(throws) >= 5, f"expected CoreLib throw events, got {dict(throws)}")
    return entered, callbacks, throws


def mutate_buffer_size_signature(caller_bytes: bytes) -> bytes:
    """Tamper BufferedStream::get_BufferSize MemberRef signature blob in caller DLL (20 00 08 -> 20 00 0A)."""
    # Find MemberRef sig for get_BufferSize: length=3, 0x20, 0x00, 0x08 -> change to 0x20, 0x00, 0x0A
    # Parse PE MemberRef table precisely so we mutate ONLY BufferedStream::get_BufferSize!
    buf = bytearray(caller_bytes)
    pe = struct.unpack_from("<I", buf, 0x3C)[0]
    nsec = struct.unpack_from("<H", buf, pe + 6)[0]
    optsz = struct.unpack_from("<H", buf, pe + 20)[0]
    optoff = pe + 24
    magic = struct.unpack_from("<H", buf, optoff)[0]
    dd = optoff + (112 if magic == 0x20B else 96)
    cli_rva = struct.unpack_from("<I", buf, dd + 14 * 8)[0]
    secs = []
    for i in range(nsec):
        o = optoff + optsz + i * 40
        vs, vr, rs, rp = struct.unpack_from("<IIII", buf, o + 8)
        secs.append((vr, max(vs, rs), rp))
    def r2o(rva):
        for vr, sz, rp in secs:
            if vr <= rva < vr + sz:
                return rp + (rva - vr)
        raise ValueError(hex(rva))
    cli = r2o(cli_rva)
    md = r2o(struct.unpack_from("<I", buf, cli + 8)[0])
    vlen = struct.unpack_from("<I", buf, md + 12)[0]
    nst = struct.unpack_from("<H", buf, md + 16 + vlen + 2)[0]
    p = md + 16 + vlen + 4
    st = {}
    for _ in range(nst):
        off, sz = struct.unpack_from("<II", buf, p); p += 8
        end = buf.index(0, p); nm = buf[p:end].decode("ascii"); p = (end + 4) & ~3
        st[nm] = (md + off, sz)
    str_off = st["#Strings"][0]
    blob_off = st["#Blob"][0]
    t_off = st["#~"][0]
    def gstr(idx):
        return bytes(buf[str_off + idx:buf.index(0, str_off + idx)]).decode("utf-8")
    hs = buf[t_off + 6]
    valid = struct.unpack_from("<Q", buf, t_off + 8)[0]
    tp = t_off + 24
    counts = {}
    for i in range(64):
        if (valid >> i) & 1:
            counts[i] = struct.unpack_from("<I", buf, tp)[0]; tp += 4
        else:
            counts[i] = 0
    ssz = 4 if (hs & 1) else 2
    gsz = 4 if (hs & 2) else 2
    bsz = 4 if (hs & 4) else 2
    def tidx(t): return 4 if counts[t] >= 65536 else 2
    def cidx(ts, bits): return 4 if max(counts[t] for t in ts) >= (1 << (16 - bits)) else 2
    schemas = {
        0: [2, ssz, gsz, gsz, gsz],
        1: [cidx([0, 26, 35, 1], 2), ssz, ssz],
        2: [4, ssz, ssz, cidx([2, 1, 27], 2), tidx(4), tidx(6)],
        4: [2, ssz, bsz],
        6: [4, 2, 2, ssz, bsz, tidx(8)],
        8: [2, 2, ssz],
        9: [tidx(2), cidx([2, 1, 27], 2)],
        10: [cidx([2, 1, 26, 6, 27], 3), ssz, bsz],
    }
    toffs = {}
    for i in range(11):
        if counts[i]:
            toffs[i] = tp
            tp += counts[i] * sum(schemas[i])
    def cell(t, r, c):
        s = schemas[t]
        o = toffs[t] + (r - 1) * sum(s) + sum(s[:c])
        return struct.unpack_from("<I" if s[c] == 4 else "<H", buf, o)[0]
    bs_tr = None
    for r in range(1, counts[1] + 1):
        if gstr(cell(1, r, 1)) == "BufferedStream" and gstr(cell(1, r, 2)) == "System.IO":
            bs_tr = r
            break
    require(bs_tr is not None, "BufferedStream TypeRef not found in caller")
    mutated = False
    for r in range(1, counts[10] + 1):
        parent = cell(10, r, 0)
        if (parent & 7) == 1 and (parent >> 3) == bs_tr and gstr(cell(10, r, 1)) == "get_BufferSize":
            bidx = cell(10, r, 2)
            bo = blob_off + bidx
            require(buf[bo:bo + 4] == bytes([3, 0x20, 0x00, 0x08]), f"unexpected get_BufferSize blob {list(buf[bo:bo+4])}")
            buf[bo + 3] = 0x0A  # corrupt int32 return -> int64 return
            mutated = True
            break
    require(mutated, "failed to locate BufferedStream::get_BufferSize MemberRef")
    return bytes(buf)


def mutate_ensure_not_closed(core_bytes: bytes) -> bytes:
    """Tamper a single instruction inside System.IO.BufferedStream::EnsureNotClosed in CoreLib copy."""
    # EnsureNotClosed: 02 7B 66 1D 00 04 2D 06 14 28 86 24 00 06 2A
    old = bytes.fromhex("027B661D00042D061428862400062A")
    new_bad = bytes.fromhex("027B661D00042D060128862400062A")  # ldnull -> break (rejected at verify!)
    require(core_bytes.count(old) == 1, f"ambiguous EnsureNotClosed IL count={core_bytes.count(old)}")
    return core_bytes.replace(old, new_bad, 1)


def verify(hosts, runtime, out, baseline, caller, source):
    require(not out.is_relative_to(runtime), "choose a separate output directory")
    out.mkdir(parents=True, exist_ok=True)
    images = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in images), "framework drift")
    if caller is None:
        caller = compile_caller(out, "BufferedStreamCases", source)

    inputs = {p: digest(p) for p in (caller, *images, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe")}
    (out / "inputs.sha256").write_text("".join(f"{sha}  {p.name}\n" for p, sha in inputs.items()), encoding="ascii")
    expected = reference(out, caller)

    # Optional baseline failure reproduction on unmodified frozen hosts.
    if baseline is not None:
        base_vals, _, _ = capture(baseline, images, out, caller, "baseline_frozen",
                                  ("DerivedCoalescingAndModes", "SpanStackAndPolymorphic", "GcRootsLifecycle"),
                                  expected, virtual_calls=VIRTUAL_CALLS)
        require(all(code != 0 for _, code in base_vals.values()),
                f"expected baseline failure on frozen hosts, got {base_vals}")
        print(f"BASELINE REPRO OK on {baseline.name}: 15/15 failed as expected")

    def run(label, fx, methods=ENTRIES, dll=caller):
        return capture(hosts, fx, out, dll, label, methods, expected, virtual_calls=VIRTUAL_CALLS)

    # 1. Forward load order ([System.Runtime, System.Private.CoreLib])
    forward = run("forward", images)
    entered, callbacks, throws = check_audit(forward, expected)

    # 2. Reverse load order ([System.Private.CoreLib, System.Runtime])
    reverse = run("reverse", list(reversed(images)))
    require(reverse == forward, "reverse load order drift")

    # 3. Missing CoreLib refusal ([System.Runtime] only) -> status 5, 0 frames, 0 fallback!
    m_vals, m_disp, m_frames = run("missing_core", [images[0]], ("MemoryLifecycle", "DerivedCoalescingAndModes"))
    require(not m_disp and not m_frames and all(code == 5 for _, code in m_vals.values()),
            f"missing_core must fail with status=5 and 0 fallback: vals={m_vals} disp={len(m_disp)} frames={len(m_frames)}")

    # 4. Tampered CoreLib refusal -> status 5, 0 frames, 0 fallback!
    core_bytes = images[1].read_bytes()
    with tempfile.TemporaryDirectory(dir=out) as work:
        bad_core = Path(work) / images[1].name
        bad_core.write_bytes(mutate_ensure_not_closed(core_bytes))
        bc_vals, bc_disp, bc_frames = run("bad_core", [images[0], bad_core], ("MemoryLifecycle",))
        require(not bc_disp and not bc_frames and all(code == 5 for _, code in bc_vals.values()),
                f"bad_core must fail with status=5 and 0 fallback: vals={bc_vals}")

        # 5. Tampered caller BufferedStream MemberRef signature refusal -> status 5, 0 fallback!
        bad_caller = Path(work) / caller.name
        bad_caller.write_bytes(mutate_buffer_size_signature(caller.read_bytes()))
        bs_vals, bs_disp, bs_frames = run("bad_sig", images, ("MemoryLifecycle",), dll=bad_caller)
        require(not bs_disp and not bs_frames and all(code == 5 for _, code in bs_vals.values()),
                f"bad_sig must fail with status=5 and 0 fallback: vals={bs_vals}")

    # 6. Bare-load standalone compatibility ([]) on MemoryLifecycle (uses legacy BufferedStreams!)
    # Note: MemoryLifecycle uses CopyTo(BufferedStream) & MemoryStream/BufferedStream standard ops.
    bare_vals, _, bare_frames = run("bare_load", [], ("MemoryLifecycle",))
    require(not bare_frames and all(bare_vals["MemoryLifecycle", x] == (v, 0)
            for x, v in zip(INPUTS, expected["MemoryLifecycle"], strict=True)),
            f"bare_load standalone regression on MemoryLifecycle: {bare_vals}")

    # 7. Recovery run after refusals -> byte-identical to forward!
    restored = run("restored", images)
    require(restored == forward, "restored recovery drift")
    require(all(digest(p) == sha for p, sha in inputs.items()), "input drift")

    print(
        f"PASS {len(expected) * len(INPUTS)} oracle rows (forward=reverse=restored, dual-host byte-identical), "
        f"{len(entered)} distinct CoreLib methods ({sum(entered.values())} calls), "
        f"{sum(v for (e,_),v in callbacks.items() if e=='callback')} derived Stream callbacks, "
        f"{sum(throws.values())} CoreLib throws, missing_core/bad_core/bad_sig refused, bare_load preserved"
    )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--baseline", type=Path, default=None)
    caller_arguments(parser, "BufferedStreamCases")
    args = parser.parse_args()
    verify(
        args.hosts.resolve(),
        args.runtime.resolve(),
        args.out.resolve(),
        args.baseline.resolve() if args.baseline else None,
        args.caller.resolve() if args.caller else None,
        args.source.resolve(),
    )
