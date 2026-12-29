"""Audit closed System.IO.StringReader / TextReader calls against x64 .NET 10.0.14 and both hosts."""
import argparse
from collections import Counter
from pathlib import Path

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from joint_pe import Image
from list_add_linked import reference
from migration import require


SR_CTOR = "060095BE"
SR_CLOSE = "060095BF"
SR_DISPOSE_BOOL = "060095C0"
SR_PEEK = "060095C1"
SR_READ_CHAR = "060095C2"
SR_READ_BUF = "060095C3"
SR_READ_SPAN = "060095C4"
SR_READ_BLOCK_SPAN = "060095C5"
SR_READ_TO_END = "060095C6"
SR_READ_LINE = "060095C7"
SR_THROW_CLOSED = "060095D0"
TR_CLOSE = "060095ED"
TR_DISPOSE = "060095EE"
TR_READ_BLOCK_BUF = "060095F5"

ENTRY_TOKENS = frozenset({
    SR_CTOR, SR_CLOSE, SR_PEEK, SR_READ_CHAR, SR_READ_BUF, SR_READ_SPAN,
    SR_READ_BLOCK_SPAN, SR_READ_TO_END, SR_READ_LINE, TR_DISPOSE, TR_READ_BLOCK_BUF,
})

VIRTUAL_CALLS = frozenset({
    (CORE, "060095BF", "IL_0002", "060095EF", CORE, "060095C0", "System.IO.StringReader::Dispose"),
    (CORE, "060095ED", "IL_0002", "060095EF", CORE, "060095C0", "System.IO.StringReader::Dispose"),
    (CORE, "060095EE", "IL_0002", "060095EF", CORE, "060095C0", "System.IO.StringReader::Dispose"),
    (CORE, "060095C5", "IL_0002", "060095F3", CORE, "060095C4", "System.IO.StringReader::Read"),
    (CORE, "060095F5", "IL_000B", "060095F2", CORE, "060095C3", "System.IO.StringReader::Read"),
    (CORE, "06008170", "IL_000A", "06000B0D", CORE, "060008C0", "System.RuntimeType::get_TypeHandle"),
})

CASES = (
    "PeekAndReadChars",
    "ReadLineEndings",
    "ReadToEndBehavior",
    "ReadBufferAndBlock",
    "ReadSpanAndBlockSpan",
    "PolymorphicTextReaderAndUsing",
    "NullAndSyncInterop",
    "ExceptionsAndPrecedence",
    "GcRootLifecycle",
)

PURE_SR_CASES = tuple(c for c in CASES if c != "NullAndSyncInterop")


def run_verified(hosts, fx, out, caller, group, oracle):
    values, trace, frames = capture(hosts, fx, out, caller, group, tuple(oracle), oracle,
                                    virtual_calls=VIRTUAL_CALLS)
    for name, expected in oracle.items():
        for x, want in zip(INPUTS, expected, strict=True):
            require(values[name, x] == (want, 0), f"{group} {name} {x} {values[name, x]} != {want}")
    return trace, frames


def legacy_io_records(trace):
    return Counter(r[0] for r in trace if r[2] == "100E2")


def audit(image, caller_hash, trace, frames):
    # Pure StringReader entries must never fall back to legacy native 100E2.
    legacy = legacy_io_records(trace)
    for name in PURE_SR_CASES:
        require(not legacy["Entry::" + name], f"unexpected legacy 100E2 on {name}: {legacy['Entry::' + name]}")
    require(legacy["Entry::NullAndSyncInterop"] > 0, "expected legacy 100E2 on TextReader.Null/Synchronized")

    selected = [f for f in frames if f.row[6] in ENTRY_TOKENS]
    require(selected, "no CoreLib StringReader frames recorded")
    seen_entries = Counter()
    seen_nested = Counter()
    seen_services = Counter()
    seen_throws = Counter()
    exits = []
    for f in selected:
        root, source, method, pc, operand, target, token, full = f.row
        require(source == caller_hash and target == CORE, f"unexpected StringReader source/target {f.row}")
        seen_entries[token] += 1
        exits.append((full, pc, "20001" if f.outcome == "unwind" else "20000", token, root, method))
        nested = list(f.events())[1:-1]
        require(all(e.row[1] == CORE and e.row[5] == CORE for e in nested), f"foreign nested edge in {f.row}")
        for e in nested:
            if e.event == "enter":
                seen_nested[e.row[6]] += 1
            elif e.event == "service":
                seen_services[e.row[6]] += 1
            elif e.event == "throw":
                seen_throws[e.row[2]] += 1

    # Every single sync entrypoint token must have executed original CoreLib IL.
    missing_entries = ENTRY_TOKENS - set(seen_entries)
    require(not missing_entries, f"missing CoreLib StringReader entrypoints: {sorted(missing_entries)}")

    # Verify key nested CoreLib IL helpers were executed (not short-circuited in C++).
    for tok, label in (
        (SR_DISPOSE_BOOL, "StringReader.Dispose(bool)"),
        (SR_THROW_CLOSED, "StringReader.ThrowObjectDisposedException_ReaderClosed"),
        ("060095EC", "TextReader..ctor"),
        ("060009B7", "String.CopyTo"),
        ("06000A43", "String.Substring(int)"),
        ("06000A44", "String.Substring(int,int)"),
        ("06000A46", "String.InternalSubString"),
        ("0600194E", "MemoryExtensions.AsSpan(string,int)"),
        ("06001951", "MemoryExtensions.AsSpan(string,int,int)"),
        ("060019B3", "MemoryExtensions.IndexOfAny"),
        ("06001EDB", "SpanHelpers.IndexOfAnyValueType(1)"),
        ("06001EDD", "SpanHelpers.IndexOfAnyValueType(2)"),
        ("06001EDE", "SpanHelpers.NonPackedIndexOfAnyValueType"),
        ("060005E8", "GC.SuppressFinalize"),
        ("06000C99", "ArgumentNullException.ThrowIfNull"),
        ("06000CB1", "ArgumentOutOfRangeException.ThrowIfNegative"),
        ("06000CA8", "ArgumentOutOfRangeException.ThrowNegative"),
        ("060020C5", "SR.get_Argument_InvalidOffLen"),
        ("0600217A", "SR.get_ArgumentOutOfRange_Generic_MustBeNonNegative"),
        ("060022DC", "SR.get_ObjectDisposed_ReaderClosed"),
    ):
        require(seen_nested[tok] > 0, f"missing nested CoreLib IL call to {label} ({tok})")

    # Verify CoreLib throw sites across all four exception families.
    for tok, label in (
        (SR_THROW_CLOSED, "ObjectDisposedException"),
        (SR_READ_BUF, "ArgumentException"),
        ("06002473", "ThrowHelper.ThrowArgumentNullException"),
        ("06000C9D", "ArgumentNullException.Throw"),
        ("06000CA8", "ArgumentOutOfRangeException.ThrowNegative"),
    ):
        require(seen_throws[tok] > 0, f"missing CoreLib throw from {label} ({tok})")

    # Pair 20000/20001 exit trace rows against audited frames.
    traced_exits = [tuple(r) for r in trace if r[2] in ("20000", "20001") and r[3] in ENTRY_TOKENS]
    require(traced_exits == exits, f"unpaired StringReader exit traces: {len(traced_exits)} vs {len(exits)}")

    return len(selected), dict(seen_entries)


def mutate_core_readline_il(core_path, out):
    core = Image(core_path, CORE)
    try:
        rva = core.row(6, int(SR_READ_LINE[2:], 16))[0]
        pos = core.offset(rva)
        head = core.data[pos]
        start = pos + 1 if (head & 3) == 2 else pos + 4 * (core.u16(pos) >> 12)
        require(core.data[start] == 0x02, f"unexpected ReadLine first opcode: {core.data[start]:02x}")
        data = bytearray(core.data)
        data[start] = 0x00  # ldarg.0 -> nop (breaks stack verification in CoreLib ReadLine)
    finally:
        core.close()
    changed = out / "bad_core" / core_path.name
    changed.parent.mkdir(parents=True)
    changed.write_bytes(data)
    return changed


def mutate_readbuf_memberref_sig(image, out, caller):
    # Find MemberRef for Read(char[], int, int) (sig: 20 03 08 1d 03 08 08) and mutate count 0x08 -> 0x09 (UInt32).
    blob_base = image.streams["#Blob"][0]
    data = bytearray(image.data)
    target_blob = bytes([7, 0x20, 0x03, 0x08, 0x1D, 0x03, 0x08, 0x08])
    patched_offsets = set()
    for row in range(1, image.counts[10] + 1):
        parent, name_idx, sig_idx = image.row(10, row)
        if (parent & 7) != 1 or image.string(name_idx) != "Read":
            continue
        tr_row = parent >> 3
        _, tr_name, tr_ns = image.row(1, tr_row)
        if image.string(tr_ns) == "System.IO" and image.string(tr_name) in ("StringReader", "TextReader"):
            at = blob_base + sig_idx
            if data[at:at + 8] == target_blob:
                data[at + 7] = 0x09
                patched_offsets.add(at)
    require(len(patched_offsets) == 1, f"expected 1 Read(char[],int,int) blob, found {len(patched_offsets)}")
    changed = out / "bad_sig" / caller.name
    changed.parent.mkdir(parents=True)
    changed.write_bytes(data)
    return changed


def verify(hosts, runtime, out, source, baseline=None):
    out.mkdir(parents=True)
    loads = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in loads), "unexpected framework images")
    caller, rows = reference(out, "StringReaderCases", source.read_text(encoding="utf-8"), CASES)
    caller_hash = digest(caller)

    # Verify .NET 10 oracle actually hit all exception & GC root bits.
    for x, v in zip(INPUTS, rows["ExceptionsAndPrecedence"], strict=True):
        want = (8191 * 7 + x) & 0xFFFFFFFF
        require((v & 0xFFFFFFFF) == want, f"ExceptionsAndPrecedence oracle mismatch {x}: {v}")
    for x, v in zip(INPUTS, rows["GcRootLifecycle"], strict=True):
        c1 = ord("A") + ((x & 0xFFFFFFFF) % 26)
        want = (15 * 31 + c1 + 4 * 7) & 0xFFFFFFFF
        require((v & 0xFFFFFFFF) == want, f"GcRootLifecycle oracle mismatch {x}: {v}")

    if baseline:
        b_cases = ("GcRootLifecycle", "ExceptionsAndPrecedence", "PeekAndReadChars")
        actual, trace, frames = capture(baseline, loads, out, caller, "baseline", b_cases, rows)
        require(not any(f.row[6] in ENTRY_TOKENS for f in frames),
                "baseline unexpectedly executed CoreLib StringReader IL")
        require(actual["GcRootLifecycle", 0] != (rows["GcRootLifecycle"][0], 0),
                "baseline did not reproduce GcRootLifecycle bug")
        require(actual["ExceptionsAndPrecedence", 0] != (rows["ExceptionsAndPrecedence"][0], 0),
                "baseline did not reproduce ExceptionsAndPrecedence bug")
        require(legacy_io_records(trace)["Entry::PeekAndReadChars"] > 0,
                "baseline did not dispatch legacy 100E2")

    image = Image(caller, caller_hash)
    try:
        frame_count = 0
        for label, fx in (("forward", loads), ("reverse", loads[::-1])):
            trace, frames = run_verified(hosts, fx, out, caller, label, rows)
            frame_count, _ = audit(image, caller_hash, trace, frames)

        # Negative 1: System.Runtime without CoreLib (partial framework) -> refuse status=5, 0 frames, 0 legacy.
        actual, trace, frames = capture(hosts, [loads[0]], out, caller, "missing_core",
                                        ("PeekAndReadChars", "ReadLineEndings"), rows,
                                        virtual_calls=VIRTUAL_CALLS)
        require(not frames and not legacy_io_records(trace) and
                all(actual[n, x][1] == 5 for n in ("PeekAndReadChars", "ReadLineEndings") for x in INPUTS),
                f"partial framework missing CoreLib was not cleanly refused: {actual}")

        # Negative 2: Tampered CoreLib ReadLine IL -> refuse status=5, 0 frames, 0 legacy.
        bad_core = mutate_core_readline_il(loads[1], out)
        actual, trace, frames = capture(hosts, [loads[0], bad_core], out, caller, "bad_core",
                                        ("PeekAndReadChars", "ReadLineEndings"), rows,
                                        virtual_calls=VIRTUAL_CALLS)
        require(not frames and not legacy_io_records(trace) and
                all(actual[n, x][1] == 5 for n in ("PeekAndReadChars", "ReadLineEndings") for x in INPUTS),
                f"tampered CoreLib StringReader IL was accepted or fell back: {actual}")

        # Negative 3: Tampered caller MemberRef signature -> refuse affected entry + same-context recovery!
        bad_sig = mutate_readbuf_memberref_sig(image, out, caller)
        actual, trace, frames = capture(hosts, loads, out, bad_sig, "bad_sig",
                                        ("ReadBufferAndBlock", "PeekAndReadChars"), rows,
                                        virtual_calls=VIRTUAL_CALLS)
        require(all(actual["ReadBufferAndBlock", x][1] == 5 for x in INPUTS),
                f"tampered Read(char[],int,int) signature was accepted: {actual}")
        require(all(actual["PeekAndReadChars", x] == (rows["PeekAndReadChars"][i], 0)
                    for i, x in enumerate(INPUTS)),
                "same-context recovery after bad_sig refusal failed")
        require(any(f.row[6] == SR_PEEK for f in frames) and not legacy_io_records(trace),
                "same-context recovery did not execute CoreLib StringReader IL")
    finally:
        image.close()

    # Bare-load standalone mode (neither CoreLib nor System.Runtime): legacy fallback stays intact.
    bare_cases = (
        "PeekAndReadChars",
        "ReadLineEndings",
        "ReadToEndBehavior",
        "ReadBufferAndBlock",
        "ReadSpanAndBlockSpan",
        "NullAndSyncInterop",
    )
    actual, trace, frames = capture(hosts, [], out, caller, "bare_load", bare_cases, rows,
                                    virtual_calls=VIRTUAL_CALLS)
    require(not frames, "bare-load emitted CoreLib frames")
    for name in bare_cases:
        for i, x in enumerate(INPUTS):
            require(actual[name, x] == (rows[name][i], 0), f"bare-load {name} {x} regressed: {actual[name, x]}")
    require(all(legacy_io_records(trace)["Entry::" + n] > 0 for n in bare_cases),
            f"bare-load did not use legacy 100E2: {legacy_io_records(trace)}")

    print(f"PASS per order {len(CASES) * len(INPUTS)} values, {len(ENTRY_TOKENS)} CoreLib entrypoints, "
          f"{frame_count} CoreLib StringReader/TextReader frames, GC roots, exact exceptions, "
          f"missing-CoreLib/tampered-CoreLib/bad-sig refusals & same-context recovery, bare-load preserved")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("StringReaderCases.cs.in"))
    parser.add_argument("--baseline", type=Path)
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(),
           args.source.resolve(), args.baseline.resolve() if args.baseline else None)
