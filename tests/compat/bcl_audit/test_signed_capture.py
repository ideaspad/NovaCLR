"""Verify the removed-phase signed capture without running either host.

Pass an independently reviewed SHA256 of signed/inputs.sha256. This binds both
host identities, the reference tables and the caller, bridge and impostor.
"""
import argparse
from collections import defaultdict
from pathlib import Path

import signed_cases as signed
from migration import require


def table(path):
    return [line.split("\t") for line in path.read_text("ascii").splitlines()]


def inputs(root, pin):
    manifest = root / "inputs.sha256"
    require(signed.digest(manifest) == pin, "wrong signed capture")
    client = "caller/bin/Release/net10.0/SignedClient.dll"
    bridge = "bridge/bin/Release/net10.0/SignedBridge.dll"
    mismatch = "mismatch/bin/Release/net10.0/SignedBridge.dll"
    files = [client, bridge, mismatch, "oracle.tsv", "sites.tsv"]
    hashes = dict(line.split("  ", 1)[::-1] for line in manifest.read_text("ascii").splitlines())
    for name in files:
        require(signed.digest(root / name) == hashes[name], name + " changed")
    require(signed.digest(Path(signed.__file__)) == hashes["signed_cases.py"], "signed driver changed")
    require(signed.digest((root / client).with_name("SignedBridge.dll")) == hashes[bridge],
            "caller bridge changed")
    sites = defaultdict(list)
    for name, *fields in table(root / "sites.tsv"):
        sites[name].append(fields)
    order, expected = {}, {}
    for name, calls, _, values in signed.entries():
        order[name], expected[name] = calls, values
    require(table(root / "oracle.tsv") == cases(expected), "oracle disagrees with bits")
    signed.check_sites(order, sites)
    return order, expected, sites, hashes[client], hashes[bridge]


def cases(selected):
    return [["Entry", name, *map(str, values)] for name, values in selected.items()]


def verify_group(root, label, selected, route, order, sites, client, bridge):
    def path(ext):
        return root / (label + "." + ext)

    require(table(path("tsv")) == cases(selected), label + " wrong input")
    plain = path("priority_plain.log").read_bytes()
    require(plain == path("bcl_audit_host.log").read_bytes(), label + " host disagreement")
    log = plain.decode("utf8").splitlines()
    diagnostics = iter(line for line in log if "invoke:" in line)
    passes, failures, actual = [], [], {}
    results = [["entry", "input", "expected", "actual_or_sentinel", "abi_status"]]
    for name, values in selected.items():
        mode = "reject" if label == "mismatch" and name.startswith("Foreign_") else route
        if mode != "reject":
            passes.append(f"PASS Entry::{name} {len(signed.INPUTS)}")
        for x, value, pair in zip(signed.INPUTS, values, signed.answers(name, values, mode), strict=True):
            got, code = actual[name, x] = pair
            results.append([name, str(x), str(value), str(got), str(code)])
            if code:
                failures.append(f"Entry::{name} input={x} expected={value} actual={got} status={code}")
                failures.append(next(diagnostics, ""))
    require(table(path("results.tsv")) == results, label + " wrong result table")
    counts = f"NovaCLR priority methods={len(selected)} rows={len(actual)} exceptions=0"
    require(log == [*passes, counts, *failures], label + " wrong host transcript")
    # check_group also checks every diagnostic against its exact method, IL and reason.
    return signed.check_group(root, label, "removed", selected, route, actual,
                              table(path("dispatch.tsv")), table(path("managed.tsv")),
                              order, sites, client, bridge)


def verify(root, pin):
    order, expected, sites, client, bridge = inputs(root, pin)
    summary = [["phase", "group", "passed", "status5", "dispatch_rows", "managed_events", "bitcast_services"]]
    for label, selected, _, route in signed.batches(expected, "removed", [], None, None):
        counts = verify_group(root, label, selected, route, order, sites, client, bridge)
        summary.append(["removed", label, *map(str, counts)])
    require(table(root / "summary.tsv") == summary, "wrong signed summary")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("signed", type=Path)
    parser.add_argument("--sha256", required=True)
    args = parser.parse_args()
    verify(args.signed, args.sha256)
    print("PASS signed host transcripts, input, results, dispatch, managed events and summary")
