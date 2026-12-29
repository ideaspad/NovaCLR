"""ReadOnlySpan<T> and Span<T> indexer differential and live Single roots, Windows x64.

python -B tests/compat/bcl_audit/span_receivers.py --hosts DIR --runtime FX --out NEW [--before OLD]
Run at the checkout root with Python 3.11+, SDK 10.0.403 and Microsoft.NETCore.App
10.0.14. DIR contains priority_plain.exe and bcl_audit_host.exe. Optional OLD is
the batch-19 through batch-23 build exhibiting the three unrooted Single cases.
The Microsoft VM produces reference rows and caller metadata only. Errors exit nonzero.
"""
import argparse
from collections import defaultdict
from pathlib import Path
import subprocess

from char_byte_tables import ITEM, OWNER, helper_events
from decimal_cases import CORE, INPUTS, PROJECT, answers, digest, invoke
from external_cases import build
from migration import require
from scalar_cases import framework
from span_slice_cases import TARGETS, slice_events
from span_writable_cases import WRITABLE, writable_events


SINGLE = ("10114", "00000004")
REFERENCE = ("100AC", "00000007")
TASK = ("100DB", "00000006")
SNAPSHOT = ("10109", "00000011")
CASES = {
    "Single": SINGLE, "SingleArray": SINGLE, "Mutable": SINGLE,
    "Objects": REFERENCE, "Strings": REFERENCE, "Cast": REFERENCE,
    "Tasks": TASK, "IntTasks": TASK, "Generations": SNAPSHOT, "Pauses": SNAPSHOT,
    "ObjectBounds": REFERENCE, "StringBounds": REFERENCE, "SingleBounds": SINGLE,
    "TaskBounds": TASK, "IntTaskBounds": TASK, "GenerationBounds": SNAPSHOT, "PauseBounds": SNAPSHOT,
}
GC_FAILURES = {"Single", "SingleArray", "Mutable"}
SLICES = {"Single": "06001CE9", "Strings": "06001CE9", "Tasks": "06001CEA", "IntTasks": "06001CE9"}


def prepare(out, source):
    caller = build(out / "caller", "SpanReceivers", source.read_text(encoding="utf8"),
                   "<OutputType>Exe</OutputType>" + PROJECT)
    reference = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                               capture_output=True, timeout=120)
    (out / "reference.tsv").write_bytes(reference.stdout)
    (out / "sites.tsv").write_bytes(reference.stderr)
    reference.check_returncode()
    rows = {}
    for line in reference.stdout.decode("ascii").splitlines():
        owner, name, *values = line.split("\t")
        require(owner == "Entry" and name not in rows and len(values) == len(INPUTS), "bad reference row")
        rows[name] = list(map(int, values))
    sites = defaultdict(list)
    for line in reference.stderr.decode("ascii").splitlines():
        name, method, offset, raw, target = line.split("\t")
        require(name in CASES and method.startswith("06") and raw.startswith("0A") and
                target == (WRITABLE if name == "Mutable" else ITEM), "wrong indexer site")
        sites[name].append((method, offset, raw))
    require(list(rows) == list(sites) == list(CASES) and
            all(len(values) == (2 if name == "Mutable" else 1) for name, values in sites.items()),
            "wrong receiver corpus")
    require(len({s[2] for group in sites.values() for s in group}) == 8, "wrong closed receiver count")
    return caller, rows, sites


def expected(name, values, route):
    if route == "reject":
        return answers(name, values, "reject")
    if route == "before" and name in GC_FAILURES:
        return [(sentinel, 3) for sentinel, _ in answers(name, values, "reject")]
    return [(value, 0) for value in values]


def check(hosts, out, label, images, caller, rows, sites, route):
    actual, dispatch, trace = invoke(hosts, out, label, images, caller, rows)
    client = digest(caller)
    events = []
    for name, values in rows.items():
        wanted = expected(name, values, route)
        require([actual[name, x] for x in INPUTS] == wanted, f"{label}/{name} status, value or sentinel")
        entry = "Entry::" + name
        selected = [line for line in dispatch if line[4] == entry]
        if route == "reject":
            require(not selected, f"{label}/{name} rejected method executed")
            continue
        # In the old implementation the bare array is already gone when the
        # conversion to a view runs. The other two failures follow get_Item.
        projected = []
        token = SLICES.get(name) if route == "managed" else None
        found = [i for i, line in enumerate(selected) if line[0].endswith("::Slice")]
        require(len(found) == (len(INPUTS) if token else 0), f"{label}/{name} slice count")
        if not (route == "before" and name == "SingleArray"):
            for case, x in enumerate(INPUTS):
                if token:
                    index = found[case]
                    call, target = selected[index - 1:index + 1]
                    method = sites[name][0][0]
                    il, raw = call[1], call[3]
                    require(call == [entry, il, "28", raw, entry, method] and raw.startswith("0A") and
                            target == [TARGETS[token][0] + "::Slice", il, "20000", token, entry, method],
                            f"{label}/{name} slice dispatch")
                    events.extend(slice_events(entry, client, method, il, raw, token))
                for method, offset, raw in sites[name]:
                    projected.append([entry, offset, "28", raw, entry, method])
                    if route != "managed":
                        projected.append([entry, offset, *CASES[name], entry, method])
                        continue
                    if name == "Mutable":
                        subtree = writable_events(entry, client, method, offset, raw)
                        projected.append([subtree[0][7], offset, "20000", WRITABLE, entry, method])
                        events.extend(subtree)
                        continue
                    # The two default GC views are always empty. The other
                    # bounds cases contain exactly two elements.
                    fault = name.endswith("Bounds") and (CASES[name] == SNAPSHOT or x not in (0, 1))
                    target = OWNER + "get_Item"
                    projected.append([target, offset, "20001" if fault else "20000", ITEM, entry, method])
                    frame = [entry, client, method, offset, raw, CORE, ITEM, target]
                    events.append(frame + ["enter"])
                    events.extend(helper_events(entry, fault))
                    events.append(frame + ["unwind" if fault else "return"])
        offsets = {s[1] for s in sites[name]}
        require([line for line in selected if line[1] in offsets] == projected, f"{label}/{name} dispatch")
    require(trace.read_bytes() == "".join("\t".join(line) + "\n" for line in events).encode("ascii"),
            f"{label} managed rows or order")
    log = (out / (label + ".priority_plain.log")).read_bytes()
    if route == "before":
        require(log.count(b"invalid invocation reference") == 15, "wrong prior GC failure")
    if route == "reject":
        require(log.count(b"assembly: missing identity") == len(CASES) * len(INPUTS), "wrong missing-CoreLib failure")
    print("PASS", label, len(actual), "rows", len(events), "events", flush=True)


def verify(hosts, runtime, out, before):
    fx = framework(runtime)
    out.mkdir(parents=True)
    source = Path(__file__).with_name("SpanReceivers.cs")
    caller, rows, sites = prepare(out, source)
    paths = [source, caller, *fx, Path(__file__)]
    for folder in ([hosts, before] if before else [hosts]):
        paths.extend(folder / name for name in ("priority_plain.exe", "bcl_audit_host.exe"))
    inputs = {p: digest(p) for p in paths}
    (out / "inputs.sha256").write_text("".join(f"{sha}  {p.parent.name}/{p.name}\n"
                                                for p, sha in inputs.items()), encoding="utf8")
    if before:
        check(before, out, "before", fx, caller, rows, sites, "before")
    for label, deps, route in (("full", fx, "managed"), ("no-core", fx[:1], "reject"),
                               ("no-facade", fx[1:], "legacy"), ("absent", [], "legacy"),
                               ("restored", fx[::-1], "managed")):
        check(hosts, out, label, deps, caller, rows, sites, route)
    require(all(digest(p) == sha for p, sha in inputs.items()), "input drift")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("hosts", "runtime", "out"):
        parser.add_argument("--" + flag, type=Path, required=True)
    parser.add_argument("--before", type=Path)
    args = parser.parse_args()
    verify(args.hosts, args.runtime, args.out, args.before)
