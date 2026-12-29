"""Check public Int32 Sum over the O probes, independently of the Priority corpus.

From checkout root, with Python 3.11 and .NET 10.0.14 on x64 AVX2:
python -B tests/compat/bcl_audit/sum_public_trace.py --baseline publicO --hosts HOSTS \
    --runtime FX --out NEW --policy portable
Use --policy default for the eight-lane build. --replay-o instead requires the
pinned O hosts and proves the native baseline only. Add --list-add to a policy
to require managed List<int>.Add with and without System.Linq.dll. Each run
needs a new output directory. Exit 0 requires both tables, both hosts and both
dependency sets.
"""
import argparse
from collections import Counter
import json
import os
from pathlib import Path
import re
import sys

sys.path.insert(0, str(Path.cwd() / "tests/compat/bcl_audit"))
import test_sum_trace as prior
from linked_events import LinkedFrame, parse_events
from migration import require
from sum_il import IMAGES
from test_sum_trace import LINQ, NAME, TARGET, probe, reject, rows

HARDWARE = {
    "base": "48bb997ffc82f9664327c03712425a03047abf09aa820d1a0470d5853ad3db80",
    "sweep": "4323c0d1389ca11d30c22dc5e93a6c7779e9b27005aa1767ad8f87ca117f9f5e",
}
# System.Linq.dll from sum_il.py, System.Int32 closure. In particular the
# sibling call at IL_0068 is also 06000114, but over Int64.
OUTER = ("IL_0001", "2B0000CE", LINQ, "06000112", NAME)
TRY = ("IL_000D", "2B000009", LINQ, "06000062", "System.Linq.Enumerable::TryGetSpan")
SPAN = ("IL_0015", "2B000010", LINQ, "06000113", NAME)
VECTOR = ("IL_0099", "2B0000D6", LINQ, "06000114", "System.Linq.Enumerable::SumSignedIntegersVectorized")
HELPER = "System.Linq.ThrowHelper::ThrowOverflowException"
CORE = IMAGES["System.Private.CoreLib.dll"]


def children(frame, *expected):
    # CoreLib calls can have their own subtrees. Filter only after parse_events
    # validates the entire stream, including balanced exits and caller links.
    local = [c for c in frame.children if c.row[5] == LINQ and
             (isinstance(c, LinkedFrame) or c.event == "service")]
    require(len(local) == len(expected), f"wrong Linq children of {frame.row}")
    for child, (site, outcome) in zip(local, expected):
        require(isinstance(child, LinkedFrame) and child.row[3:] == site and child.outcome == outcome,
                f"wrong Linq edge at {frame.row}, expected {site} {outcome}")
    return local


def branch(root, accelerated):
    name = root.row[0]
    length = int(re.search(r"\d+$", name)[0])
    vector = accelerated and length >= 32
    outcome = root.outcome
    outer, = children(root, (OUTER, outcome))
    attempt, span = children(outer, (TRY, "return"), (SPAN, outcome))
    children(attempt)
    helpers = []
    if vector:
        inner, = children(span, (VECTOR, outcome))
        helpers = [c for c in inner.children if c.row[5] == LINQ and isinstance(c, LinkedFrame)]
        if helpers:
            site = helpers[0].row[3]
            require(site in ("IL_011B", "IL_01A9") and outcome == "unwind", "false overflow helper")
            child, = children(inner, ((site, "0600055D", LINQ, "0600055D", HELPER), "unwind"))
            children(child)
        else:
            children(inner)
    else:
        children(span)
    # A constrained call can be reported at the prefix or the call opcode.
    # If checked addition actually enters CoreLib, checked_i32.h pins add.ovf.
    sites = ({"IL_01CB", "IL_01D1", "IL_01F8", "IL_01FE"} if vector else {"IL_00D6", "IL_00DC"})
    faults = []
    for event in root.events():
        require(event.row[5] in IMAGES.values(), "foreign dependency in Sum")
        if event.row[1] == CORE:
            require(event.row[5] == CORE, "unexpected callback into Linq")
        if event.event == "throw":
            faults.append(event.row)
    require(len(faults) == int(outcome == "unwind"), f"wrong throw count at {name}")
    if faults:
        fault = faults[0]
        if vector and helpers:
            require(fault[1:4] == (LINQ, "0600055D", "IL_0005"), "wrong overflow helper throw")
        elif fault[1] == CORE:
            parent = inner if vector else span
            require(fault[2:4] == ("0600167F", "IL_0002") and any(
                isinstance(c, LinkedFrame) and c.outcome == "unwind" and c.row[3] in sites and
                c.row[4:7] == ("0A000162" if vector else "0A00005F", CORE, "0600167F")
                for c in parent.children), "wrong CoreLib checked addition")
        else:
            require(fault[2] == (VECTOR if vector else SPAN)[3] and fault[3] in sites,
                    f"unexpected Linq throw site {fault}")
    return "vector" if vector else "scalar"


def verify_managed(folder, label, dll, methods, reference, accelerated):
    # Derive the HResult calls from the selected oracle. Hardware overflow
    # positions differ from O, so a literal diff against O would be wrong.
    before = [row for _, row in probe.expected_dispatch(methods, reference, accelerated=accelerated)]
    outcomes = ["unwind" if v == probe.OVERFLOW else "return" for k, vs in reference.items()
                if k not in probe.PROBES for v in vs]
    actual = rows(folder / (label + ".dispatch.tsv"))
    events = rows(folder / (label + ".managed.tsv"))
    prior.transition(before, actual, events, dll, outcomes)
    counts = Counter()
    for frame in parse_events(events):
        counts[branch(frame, accelerated)] += 1
        counts[frame.outcome] += 1
    require(counts["return"] + counts["unwind"] == len(outcomes), "missing managed roots")
    return dict(counts)


def verify_joint(folder, label, dll, methods, reference, accelerated, native):
    """Consume List.Add and Sum in one ordered stream, including missing-Linq runs."""
    from list_add_events import ADD, ADD_TOKEN, verify_add

    expected = [row for _, row in probe.expected_dispatch(methods, reference, accelerated=accelerated)]
    actual = rows(folder / (label + ".dispatch.tsv"))
    require(len(expected) == len(actual), "joint dispatch length mismatch")
    roots = iter(parse_events(rows(folder / (label + ".managed.tsv"))))
    outcomes = ["unwind" if v == probe.OVERFLOW else "return" for k, vs in reference.items()
                if k not in probe.PROBES for v in vs]
    sums, adds = Counter(), Counter()
    index, visits = 0, 0
    for i, (original, row) in enumerate(zip(expected, actual, strict=True)):
        op = original[2:4]
        if op == probe.NATIVE["Ctor"]:
            index = 0
        if op == probe.NATIVE["Add"]:
            site = expected[i - 1]
            require(row == (ADD, site[1], "20000", ADD_TOKEN, *site[4:]), f"wrong Add dispatch {row}")
            # In the pinned sweep every list starts empty and receives 0..32
            # elements. Growth after the first allocation copies the old prefix.
            route = "empty" if index == 0 else "copy" if index in (4, 8, 16) else "fast"
            frame = next(roots, None)
            verify_add(frame, dll, site, route)
            if route == "copy" and not adds[route]:
                check_add_negatives(frame, dll, site)
            adds[route] += 1
            index += 1
        elif op == probe.NATIVE["Sum"] and not native:
            site = expected[i - 1]
            outcome = outcomes[visits]
            require(row == prior.replacement(site, outcome), f"wrong Sum dispatch {row}")
            edge = (site[4], dll, site[5], site[1], site[3], LINQ, TARGET, NAME)
            frame = next(roots, None)
            require(isinstance(frame, LinkedFrame) and frame.row == edge and frame.outcome == outcome,
                    f"wrong Sum root at {site}")
            require(all(e.row[6] != ADD_TOKEN for e in frame.events()), "unexpected Add under Sum")
            sums[branch(frame, accelerated)] += 1
            sums[outcome] += 1
            visits += 1
        else:
            require(row == original, f"unrelated dispatch drift at row {i + 1}: {row}")
            visits += int(op == probe.NATIVE["Sum"])
    require(next(roots, None) is None and visits == len(outcomes), "joint managed root drift")
    return dict(adds), visits if native else dict(sums)


def check_add_negatives(frame, dll, site):
    """Mutate one real copy path in memory, leaving both captured streams untouched."""
    from list_add_events import ADD_TOKEN, EDGES, verify_add

    reject(verify_add, frame, dll, site, "empty")
    reject(verify_add, frame, dll, site, "fast")
    reject(verify_add, frame, dll, (*site[:2], "28", *site[3:]), "copy")
    reject(verify_add, frame, dll, (*site[:3], "0AFFFFFF", *site[4:]), "copy")
    # Change complete enter/return pairs, preserving nesting and target names.
    # The service row has no corresponding return.
    for target in (ADD_TOKEN, *EDGES):
        altered = [(*event.row[:3], "IL_FFFF" if event.row[6] == target else event.row[3],
                    *event.row[4:], event.event) for event in frame.events()]
        wrong, = parse_events(altered)
        reject(verify_add, wrong, dll, site, "copy")


def check_negatives():
    # Test only the nested checker. These balanced mock records never enter a
    # host capture or the measured counts. prior.public covers the root checks.
    def fixture(long):
        entry = "SumCases::Cancel32" if long else "SumCases::Cancel31"
        root = (entry, "1" * 64, "06000001", "IL_0010", "0A00000F", LINQ, TARGET, NAME)
        outer = (entry, LINQ, TARGET, *OUTER)
        attempt = (entry, LINQ, OUTER[3], *TRY)
        span = (entry, LINQ, OUTER[3], *SPAN)
        vector = (entry, LINQ, SPAN[3], *VECTOR)
        return root, outer, attempt, span, vector

    def frame(row, nested=(), outcome="return"):
        return [row + ("enter",), *nested, row + (outcome,)]

    def check(events, accelerated):
        root, = parse_events(events)
        branch(root, accelerated)

    for long in (False, True):
        root, outer, attempt, span, vector = fixture(long)
        prefix = frame(attempt)
        full = frame(root, frame(outer, prefix + frame(span, frame(vector))))
        short = frame(root, frame(outer, prefix + frame(span)))
        check(short, False)
        check(full if long else short, True)
        reject(check, full, False)
        reject(check, short if long else full, True)
        reject(check, frame(root), False)
        reject(check, frame(root, frame(outer, frame(span) + prefix)), False)
        reject(check, frame(root, frame(outer, prefix + [span + ("service",)])), False)
        wrong = (*vector[:3], "IL_0068", "2B0000D4", *vector[5:])
        reject(check, frame(root, frame(outer, prefix + frame(span, frame(wrong)))), True)

    def fault(parent, pc):
        return (*parent[:1], *parent[5:7], pc, "00000000", *parent[5:], "throw")

    root, outer, attempt, span, vector = fixture(True)

    def unwind(body):
        span_events = frame(span, body, "unwind")
        return frame(root, frame(outer, frame(attempt) + span_events, "unwind"), "unwind")

    check(unwind([fault(span, "IL_00DC")]), False)
    reject(check, unwind([fault(span, "IL_00D1")]), False)
    add = (root[0], LINQ, SPAN[3], "IL_00D6", "0A00005F", CORE, "0600167F", "System.Int32::op_CheckedAddition")
    check(unwind(frame(add, [fault(add, "IL_0002")], "unwind")), False)
    reject(check, unwind(frame(add, [fault(add, "IL_0001")], "unwind")), False)
    helper = (root[0], LINQ, VECTOR[3], "IL_011B", "0600055D", LINQ, "0600055D", HELPER)
    for pc in ("IL_0005", "IL_0000"):
        nested = frame(helper, [fault(helper, pc)], "unwind")
        path = unwind(frame(vector, nested, "unwind"))
        if pc == "IL_0005":
            check(path, True)
        else:
            reject(check, path, True)


def compare(out, label, refs, actual):
    lines = ["method\tinput\tdefault\tportable\tnovaclr"]
    differences = {mode: 0 for mode in refs}
    for name, values in actual.items():
        for i, value in enumerate(values):
            columns = [name, probe.INPUTS[i], refs["default"][name][i], refs["portable"][name][i], value]
            lines.append("\t".join(map(str, columns)))
            if name not in probe.PROBES:
                for mode in refs:
                    differences[mode] += int(value != refs[mode][name][i])
    (out / (label + ".comparison.tsv")).write_text("\n".join(lines) + "\n", encoding="utf8")
    return differences


def capture_case(opts, case, images, hosts, errors):
    out = opts.out / case
    out.mkdir()
    baseline = opts.baseline
    old = baseline / "trace" / case
    dll = baseline / case / "caller/bin/Release/net10.0/SumProbe.dll"
    hashes = {p.name: probe.digest(p) for p in [*hosts, *images, dll]}
    pinned = json.loads((baseline / "trace/trace.json").read_text(encoding="utf8"))[case]["sha256"]
    if opts.replay_o:
        require(hashes == pinned, "O host mismatch")
    require(all(hashes[k] == v for k, v in pinned.items() if not k.endswith(".exe")), "image drift")
    names = probe.source()[1] if case == "base" else probe.sweep(8)[1]
    methods = probe.sites(rows(old / "sites.out"), names)
    linq = opts.runtime / "System.Linq.dll"
    refs = {}
    for mode, digest in (("default", HARDWARE[case]), ("portable", prior.PUBLIC[case][1])):
        refs[mode] = probe.oracle(out, mode, dll, names, linq)
        require(probe.digest(old / (mode + ".out")) == digest == probe.digest(out / (mode + ".out")),
                f"{case} {mode} reference drift")
    results = {}
    for missing in (True, False):
        supplied = [p for p in images if not missing or p != linq]
        native = missing or opts.replay_o
        target = "portable" if native else opts.policy
        observed = None
        for table, reference in refs.items():
            label = table + (".missing" if missing else "")
            item = results[label] = {"supplied": [p.name for p in supplied], "expected": target}
            try:
                result = probe.capture(out, label, *hosts, supplied, dll, out / (table + ".out"))
                item["host_exit"] = result.returncode
                actual = probe.observe(result, reference)
                item["differences"] = compare(out, label, refs, actual)
                item["capabilities"] = {k: actual[k] for k in probe.PROBES}
                require(observed is None or actual == observed, "actual values depended on expected table")
                observed = actual
                if opts.list_add:
                    adds, sums = verify_joint(out, label, hashes[dll.name], methods, refs[target],
                                              opts.policy == "default", native)
                    expected = {} if case == "base" else {"empty": 320, "copy": 680, "fast": 4280}
                    require(adds == expected, f"wrong List.Add paths {adds}")
                    item["list_add"] = adds
                    item["native" if native else "managed"] = sums
                    visits = sums if native else sums["return"] + sums["unwind"]
                    require(visits == prior.PUBLIC[case][2], "joint Sum visits")
                elif native:
                    item["native"] = probe.check_trace(out, label, methods, refs["portable"],
                                                       accelerated=opts.policy == "default")
                    require(item["native"] == prior.PUBLIC[case][2], "native visits")
                else:
                    item["managed"] = verify_managed(out, label, hashes[dll.name], methods, refs[target],
                                                    opts.policy == "default")
                require(all(actual[k] == refs[opts.policy][k] for k in probe.PROBES), "capability mismatch")
                require(not item["differences"][target], f"wrong Sum result vs {target}")
            except (OSError, ValueError) as error:
                item["error"] = str(error)
                errors.append(f"{case}/{label}: {error}")
            print(case, label, {k: v for k, v in item.items() if k not in ("supplied", "capabilities")})
    require(hashes == {p.name: probe.digest(p) for p in [*hosts, *images, dll]}, "input changed")
    return {"sha256": hashes, "runs": results}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("baseline", "hosts", "runtime", "out"):
        parser.add_argument("--" + name, type=lambda p: Path(p).resolve(), required=True)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--policy", choices=("default", "portable"))
    mode.add_argument("--replay-o", action="store_true", help="require the native O binaries")
    parser.add_argument("--list-add", action="store_true", help="require managed List<int>.Add roots")
    opts = parser.parse_args()
    if opts.replay_o and opts.list_add:
        parser.error("--list-add requires --policy, the pinned O hosts use native List.Add")
    if opts.replay_o:
        opts.policy = "portable"
    require(not any(k.upper() in ("DOTNET_ENABLEHWINTRINSIC", "COMPLUS_ENABLEHWINTRINSIC")
                    for k in os.environ), "remove external hardware overrides")
    opts.out.mkdir(parents=True)
    prior.public(opts.baseline, None, "O")
    check_negatives()
    images = probe.checked_images(opts.runtime)
    hosts = [opts.hosts / (name + ".exe") for name in ("priority_plain", "bcl_audit_host")]
    errors = []
    summary = {"policy": opts.policy, "replay_o": opts.replay_o, "errors": errors}
    if opts.list_add:
        summary["list_add"] = True
    for case in prior.PUBLIC:
        summary[case] = capture_case(opts, case, images, hosts, errors)
    (opts.out / "summary.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf8")
    if errors:
        parser.exit(1, f"{len(errors)} failed captures. First failure {errors[0]}\n")
    print("PASS", "O native baseline only" if opts.replay_o else "managed " + opts.policy,
          "and native missing-Linq controls")


if __name__ == "__main__":
    main()
