"""Run the 46-case linked Priority smoke check from the checkout root.

python -B tests/compat/bcl_audit/linked_smoke.py --input PRIOR --hosts HOSTS --runtime FX --out FRESH
For offline verification replace --hosts HOSTS --out FRESH with --verify FRESH/results.
PRIOR contains the 7,114-case Priority.dll and cases.tsv. FX is the .NET 10.0.14
win-x64 implementation directory. No full capture or declaration ledger is needed.
New captures register the JSON reader dependencies and preserve their identities
in input/json-images.tsv. Captures without that file use the original image set.
"""
from argparse import ArgumentParser
from collections import Counter
from contextlib import ExitStack
from hashlib import sha256
from itertools import zip_longest
from pathlib import Path
import shutil

from priority_joint import CORE_SHA, INPUTS, VB_SHA, Image, Replay, check, digest
from joint_stream import NATIVE, OPS, OUTCOME, actual_visit, fields
from linked_events import LinkedFrame
from json_getters import IMAGES, JSON, MEMORY, WEB, checked_reads
from memory_slots import SLOTS, STREAM, VIRTUAL_CALLS
from memory_stream_span import SLOTS as SPAN_SLOTS
from stream_read_loop import ARRAY as EXACT_ARRAY, LOOP, check_path as check_read_path
from memory_transfer import BODIES as TRANSFER_BODIES, SLOTS as TRANSFER_SLOTS
from priority_virtual_calls import SITES, verifies_slot
from test_priority_transitions import run_hosts


SELECT = {
    "BuilderCases": "AppendParts Capacity Chunks Faults Mutable",
    "CharCases": "Ascii IndexInvalid Scalars TextInvalid",
    "Date21Cases": "Clock DateCompare Join Midnight TimeCompare Wrap",
    "IO29Cases": "Closed Copies Errors Expand Fixed Overlap Range Window",
    "JsonStream32Cases": "Configured ParseNested Resume",
    "Linq27Cases": "RangeCounts",
    "List17Cases": "Bounds Capacity Copying Editing Enumerating Invalidated Ordered Ranges Search",
    "Math27Cases": "HalfConversions Int64Conversions SingleConversions",
    "Reflection27Cases": "TypeArguments Types",
    "ReflectionQuery32Cases": "TypeRelations",
    "Texts32Cases": "DateOnlyRoundTrip",
    "Thread29Cases": "LockFinally",
    "Thread32Cases": "LockDepth",
    "ThreadBoundaries32Cases": "MonitorOnOldReference",
}
ENTRIES = [owner + "::" + method for owner, methods in SELECT.items() for method in methods.split()]
SUBSET = "911cff3b7dc0bf62a048dfe9078cb926d5ffc001ee185a151bbffb50fbe6f6b3"
APP = INPUTS["Priority.dll"]
JSON_FILES = (MEMORY, WEB, JSON)
JSON_MANIFEST = "".join(f"{name}\t{IMAGES[name]}\n" for name in JSON_FILES).encode("ascii")
FIRST_CALLS = {caller for caller, *_ in SLOTS} | {"06000ACC"}
VISITS = OPS | {f"{op:02X}" for op in range(0x7B, 0x81)}

# Physical CoreLib MethodDefs, scoped to the actual caller and outcome.
# Presence matters. Growth in paths or visit counts is allowed.
RETURN = {
    "BuilderCases::Mutable": "060047FA 060047E7 060047E8",
    "CharCases::Ascii": "06000E19 06000E2F 06000E31",
    "CharCases::Scalars": "06000E6B",
    "Date21Cases::Join": "06001076 060024E3 06001074",
    "Date21Cases::Clock": "060024CC 060024CD",
    "IO29Cases::Copies": "0600944E 0600910E",
    "IO29Cases::Range": "0600943D 0600943E",
    "IO29Cases::Expand": "06009442",
    "Math27Cases::HalfConversions": "06001521 06001523",
    "Math27Cases::Int64Conversions": "06001742 06001743 06001744",
    "Math27Cases::SingleConversions": "06001E1D 06001E1E 06001E1F",
    "Texts32Cases::DateOnlyRoundTrip": "06001065",
}
UNWIND = {
    "BuilderCases::Faults": "060047E7 060047E8",
    "IO29Cases::Closed": "0600943B",
    "IO29Cases::Errors": "0600943D 0600943E",
    "Math27Cases::Int64Conversions": "06001742",
}
NESTED = {
    "CharCases::Ascii": "06002B4B",
    "Date21Cases::Join": "0600105C",
    "Date21Cases::DateCompare": "060027E0",
    "IO29Cases::Copies": "06009114 06009443 06009143 06009449",
    "BuilderCases::Mutable": "06008170 060008C0",
    "IO29Cases::Range": "06009141",
    "Math27Cases::HalfConversions": "06001535 060014A7",
    "Math27Cases::Int64Conversions": "0600175E",
    "Math27Cases::SingleConversions": "06001E31",
}


def selected(source):
    check(digest(source / "Priority.dll") == APP, "wrong Priority.dll")
    data = (source / "cases.tsv").read_bytes()
    check(sha256(data).hexdigest() == INPUTS["cases.tsv"], "wrong full cases.tsv")
    wanted = {entry.replace("::", "\t").encode() for entry in ENTRIES}
    lines = [line for line in data.splitlines() if line.rsplit(b"\t", 5)[0] in wanted]
    subset = b"\n".join(lines) + b"\n"
    check(len(lines) == 46 and sha256(subset).hexdigest() == SUBSET, "wrong smoke selection")
    return subset


def routes(path, app, json):
    entries, prior, producers = [], None, []
    with path.open("rb") as stream:
        for n, raw in enumerate(stream, 1):
            current = fields(raw, 6)
            if not entries or entries[-1] != current[4]:
                entries.append(current[4])
            if current[2] in OUTCOME:
                check(prior is not None, f"orphan dispatch at {n}")
                actual_visit(app, prior, current)
                yield n, prior, current, producers
                producers = []
            elif json and current[2] == "1011F" and current[3] in ("00000007", "00000014"):
                # The raw token producer runs inside Read or a Skip helper;
                # TranscodeHelper runs inside GetComment. Bind each to its
                # managed service in check_streams.
                check(prior and prior[2] in OPS, f"orphan producer at {n}")
                producers.append(list(current))
                continue
            else:
                check(not producers, f"missing dispatch after producer at {n}")
                check(current[2] in VISITS or NATIVE.fullmatch(current[2]), f"unknown audit opcode at {n}")
            prior = current
    check(not producers, "missing dispatch after final producer")
    check(entries == ENTRIES, "wrong entry coverage or order in audit.tsv")


def check_methods(seen):
    for role, required in (("return", RETURN), ("unwind", UNWIND), ("nested", NESTED)):
        for entry, tokens in required.items():
            for token in tokens.split():
                check((entry, token, role) in seen, f"missing CoreLib {role} {entry} {token}")


def checked_read_loop(core):
    """Resolve the protected read loop's virtual Span<byte> call in this CoreLib."""
    slot, target, signature = SPAN_SLOTS["Read"]
    caller = core.method(LOOP)
    site = "IL_000D"
    code, _ = core.site(LOOP, site, slot)
    check(caller.full_name == "System.IO.Stream::ReadAtLeastCore" and caller.ordinary_il()
          and caller.signature == bytes.fromhex("2003081511871C01050802")
          and code.startswith("6f") and core.method(slot).full_name == "System.IO.Stream::Read"
          and core.method(slot).signature == bytes.fromhex(signature)
          and core.method(target).full_name == STREAM + "Read"
          and verifies_slot(core, slot, target, (), ()) == "override", "wrong Read(Span<byte>) override")
    return CORE_SHA, LOOP, site, slot, CORE_SHA, target, STREAM + "Read"


def checked_overrides(core):
    """Check each physical callvirt against the declaration and class hierarchy."""
    check(core.sha == CORE_SHA, "wrong Stream override image")
    calls = {}
    # The fixed CopyTo inputs all have a writable destination. The alternate
    # get_CanRead path is covered by memory_transfer, outside this subset.
    required = {s for s in TRANSFER_SLOTS if s[-1] != "get_CanRead"}
    for caller, pc, slot, target, name in required:
        owner = core.method(caller)
        key = owner.full_name.removeprefix("System.IO.").replace("::", ".")
        body, signature = TRANSFER_BODIES[key][:2]
        check(owner.full_name.startswith(("System.IO.MemoryStream::", "System.IO.Stream::"))
              and owner.ordinary_il() and (caller, owner.signature.hex().upper()) == (body, signature),
              "wrong Stream caller")
        code, _ = core.site(caller, pc, slot)
        check(code.startswith("6f") and core.method(slot).full_name == "System.IO.Stream::" + name and
              core.method(target).full_name == STREAM + name and
              verifies_slot(core, slot, target, (), ()) == "override", "wrong Stream override")
        calls[CORE_SHA, caller, pc] = (CORE_SHA, caller, pc, slot, CORE_SHA, target, STREAM + name)
    check(len(calls) == len(required) and VIRTUAL_CALLS.issubset(calls.values()),
          "incomplete MemoryStream virtual bindings")
    for caller, pc, slot, owner, name in (
        ("06000ACC", "IL_0001", "06000ACD", "System.Type::get_IsValueType", "IsValueTypeImpl"),
        ("06008170", "IL_000A", "06000B0D",
         "System.Runtime.CompilerServices.TypeHandle::TypeHandleOf", "get_TypeHandle"),
    ):
        target, _ = SITES[caller, pc, slot]
        code, _ = core.site(caller, pc, slot)
        check(core.method(caller).full_name == owner and core.method(caller).ordinary_il() and
              core.method(slot).full_name == "System.Type::" + name and code.startswith("6f") and
              core.method(target).full_name == "System.RuntimeType::" + name and
              verifies_slot(core, slot, target, (), ()) == "override", "wrong Type override")
        calls[CORE_SHA, caller, pc] = (CORE_SHA, caller, pc, slot, CORE_SHA, target, core.method(target).full_name)
    check(len(calls) == len(required) + 2, "incomplete Type virtual binding")
    read = checked_read_loop(core)
    calls[read[:3]] = read
    return calls


def check_overrides(tree, calls, counts):
    pending = [tree]
    while pending:
        frame = pending.pop()
        expected = calls.get(frame.row[5:7], ())
        # The same Stream caller can use several different slots. Require
        # one actual child per instruction, in physical order, with no gaps.
        if frame.row[6] == EXACT_ARRAY:
            check(frame.row[0] == "IO29Cases::Range" and frame.row[5] == CORE_SHA,
                  "unexpected ReadExactly caller")
            path = "partial-eof" if frame.outcome == "unwind" else "full"
            check_read_path(frame, path)
            counts[path] += 1
        if frame.row[6] == LOOP:
            # A short read makes a second call to the same physical slot.
            # check_read_path also checks the slice and EOF helper in order.
            expected = expected * (2 if frame.outcome == "unwind" else 1)
        if expected:
            offsets = {row[2] for row in expected}
            children = [child for child in frame.children if child.row[3] in offsets]
            check(all(isinstance(child, LinkedFrame) for child in children) and
                  [child.row[1:] for child in children] == expected,
                  f"missing or changed override at {frame.row[6]}")
            if frame.row[6] in FIRST_CALLS:
                check(frame.children[0] is children[0], "changed first property override")
            counts["overrides"] += len(expected)
        pending.extend(child for child in frame.children if isinstance(child, LinkedFrame))


def check_streams(results, app, images):
    bindings = checked_overrides(images[CORE_SHA])
    replay = Replay(app, images, virtual_calls=bindings.values())
    by_caller = {}
    for row in sorted(bindings.values()):
        by_caller.setdefault(row[:2], []).append(row)
    counts, seen = Counter(), set()
    with (results / "managed.tsv").open("rb") as stream:
        json = IMAGES[JSON] in images
        calls = routes(results / "audit.tsv", app, json)
        for call, evidence in zip_longest(calls, replay.parsed(stream)):
            check(call and evidence, "unpaired dispatch or managed root")
            n, visit, route, producers = call
            tree, _ = evidence
            check(isinstance(tree, LinkedFrame), f"legacy row at dispatch {n}")
            name, offset, code, token, entry, caller = route
            row = tree.row
            check(row[:5] == (entry, APP, caller, offset, visit[3]) and row[6:] == (token, name)
                  and tree.outcome == OUTCOME[code], f"wrong typed root at dispatch {n}")
            counts["roots"] += 1
            check_overrides(tree, by_caller, counts)
            if json and (producers or row[5] == IMAGES[JSON]):
                events = [[*event.row, event.event] for event in tree.events()]
                _, reads = checked_reads(events, producers, APP, IMAGES[JSON])
                comments = [r for r in producers if r[3] == "00000014"]
                transcodes = [r for r in events if r[5:7] == [IMAGES[JSON], "0600035B"] and r[8] == "service"]
                check(comments == [["System.Text.Json.Utf8JsonReader::GetComment", r[3], "1011F",
                                    "00000014", r[0], "060003F0"] for r in transcodes],
                      "mismatched comment service")
                counts["reads"] += len(reads)
                counts["producers"] += len(producers)
                if row[5:7] == (IMAGES[JSON], "0600038D") and tree.outcome == "return":
                    counts["try_skip"] += 1
            for event in tree.events():
                fields_, kind = event.row, event.event
                check(fields_[5] in images and fields_[5] != APP, "unknown BCL image")
                # Check the real MethodDef, body, instruction and operand before counting.
                replay.classify(fields_, kind, True)
                counts[kind] += 1
                if fields_[5] == CORE_SHA and kind in ("return", "unwind"):
                    seen.add((entry, fields_[6], kind if fields_[1] == APP else "nested"))
    check(counts["enter"] == counts["return"] + counts["unwind"], "unbalanced typed calls")
    check(counts["partial-eof"] == counts["full"] == 5, "missing short or complete read path")
    if json:
        check(counts["try_skip"] == 5 and counts["reads"] and counts["producers"], "missing JSON calls")
    check_methods(seen)
    return counts


def verify(results, runtime, subset):
    inputs = results.parent / "input"
    check((inputs / "cases.tsv").read_bytes() == subset, "selected cases changed")
    expected = [f"PASS {entry} 5" for entry in ENTRIES] + ["NovaCLR priority methods=46 rows=230 exceptions=0"]
    for label in ("plain", "audit"):
        check(not (results / (label + ".err")).stat().st_size, f"{label} stderr")
        check((results / (label + ".log")).read_text(encoding="utf8").splitlines() == expected,
              f"wrong {label} results")
    with ExitStack() as stack:
        images = {}
        for path, stamp in ((inputs / "Priority.dll", APP), (runtime / "System.Private.CoreLib.dll", CORE_SHA),
                            (runtime / "Microsoft.VisualBasic.Core.dll", VB_SHA)):
            images[stamp] = Image(path, stamp)
            stack.callback(images[stamp].close)
        manifest = inputs / "json-images.tsv"
        if manifest.exists():
            check(manifest.read_bytes() == JSON_MANIFEST, "changed JSON manifest")
            for name in JSON_FILES:
                check(digest(runtime / name) == IMAGES[name], "wrong " + name)
            images[IMAGES[JSON]] = Image(runtime / JSON, IMAGES[JSON])
            stack.callback(images[IMAGES[JSON]].close)
        return check_streams(results, images[APP], images)


def main():
    parser = ArgumentParser(description=__doc__)
    for arg in ("input", "runtime", "hosts", "out", "verify"):
        parser.add_argument("--" + arg, type=Path, required=arg in ("input", "runtime"))
    args = parser.parse_args()
    if args.verify:
        if args.hosts or args.out:
            parser.error("--verify is offline and excludes --hosts and --out")
        results = args.verify
    elif not (args.hosts and args.out):
        parser.error("provide --hosts and --out, or --verify RESULTS")
    subset = selected(args.input)
    if not args.verify:
        args.out.mkdir(parents=True)
        inputs, results = args.out / "input", args.out / "results"
        inputs.mkdir()
        shutil.copyfile(args.input / "Priority.dll", inputs / "Priority.dll")
        check(digest(inputs / "Priority.dll") == APP, "input assembly changed")
        (inputs / "cases.tsv").write_bytes(subset)
        for name in JSON_FILES:
            check(digest(args.runtime / name) == IMAGES[name], "wrong " + name)
        (inputs / "json-images.tsv").write_bytes(JSON_MANIFEST)
        run_hosts(inputs, args.hosts, args.runtime, results,
                  extra_images=tuple(args.runtime / name for name in JSON_FILES))
    counts = verify(results, args.runtime, subset)
    print("PASS linked smoke", "offline" if args.verify else "two hosts", "46 entries 230 inputs",
          *(f"{key}={counts[key]}" for key in ("roots", "enter", "return", "unwind", "throw", "service", "overrides")))


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, KeyError, IndexError) as error:
        raise SystemExit(str(error))
