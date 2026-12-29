"""TASK-029/054. Validate closed INumber<T> calls in a new application and existing Priority.

Run from the checkout root with --hosts NEW --baseline OLD --priority PRIOR --runtime FX
--out FRESH. Optionally pass --probe constrained_order_probe.exe and --replay OLD_REFERENCE.
The reference requires the pinned Windows x64 .NET 10.0.14 implementation and C# 14.
Neither the .NET reference nor the test driver invokes any Priority method.
"""
import argparse
from pathlib import Path
import subprocess

from constrained_order_priority import CASES, CLIENT
from decimal_cases import CORE, INPUTS, PROJECT, digest, invoke
from external_cases import build
from migration import require
from scalar_cases import args as runtime_args, framework
from wide_order_negative import rejected
from wide_order_records import CONTROLS, join, load, rows, write_observed


SOURCE = Path(__file__).with_name("ConstrainedWideOrder.cs.in")
DLL = Path("client/bin/Release/net10.0/ConstrainedWideOrder.dll")
APP = "c5525963f2ef1e89acace8d39951bd9463744e346becee6adf3e8593acfbadb2"
VB = "578203d4915aa43283a3d6fa1083f4b80f333ef544e39ff0fcfdada1b7499a7d"
FIXED = {
    "oracle.tsv": "08cc0167bbddf490c58ecc304207f8a11022dc040ab2af19eb0adfc37ffb010b",
    "sites.tsv": "bb71178810c1fc61d3e8da06e58e9f492b028b4566810365d03948538327742f",
    "priority-sites.tsv": "8deaadcf6d89b74cb34817bc64529d80ff135607ff434672a44d909ff3a4f653",
}
PRIORITY = {
    "priority_plain.log": "e6c86c5692104ad357e0f7e39edf988dbbc68219d3e9f66d8efe26f9d20e40a4",
    "audit.tsv": "cb60c368d2d9b172f3e24d20408b2d75b8b9b9a08d5019a946d00e1b9ca4e337",
    "managed.tsv": "fcd5c556b6b595abc3e3496d7d6792ea3f061a1ca1eb1d12cf3a57e70fee4a3c",
}


def reference(directory, priority, replay):
    client = directory / DLL
    if not replay:
        code = SOURCE.read_text(encoding="utf8")
        built = build(directory / "client", "ConstrainedWideOrder", code, "<OutputType>Exe</OutputType>" + PROJECT)
        require(client == built, "unexpected caller")
        for label, extra in (("sites", []), ("priority-sites", [priority])):
            response = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", client, *extra],
                                      check=True, capture_output=True, timeout=120)
            (directory / (label + ".tsv")).write_bytes(response.stderr)
            if extra:
                require(not response.stdout, "expected metadata only")
            else:
                (directory / "oracle.tsv").write_bytes(response.stdout)
    require(digest(client) == APP, "unexpected application")
    require(all(digest(directory / name) == expected for name, expected in FIXED.items()), "wrong reference")
    oracle = {row[1]: list(map(int, row[2:])) for row in rows(directory / "oracle.tsv")}
    require(len(oracle) == 22 and all(len(v) == len(INPUTS) for v in oracle.values()), "wrong oracle dimensions")
    return client, oracle, load(directory / "sites.tsv", 56), load(directory / "priority-sites.tsv", 5)


def priority_run(hosts, runtime, images, priority, out, sites):
    out.mkdir()
    entries = {item.entry for item in sites}
    data = (priority / "cases.tsv").read_bytes().splitlines(keepends=True)
    sample = [row for row in data if "::".join(row.decode("utf8").split("\t")[:2]) in entries]
    require(len(entries) == len(sample) == 3, "wrong fixed entry set")
    (out / "cases.tsv").write_bytes(b"".join(sample))
    vb = runtime / "Microsoft.VisualBasic.Core.dll"
    require(digest(vb) == VB, "wrong Visual Basic runtime")
    inputs = [*runtime_args([vb, *images]), priority / "Priority.dll", out / "cases.tsv"]
    for name in ("priority_plain", "bcl_audit_host"):
        traces = [out / "audit.tsv", out / "managed.tsv"] if name == "bcl_audit_host" else []
        proc = subprocess.run([hosts / (name + ".exe"), *inputs, *traces], capture_output=True, timeout=180)
        (out / (name + ".log")).write_bytes(proc.stdout)
        (out / (name + ".err")).write_bytes(proc.stderr)
        require(not proc.returncode and not proc.stderr and
                proc.stdout.splitlines()[-1] == b"NovaCLR priority methods=3 rows=15 exceptions=0", "fixed failures")
    require((out / "priority_plain.log").read_bytes() == (out / "bcl_audit_host.log").read_bytes(),
            "different fixed results")
    require(all(digest(out / name) == stamp for name, stamp in PRIORITY.items()), "changed fixed capture")
    return join(sites, rows(out / "audit.tsv"), rows(out / "managed.tsv"), CLIENT, priority=True)


def application(hosts, out, label, images, fixture, current):
    client, oracle, sites, _ = fixture
    actual, audit, managed = invoke(hosts, out, label, images, client, oracle)
    for (method, value), (result, status) in actual.items():
        allowed = bool(images) and current or ("Entry::" + method in CONTROLS and (images or method != "Direct"))
        if allowed:
            require(not status and result == oracle[method][INPUTS.index(value)], label + " result " + method)
        else:
            require(status == 5 and result == -2147483648, label + " rejection " + method)
    records = [tuple(row) for row in audit], rows(managed)
    visits = join(sites, *records, APP) if current and images else None
    if not current or not images:
        require(all(r[4] in CONTROLS for r in records[0]) and all(r[0] in CONTROLS for r in records[1]),
                "unexpected dispatch from an unsupported method")
    if not images:
        require(not records[1], "unloaded call entered a body")
    print("PASS", label, "inputs", len(actual), "rejected", sum(bool(code) for _, code in actual.values()),
          "dispatch", len(records[0]), "events", len(records[1]), flush=True)
    return records, visits


def controls(records):
    dispatch, events = records
    return [r for r in dispatch if r[4] in CONTROLS], [r for r in events if r[0] in CONTROLS]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("hosts", "baseline", "priority", "runtime", "out", "probe", "replay"):
        parser.add_argument("--" + name, type=Path, required=name not in ("probe", "replay"))
    args = parser.parse_args()
    out = args.out.resolve()
    priority = args.priority.resolve()
    images = framework(args.runtime.resolve())
    require(digest(images[1]) == CORE and digest(priority / "Priority.dll") == CLIENT and
            digest(priority / "cases.tsv") == CASES, "wrong runtime or Priority")
    out.mkdir(parents=True)
    fixture = reference(args.replay.resolve() if args.replay else out, priority / "Priority.dll", bool(args.replay))
    before, after = args.baseline.resolve(), args.hosts.resolve()
    original = application(before, out, "before", images, fixture, False)[0]
    records, visits = application(after, out, "after", images, fixture, True)
    require(controls(records) == original and len(original[1]) == 80, "control route altered")
    unloaded = application(before, out, "none-before", [], fixture, False)[0]
    require(application(after, out, "none-after", [], fixture, True)[0] == unloaded, "unloaded route altered")
    fixed = priority_run(before, args.runtime, images, priority, out / "fixed-before", fixture[3])
    require(priority_run(after, args.runtime, images, priority, out / "fixed-after", fixture[3]) == fixed,
            "changed Priority dispatches")
    count = rejected(fixture[2], *records, APP)
    capture = out / "fixed-after"
    count += rejected(fixture[3], rows(capture / "audit.tsv"), rows(capture / "managed.tsv"), CLIENT, True)
    print("PASS rejected", count, "corrupted dispatches and events")
    write_observed(out / "observed-order.csv", [("application", APP, visits), ("Priority", CLIENT, fixed)])
    if args.probe:
        response = subprocess.run([args.probe.resolve(), fixture[0], *images, "--wide"],
                                  capture_output=True, timeout=360)
        (out / "probe.log").write_bytes(response.stdout + response.stderr)
        require(not response.returncode, (response.stdout + response.stderr).decode("utf8"))
        print(response.stdout.decode("utf8").strip())
    print("PASS application 248 new entries, 228 nested, 27 concrete targets, no default body")
    print("PASS fixed Priority subset 792 dispatches, 198 events unchanged, I4=14 float=10")
    print("observations", digest(out / "observed-order.csv"))


if __name__ == "__main__":
    main()
