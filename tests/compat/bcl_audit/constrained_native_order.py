"""Exercise the closed Int32 MaxNative and MinNative default bodies on both pairs of hosts.

Pass --baseline OLD --hosts NEW --runtime FX --priority DIR --ledger PRIOR_CSV
--out FRESH. Optional --replay REFERENCE --probe EXE --wide-reference Z89
--number-reference Z122. All references are inputs. Only --out is written.
"""
import argparse
from pathlib import Path
import subprocess

import constrained_number_order as previous
from constrained_order_priority import CLIENT, CASES
from decimal_cases import CORE, INPUTS, PROJECT, digest, invoke
from external_cases import build
from migration import require
from native_order_records import NativeSite, read_maps
from priority_native_order import BINDINGS, SAMPLE, compare, declarations
from scalar_cases import args as runtime_args, framework


SOURCE = Path(__file__).with_name("ConstrainedNativeOrder.cs.in")
DLL = Path("client/bin/Release/net10.0/ConstrainedNativeOrder.dll")
APP = "7acc631ad0f37eeabda88b8470969302ccbce41717c8c37554c80f2e34a6a288"
EXPECTED = {
    "oracle.tsv": "d230de465aed7385e0e53e4a9d7dfa9e257ef8a27d1c34dc74bff102bc2985bc",
    "sites.tsv": "b5db516b1bee34c27df316b597f0f650e6c44d3bc044e7d58f3ade1fa8dc23d5",
    "priority-sites.tsv": "60bbae2b6389f683b61cc66e4c90440cd8f149846d98b5b387a0a2e8885acbab",
}
LEGACY = "3088184525437408bd3ed498a6e040305aee5c750cfa71ab1691c3bac41d58ca"


def prepare(folder, priority, replay):
    dll = folder / DLL
    if not replay:
        project = "<OutputType>Exe</OutputType>" + PROJECT
        actual = build(folder / "client", "ConstrainedNativeOrder", SOURCE.read_text(encoding="utf8"), project)
        require(actual == dll, "wrong caller")
        for name, extra in (("sites.tsv", []), ("priority-sites.tsv", [priority / "Priority.dll"])):
            proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", dll, *extra],
                                  capture_output=True, check=True, timeout=120)
            (folder / name).write_bytes(proc.stderr)
            if not extra:
                (folder / "oracle.tsv").write_bytes(proc.stdout)
            else:
                require(not proc.stdout, "expected metadata only")
    require(digest(dll) == APP and all(digest(folder / k) == v for k, v in EXPECTED.items()), "wrong fixture")
    records = [line.split("\t") for line in (folder / "oracle.tsv").read_text().splitlines()]
    answers = {row[1]: list(map(int, row[2:])) for row in records}
    require(len(answers) == 11 and all(len(v) == len(INPUTS) for v in answers.values()), "invalid oracle")
    sites = read_maps(folder)
    require(tuple(sites["Range"]) == BINDINGS, "wrong Priority mapping")
    return dll, answers, sites


def visits(name, value):
    if name == "Tie":
        return ["High", "Low"]
    return previous.visits(name, value)


def capture(hosts, out, label, loads, fixture):
    dll, answers, _ = fixture
    result, _, managed = invoke(hosts, out, label, loads, dll, answers)
    for name, values in answers.items():
        for value, expected in zip(INPUTS, values):
            require(result[name, value] == (expected, 0), f"{label} {name} {value}")
    return out / (label + ".dispatch.tsv"), managed


def application(before, after, out, images, fixture):
    _, answers, sites = fixture
    unloaded, unexecuted = capture(before, out, "none-before", [], fixture)
    control, events = capture(after, out, "none-after", [], fixture)
    prior, legacy = capture(before, out, "before", images, fixture)
    changed, current = capture(after, out, "after", images, fixture)
    require(digest(unloaded) == digest(control) == digest(prior) == LEGACY and
            not any(p.stat().st_size for p in (unexecuted, events, legacy)), "changed unloaded or prior controls")
    dispatch = prior.read_bytes().splitlines(keepends=True)
    required = []
    start = 0
    for name in answers:
        entry = "Entry::" + name
        for value in INPUTS:
            for use in visits(name, value):
                for site in sites[use]:
                    index = dispatch.index(site.call(entry), start)
                    require(dispatch[index + 1] == site.service(entry), "wrong service")
                    dispatch[index + 1] = site.result(entry)
                    start = index + 2
                    required.extend(site.events(entry, APP))
    require(len(dispatch) == 298 and b"".join(dispatch) == changed.read_bytes(), "wrong application routing")
    require(len(required) == 304 and b"".join(required) == current.read_bytes(), "wrong linked frames")
    print("PASS 55 loaded and 55 unloaded inputs per host pair, 76 defaults, 76 comparisons, 10 floating controls")


def prior_application(reference, before, after, out, images, priority):
    fixture = previous.prepare(reference.resolve(), priority, True)
    prior, legacy = capture(before, out, "number-before", images, fixture)
    changed, current = capture(after, out, "number-after", images, fixture)
    require(digest(prior) == "b984b4a723ba0272504009d8a0b0bde82166ed839a3275e0fe67ea99e0ecc3dc" and
            digest(legacy) == "091f5abb66c39b13a6cdf209322be89486516f090ae6ef87b4476522e1562fd8",
            "wrong Number baseline")
    high = NativeSite("Entry::Default", "06000006", "IL_0002", "0A000010", "MaxNative")
    low = NativeSite("Entry::Default", "06000006", "IL_001A", "0A000012", "MinNative")
    dispatch = prior.read_bytes().splitlines(keepends=True)
    expected = []
    start = seen = 0
    entry = "Entry::Defaults"
    for row in legacy.read_bytes().splitlines(keepends=True):
        if row.startswith(entry.encode() + b"\t"):
            site = (high, low)[seen % 2]
            index = dispatch.index(site.call(entry), start)
            require(dispatch[index + 1] == site.service(entry), "wrong Number service")
            dispatch[index + 1] = site.result(entry)
            start = index + 2
            if seen % 2:
                expected.append(row)
            expected.extend(site.events(entry, previous.APP))
            if not seen % 2:
                expected.append(row)
            seen += 1
        else:
            expected.append(row)
    require(seen == 10 and b"".join(dispatch) == changed.read_bytes(), "wrong Number dispatch")
    require(len(expected) == 233 and b"".join(expected) == current.read_bytes(), "wrong Number events")
    print("PASS 55 prior Number inputs, 303 dispatches, 193 retained events, 40 new events")


def fixed(hosts, folder, images, priority):
    folder.mkdir()
    entries = SAMPLE
    data = (priority / "cases.tsv").read_bytes().splitlines(keepends=True)
    subset = [s for s in data if "::".join(s.decode("utf8").split("\t")[:2]) in entries]
    require(len(subset) == 5 and len(images) == 3 and digest(images[0]) == previous.VB, "wrong fixed sample")
    sample = folder / "cases.tsv"
    sample.write_bytes(b"".join(subset))
    inputs = [*runtime_args(images), priority / "Priority.dll", sample]
    for role in ("priority_plain", "bcl_audit_host"):
        output = [] if role == "priority_plain" else [folder / "audit.tsv", folder / "managed.tsv"]
        proc = subprocess.run([hosts / (role + ".exe"), *inputs, *output], capture_output=True, timeout=240)
        (folder / (role + ".log")).write_bytes(proc.stdout)
        (folder / (role + ".err")).write_bytes(proc.stderr)
        require(not proc.returncode and not proc.stderr, "failed fixed sample")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("baseline", "hosts", "runtime", "priority", "ledger", "out", "replay", "probe", "wide-reference", "number-reference"):
        parser.add_argument("--" + name, type=Path, required=name not in ("replay", "probe", "wide-reference", "number-reference"))
    args = parser.parse_args()
    target = args.out.resolve()
    target.mkdir(parents=True)
    priority_root = args.priority.resolve()
    require(digest(priority_root / "Priority.dll") == CLIENT and digest(priority_root / "cases.tsv") == CASES,
            "wrong Priority input")
    prior_hosts, current_hosts = args.baseline.resolve(), args.hosts.resolve()
    framework_paths = framework(args.runtime.resolve())
    require(digest(framework_paths[1]) == CORE, "wrong runtime")
    inputs = prepare(args.replay.resolve() if args.replay else target, priority_root, bool(args.replay))
    application(prior_hosts, current_hosts, target, framework_paths, inputs)
    all_images = [args.runtime.resolve() / "Microsoft.VisualBasic.Core.dll", *framework_paths]
    fixed(prior_hosts, target / "fixed-before", all_images, priority_root)
    fixed(current_hosts, target / "fixed-after", all_images, priority_root)
    compare(target / "fixed-before", target / "fixed-after", True)
    declarations(args.ledger, target / "observations.csv")
    if args.wide_reference:
        previous.wide_check(args.wide_reference, current_hosts, target, framework_paths, priority_root)
    if args.number_reference:
        prior_application(args.number_reference, prior_hosts, current_hosts, target, framework_paths, priority_root)
    if args.probe:
        proof = subprocess.run([args.probe.resolve(), inputs[0], *framework_paths], capture_output=True, timeout=240)
        (target / "probe.log").write_bytes(proof.stdout + proof.stderr)
        require(not proof.returncode, (proof.stdout + proof.stderr).decode("utf8"))
        print(proof.stdout.decode("utf8").strip())
