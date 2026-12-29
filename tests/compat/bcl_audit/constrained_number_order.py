"""Exercise the explicit Int32 MaxNumber/MinNumber bodies and compare both host pairs.

Pass --baseline OLD --hosts NEW --runtime FX --priority DIR --ledger PRIOR_CSV
--out FRESH. Optional --replay REFERENCE, --probe EXE, --wide-reference Z89_REFERENCE.
The drivers use independent .NET reference values only for the new test assembly.
"""
import argparse
from pathlib import Path
import subprocess

from constrained_order_priority import CLIENT, CASES
from decimal_cases import CORE, INPUTS, PROJECT, digest, invoke
from external_cases import build
from migration import require
from number_order_records import read_maps
from priority_number_order import RANGE, compare, declarations
from scalar_cases import args as runtime_args, framework


SOURCE = Path(__file__).with_name("ConstrainedNumberOrder.cs.in")
DLL = Path("client/bin/Release/net10.0/ConstrainedNumberOrder.dll")
APP = "8f658ba000db4e4d357821944e469095afdfed228b9727a8d27b4a6dfe843a6e"
EXPECTED = {
    "oracle.tsv": "948039e3fbffa6fc799dfcc610cf3f063377206fb2901b5a10c34b083b826f41",
    "sites.tsv": "37f8791b0ad9037df9d7be946b038eefbf28b8bf5033cfe2c15e232e79387bcf",
    "priority-sites.tsv": "3345cdbf9955b6ad5c8de6530a1478c6a172f722fb72605a414946fbd7020ad9",
}
VB = "578203d4915aa43283a3d6fa1083f4b80f333ef544e39ff0fcfdada1b7499a7d"
LOADED = "88f69cc2b4a567a3aca4742aba99c2726f7d3121ce58f721420870b36b1c94cf"
UNLOADED = "ea77c6e6d5cd0bd957ab84eddf79d45a04c80a71f5e3056dd53c1d3361a8a73b"


def prepare(folder, priority, replay):
    dll = folder / DLL
    if not replay:
        project = "<OutputType>Exe</OutputType>" + PROJECT
        actual = build(folder / "client", "ConstrainedNumberOrder", SOURCE.read_text(encoding="utf8"), project)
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
    require(tuple(sites["Range"]) == RANGE, "wrong Priority mapping")
    return dll, answers, sites


def visits(name, value):
    if name == "Before":
        return [] if value == 2147483647 else ["High"]
    if name == "Caught":
        return ["High", "Low"] if value > 0 else ["High"]
    return {"Max": ["High"], "Min": ["Low"], "Nested": ["Both"], "Repeated": ["Twice"],
            "Callback": ["High", "Low", "High"], "Scope": ["Right"], "Mixed": ["Right"],
            "Defaults": [], "Floating": []}[name]


def application(before, after, out, images, fixture):
    dll, answers, sites = fixture

    def capture(hosts, label, loads):
        result, _, managed = invoke(hosts, out, label, loads, dll, answers)
        for name, values in answers.items():
            for value, expected in zip(INPUTS, values):
                require(result[name, value] == (expected, 0), f"{label} {name} {value}")
        return out / (label + ".dispatch.tsv"), managed

    unloaded, unexecuted = capture(before, "none-before", [])
    control, events = capture(after, "none-after", [])
    require(digest(unloaded) == digest(control) == UNLOADED and
            not unexecuted.stat().st_size and not events.stat().st_size, "changed unloaded controls")
    prior, legacy = capture(before, "before", images)
    changed, current = capture(after, "after", images)
    require(digest(prior) == LOADED and digest(legacy) ==
            "a90ce6216693f8ac6834a520e444c09dd28d579253eca14680e56d5ec72bc8ab", "wrong old routing")
    audit = prior.read_bytes().splitlines(keepends=True)
    expected = []
    start = 0
    replacements = 0
    for name in answers:
        entry = "Entry::" + name
        if name == "Defaults":
            expected.extend(legacy.read_bytes().splitlines(keepends=True))
        for value in INPUTS:
            for use in visits(name, value):
                for site in sites[use]:
                    index = audit.index(site.call(entry), start)
                    require(audit[index + 1] == site.service(entry), "wrong service binding")
                    start = index + 2
                    if name == "Mixed":
                        continue  # Prior non-scalar caller retains the adapter.
                    audit[index + 1] = site.result(entry)
                    expected.extend(site.returns(entry, APP))
                    replacements += 1
    require(replacements == 61 and b"".join(audit) == changed.read_bytes(), "changed application dispatch")
    require(len(expected) == 193 and b"".join(expected) == current.read_bytes(), "wrong implementation frames")
    print("PASS 55 loaded and 55 unloaded inputs per host pair, 61 explicit calls, 122 nested, 10 old events")


def fixed(hosts, folder, images, priority):
    folder.mkdir()
    entries = {"NamedMath32Cases::GenericScale", "NumericWide32Cases::GenericRange",
               "NumericWide32Cases::GenericPositive"}
    data = (priority / "cases.tsv").read_bytes().splitlines(keepends=True)
    subset = [s for s in data if "::".join(s.decode("utf8").split("\t")[:2]) in entries]
    require(len(subset) == 3 and len(images) == 3 and digest(images[0]) == VB, "wrong fixed sample")
    sample = folder / "cases.tsv"
    sample.write_bytes(b"".join(subset))
    inputs = [*runtime_args(images), priority / "Priority.dll", sample]
    for role in ("priority_plain", "bcl_audit_host"):
        output = [] if role == "priority_plain" else [folder / "audit.tsv", folder / "managed.tsv"]
        proc = subprocess.run([hosts / (role + ".exe"), *inputs, *output], capture_output=True, timeout=240)
        (folder / (role + ".log")).write_bytes(proc.stdout)
        (folder / (role + ".err")).write_bytes(proc.stderr)
        require(not proc.returncode and not proc.stderr, "failed fixed sample")


def wide_check(reference_path, hosts, out, images, priority):
    # Only when the independent wide order extension has been integrated.
    import constrained_wide_order as wide
    fixture = wide.reference(reference_path.resolve(), priority / "Priority.dll", True)
    wide.application(hosts, out, "wide", images, fixture, True)
    require(digest(out / "wide.dispatch.tsv") ==
            "e8771be9dfa82dae9e4ede774574036a255c7cea9818bf55cf7aa4e25ce72eb9" and
            digest(out / "wide.managed.tsv") ==
            "bb70b25605f3320ac520c3d701a606b783a5865adb9ba605cdc259cb3a088e0b", "wide order regression")
    print("PASS 110 wide inputs unchanged, 924 dispatches and 1032 events")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("baseline", "hosts", "runtime", "priority", "ledger", "out", "replay", "probe", "wide-reference"):
        parser.add_argument("--" + name, type=Path, required=name not in ("replay", "probe", "wide-reference"))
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
        wide_check(args.wide_reference, current_hosts, target, framework_paths, priority_root)
    if args.probe:
        proof = subprocess.run([args.probe.resolve(), inputs[0], *framework_paths], capture_output=True, timeout=240)
        (target / "probe.log").write_bytes(proof.stdout + proof.stderr)
        require(not proof.returncode, (proof.stdout + proof.stderr).decode("utf8"))
        print(proof.stdout.decode("utf8").strip())
