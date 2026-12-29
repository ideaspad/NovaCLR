"""Audit closed System.IO.StringWriter / TextWriter calls against x64 .NET 10.0.14 and both hosts."""
import argparse
from collections import Counter
from pathlib import Path

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from joint_pe import Image
from list_add_linked import reference
from migration import require


SW_CTOR_DEFAULT = "060095D1"
SW_CTOR_PROVIDER = "060095D2"
SW_CTOR_BUILDER = "060095D3"
SW_CTOR_BUILDER_PROVIDER = "060095D4"
SW_CLOSE = "060095D5"
SW_DISPOSE_BOOL = "060095D6"
SW_GET_BUILDER = "060095D8"
SW_WRITE_CHAR = "060095D9"
SW_WRITE_RANGE = "060095DA"
SW_WRITE_SPAN = "060095DB"
SW_WRITE_STRING = "060095DC"
SW_WRITE_BUILDER = "060095DD"
SW_WRITE_LINE_SPAN = "060095DE"
SW_WRITE_LINE_BUILDER = "060095DF"
SW_TO_STRING = "060095EB"
TW_CCTOR = "06009663"
TW_GET_PROVIDER = "06009620"
TW_DISPOSE = "06009623"
TW_FLUSH = "06009625"
TW_GET_NEWLINE = "06009627"
TW_SET_NEWLINE = "06009628"
TW_WRITE_ARRAY = "0600962A"
TW_WRITE_LINE_EMPTY = "0600963D"
TW_WRITE_LINE_CHAR = "0600963E"
TW_WRITE_LINE_ARRAY = "0600963F"
TW_WRITE_LINE_RANGE = "06009640"
TW_WRITE_LINE_STRING = "0600964A"

ENTRY_TOKENS = frozenset({
    SW_CTOR_DEFAULT, SW_CTOR_PROVIDER, SW_CTOR_BUILDER, SW_CTOR_BUILDER_PROVIDER,
    SW_CLOSE, SW_GET_BUILDER, SW_TO_STRING,
    SW_WRITE_CHAR, SW_WRITE_RANGE, SW_WRITE_SPAN, SW_WRITE_STRING, SW_WRITE_BUILDER,
    SW_WRITE_LINE_SPAN, SW_WRITE_LINE_BUILDER,
    TW_GET_PROVIDER, TW_DISPOSE, TW_FLUSH, TW_GET_NEWLINE, TW_SET_NEWLINE,
    TW_WRITE_ARRAY, TW_WRITE_LINE_EMPTY, TW_WRITE_LINE_CHAR, TW_WRITE_LINE_ARRAY,
    TW_WRITE_LINE_RANGE, TW_WRITE_LINE_STRING,
})

VIRTUAL_CALLS = frozenset({
    (CORE, "060095D5", "IL_0002", "06009622", CORE, "060095D6", "System.IO.StringWriter::Dispose"),
    (CORE, "06009623", "IL_0002", "06009622", CORE, "060095D6", "System.IO.StringWriter::Dispose"),
    (CORE, "060095EB", "IL_0006", "060006EF", CORE, "060047E2", "System.Text.StringBuilder::ToString"),
    (CORE, "0600962A", "IL_0009", "0600962B", CORE, "060095DA", "System.IO.StringWriter::Write"),
    (CORE, "0600963E", "IL_0002", "06009629", CORE, "060095D9", "System.IO.StringWriter::Write"),
    (CORE, "06009640", "IL_0004", "0600962B", CORE, "060095DA", "System.IO.StringWriter::Write"),
    (CORE, "0600964A", "IL_0005", "06009635", CORE, "060095DC", "System.IO.StringWriter::Write"),
    (CORE, "0600964A", "IL_0011", "06009635", CORE, "060095DC", "System.IO.StringWriter::Write"),
    (CORE, "06000ACC", "IL_0001", "06000ACD", CORE, "06000880", "System.RuntimeType::IsValueTypeImpl"),
    (CORE, "06000615", "IL_0017", "06000B0D", CORE, "060008C0", "System.RuntimeType::get_TypeHandle"),
    (CORE, "060080FA", "IL_001C", "060007C3", CORE, "060007C5",
     "System.RuntimeFieldInfoStub::System.IRuntimeFieldInfo.get_Value"),
    (CORE, "0600812F", "IL_000B", "06000B0D", CORE, "060008C0", "System.RuntimeType::get_TypeHandle"),
    (CORE, "06008170", "IL_000A", "06000B0D", CORE, "060008C0", "System.RuntimeType::get_TypeHandle"),
})

CASES = (
    "ConstructorsAndIdentity",
    "WriteOverloads",
    "WriteLineAndNewLine",
    "CloseDisposeFlushAndUsing",
    "PolymorphicTextWriter",
    "NullAndSyncInterop",
    "ExceptionsAndPrecedence",
    "GcRootLifecycle",
)

PURE_SW_CASES = tuple(c for c in CASES if c != "NullAndSyncInterop")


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
    # Pure StringWriter entries must never fall back to legacy native 100E2.
    legacy = legacy_io_records(trace)
    for name in PURE_SW_CASES:
        require(not legacy["Entry::" + name], f"unexpected legacy 100E2 on {name}: {legacy['Entry::' + name]}")
    require(legacy["Entry::NullAndSyncInterop"] > 0, "expected legacy 100E2 on TextWriter.Null/Synchronized")

    selected = [f for f in frames if f.row[6] in ENTRY_TOKENS]
    require(selected, "no CoreLib StringWriter frames recorded")
    seen_entries = Counter()
    seen_nested = Counter()
    seen_services = Counter()
    seen_throws = Counter()
    exits = []
    for f in selected:
        root, source, method, pc, operand, target, token, full = f.row
        require(source == caller_hash and target == CORE, f"unexpected StringWriter source/target {f.row}")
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

    missing_entries = ENTRY_TOKENS - set(seen_entries)
    require(not missing_entries, f"missing CoreLib StringWriter entrypoints: {sorted(missing_entries)}")

    # Verify key nested CoreLib IL helpers were executed (not short-circuited in C++).
    for tok, label in (
        (SW_DISPOSE_BOOL, "StringWriter.Dispose(bool)"),
        (TW_CCTOR, "TextWriter..cctor"),
        ("0600961E", "TextWriter..ctor()"),
        ("0600961F", "TextWriter..ctor(IFormatProvider)"),
        ("06009666", "NullTextWriter..ctor()"),
        ("060034EC", "CultureInfo.get_CurrentCulture"),
        ("060009BA", "String.ToCharArray"),
        ("060002BC", "Array.Empty<char>"),
        ("060047D6", "StringBuilder..ctor()"),
        ("060047EF", "StringBuilder.Append(StringBuilder)"),
        ("060047F1", "StringBuilder.AppendCore"),
        ("06004851", "StringBuilder.ExpandByABlock"),
        ("060047FA", "StringBuilder.Append(char)"),
        ("060047EC", "StringBuilder.Append(char[],int,int)"),
        ("060047ED", "StringBuilder.Append(string)"),
        ("0600480A", "StringBuilder.Append(ReadOnlySpan<char>)"),
        ("060047E2", "StringBuilder.ToString()"),
        ("060047F5", "StringBuilder.CopyTo(int,Span<char>,int)"),
        ("060005E8", "GC.SuppressFinalize"),
        ("06000606", "GC.AllocateUninitializedArray<char>"),
        ("06000C99", "ArgumentNullException.ThrowIfNull"),
        ("06000C9D", "ArgumentNullException.Throw"),
        ("06000CB1", "ArgumentOutOfRangeException.ThrowIfNegative"),
        ("06000CA8", "ArgumentOutOfRangeException.ThrowNegative"),
        ("060020C5", "SR.get_Argument_InvalidOffLen"),
        ("0600217A", "SR.get_ArgumentOutOfRange_Generic_MustBeNonNegative"),
        ("060022DB", "SR.get_ObjectDisposed_WriterClosed"),
    ):
        require(seen_nested[tok] > 0, f"missing nested CoreLib IL call to {label} ({tok})")

    # Verify CoreLib throw sites across all four exception families.
    for tok, label in (
        (SW_WRITE_CHAR, "ObjectDisposedException(WriteChar)"),
        (SW_WRITE_STRING, "ObjectDisposedException(WriteString)"),
        (SW_WRITE_RANGE, "ArgumentException/ObjectDisposedException(WriteRange)"),
        ("06000C9D", "ArgumentNullException.Throw"),
        ("06000CA8", "ArgumentOutOfRangeException.ThrowNegative"),
    ):
        require(seen_throws[tok] > 0, f"missing CoreLib throw from {label} ({tok})")

    # Pair 20000/20001 exit trace rows against audited frames.
    traced_exits = [tuple(r) for r in trace if r[2] in ("20000", "20001") and r[3] in ENTRY_TOKENS]
    require(traced_exits == exits, f"unpaired StringWriter exit traces: {len(traced_exits)} vs {len(exits)}")

    return len(selected), dict(seen_entries)


def mutate_core_writerange_il(core_path, out):
    core = Image(core_path, CORE)
    try:
        rva = core.row(6, int(SW_WRITE_RANGE[2:], 16))[0]
        pos = core.offset(rva)
        head = core.data[pos]
        start = pos + 1 if (head & 3) == 2 else pos + 4 * (core.u16(pos) >> 12)
        require(core.data[start] == 0x03, f"unexpected Write(char[],int,int) first opcode: {core.data[start]:02x}")
        data = bytearray(core.data)
        data[start] = 0x00  # ldarg.1 -> nop (breaks stack verification in CoreLib StringWriter.Write)
    finally:
        core.close()
    changed = out / "bad_core" / core_path.name
    changed.parent.mkdir(parents=True)
    changed.write_bytes(data)
    return changed


def mutate_writerange_memberref_sig(image, out, caller):
    # Find MemberRef for Write(char[], int, int) (sig: 20 03 01 1d 03 08 08) and mutate count 0x08 -> 0x09 (UInt32).
    blob_base = image.streams["#Blob"][0]
    data = bytearray(image.data)
    target_blob = bytes([7, 0x20, 0x03, 0x01, 0x1D, 0x03, 0x08, 0x08])
    patched_offsets = set()
    for row in range(1, image.counts[10] + 1):
        parent, name_idx, sig_idx = image.row(10, row)
        if (parent & 7) != 1 or image.string(name_idx) != "Write":
            continue
        tr_row = parent >> 3
        _, tr_name, tr_ns = image.row(1, tr_row)
        if image.string(tr_ns) == "System.IO" and image.string(tr_name) in ("StringWriter", "TextWriter"):
            at = blob_base + sig_idx
            if data[at:at + 8] == target_blob:
                data[at + 7] = 0x09
                patched_offsets.add(at)
    require(len(patched_offsets) == 1, f"expected 1 Write(char[],int,int) blob, found {len(patched_offsets)}")
    changed = out / "bad_sig" / caller.name
    changed.parent.mkdir(parents=True)
    changed.write_bytes(data)
    return changed


def verify(hosts, runtime, out, source, baseline=None):
    out.mkdir(parents=True)
    loads = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in loads), "unexpected framework images")
    caller, rows = reference(out, "StringWriterCases", source.read_text(encoding="utf-8"), CASES)
    caller_hash = digest(caller)

    # Verify .NET 10 oracle actually hit every exception & GC root bit.
    for x, v in zip(INPUTS, rows["GcRootLifecycle"], strict=True):
        want = (255 * 31 + 5 + x) & 0xFFFFFFFF
        require((v & 0xFFFFFFFF) == want, f"GcRootLifecycle oracle mismatch {x}: {v} != {want}")

    if baseline:
        b_cases = ("GcRootLifecycle", "ExceptionsAndPrecedence", "ConstructorsAndIdentity")
        actual, trace, frames = capture(baseline, loads, out, caller, "baseline", b_cases, rows)
        require(not any(f.row[6] in ENTRY_TOKENS for f in frames),
                "baseline unexpectedly executed CoreLib StringWriter IL")
        require(actual["GcRootLifecycle", 0] != (rows["GcRootLifecycle"][0], 0),
                "baseline did not reproduce GcRootLifecycle bug")
        require(actual["ExceptionsAndPrecedence", 0] != (rows["ExceptionsAndPrecedence"][0], 0),
                "baseline did not reproduce ExceptionsAndPrecedence bug")
        require(legacy_io_records(trace)["Entry::ConstructorsAndIdentity"] > 0,
                "baseline did not dispatch legacy 100E2")

    image = Image(caller, caller_hash)
    try:
        frame_count = 0
        for label, fx in (("forward", loads), ("reverse", loads[::-1])):
            trace, frames = run_verified(hosts, fx, out, caller, label, rows)
            frame_count, _ = audit(image, caller_hash, trace, frames)

        # Negative 1: System.Runtime without CoreLib (partial framework) -> refuse status=5, 0 frames, 0 legacy.
        actual, trace, frames = capture(hosts, [loads[0]], out, caller, "missing_core",
                                        ("ConstructorsAndIdentity", "WriteOverloads"), rows,
                                        virtual_calls=VIRTUAL_CALLS)
        require(not frames and not legacy_io_records(trace) and
                all(actual[n, x][1] == 5 for n in ("ConstructorsAndIdentity", "WriteOverloads") for x in INPUTS),
                f"partial framework missing CoreLib was not cleanly refused: {actual}")

        # Negative 2: Tampered CoreLib StringWriter.Write(char[],int,int) IL -> refuse status=5, 0 frames, 0 legacy.
        bad_core = mutate_core_writerange_il(loads[1], out)
        actual, trace, frames = capture(hosts, [loads[0], bad_core], out, caller, "bad_core",
                                        ("ConstructorsAndIdentity", "WriteOverloads"), rows,
                                        virtual_calls=VIRTUAL_CALLS)
        require(not frames and not legacy_io_records(trace) and
                all(actual[n, x][1] == 5 for n in ("ConstructorsAndIdentity", "WriteOverloads") for x in INPUTS),
                f"tampered CoreLib StringWriter IL was accepted or fell back: {actual}")

        # Negative 3: Tampered caller MemberRef signature -> refuse affected entry + same-context recovery!
        bad_sig = mutate_writerange_memberref_sig(image, out, caller)
        actual, trace, frames = capture(hosts, loads, out, bad_sig, "bad_sig",
                                        ("WriteOverloads", "ConstructorsAndIdentity"), rows,
                                        virtual_calls=VIRTUAL_CALLS)
        require(all(actual["WriteOverloads", x][1] == 5 for x in INPUTS),
                f"tampered Write(char[],int,int) signature was accepted: {actual}")
        require(all(actual["ConstructorsAndIdentity", x] == (rows["ConstructorsAndIdentity"][i], 0)
                    for i, x in enumerate(INPUTS)),
                "same-context recovery after bad_sig refusal failed")
        require(any(f.row[6] == SW_CTOR_DEFAULT for f in frames) and not legacy_io_records(trace),
                "same-context recovery did not execute CoreLib StringWriter IL")
    finally:
        image.close()

    # Bare-load standalone mode (neither CoreLib nor System.Runtime): legacy fallback stays intact.
    bare_cases = (
        "ConstructorsAndIdentity",
        "WriteOverloads",
        "WriteLineAndNewLine",
        "CloseDisposeFlushAndUsing",
        "PolymorphicTextWriter",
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
          f"{frame_count} CoreLib StringWriter/TextWriter frames, GC roots, exact exceptions, "
          f"missing-CoreLib/tampered-CoreLib/bad-sig refusals & same-context recovery, bare-load preserved")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("StringWriterCases.cs.in"))
    parser.add_argument("--baseline", type=Path)
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(),
           args.source.resolve(), args.baseline.resolve() if args.baseline else None)
