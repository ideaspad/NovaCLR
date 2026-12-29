"""Replay the open numeric interface sites in the reviewed generic_sites report.

Use --signed FILE --hosts DIR --runtime DIR --caller Priority.dll --out NEW.
The archived trace.tsv loses execution order. Capture a new ordered audit for
the 27 affected wrappers and pair each local MethodSpec with actual visits in
its immediate helper. A native dispatch event is not an IL return or proof of
a concrete CLR interface implementation.
"""
import argparse
import json
from pathlib import Path
import shutil
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/compat/bcl_audit"))
from generic_sites import ARCHIVE, OPS, PRIORITY, baseline, digest, require
from instances import close


SIGNED = "0d76593fe061652b580e05b8c031467191ef4d053399bea35f071e2c2cc21a1e"
# The fixed inputs take different branches. A child can visit one call site
# four times even though all five inputs run. Pin the ordered
# events independently of the aggregate counts to catch drop/reorder errors.
AUDIT = "d6407fd58e06f9a5f4e001e330c93eb463112c16e99c7669c3b48892017192d2"
IMAGES = {
    "System.Runtime.dll": "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445",
    "System.Private.CoreLib.dll": "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28",
}


def index(report):
    parents, children, pairs = {}, {}, {}
    for row in report["declarations"]:
        for site in row["sites"]:
            if site["closed"]:
                continue
            require(row["module"] == "System.Private.CoreLib" and row["interface"] and row["virtual"],
                    "unexpected declaration kind")
            child = site["method"], site["offset"], site["operand"]
            require(child not in children, "ambiguous child site")
            children[child] = site
            for item in site["potential_contexts"]:
                parent = item["entry"], item["caller_method"], item["offset"], item["operand"]
                require(parents.setdefault(parent, child[0]) == child[0], "ambiguous local MethodSpec")
                require((parent, child) not in pairs, "duplicate context")
                for category in ("type_arguments", "method_arguments"):
                    actual = close(site[category], (), item["caller_arguments"])
                    require(actual == tuple(item[category]), "wrong method argument substitution")
                pairs[parent, child] = row, item
    require((len(parents), len(children)) == (54, 92), "incomplete open sites")
    return parents, children, pairs


def observe(events, parents, children, pairs):
    # For this corpus each source is a direct call from a named entry wrapper
    # into one generic helper. Stop matching at any other method or entry.
    active = None
    pending = None
    previous = None
    seen = set()
    matches = {}
    for line, raw in enumerate(events, 1):
        caller, offset, op, token, entry, method = raw.rstrip().split("\t")
        if pending is not None:
            last, name, wrapper_line, number = pending
            parent, child = last
            require((entry, method, caller) == (parent[0], child[0], name)
                    and 0x10000 < int(op, 16) < 0x20000
                    and int(child[1][3:], 16) - int(offset[3:], 16) in (0, 2, 6, 8),
                    f"missing adjacent native dispatch at line {line}")
            handler = op, token
            record = matches.setdefault(last, (handler, []))
            require(record[0] == handler, "inconsistent native target for one context")
            record[1].append((wrapper_line, number, line))
            pending = None
            previous = None
            continue
        if int(op, 16) >= 0x10000:
            if active and method == active[1]:
                require(previous == (entry, method, caller), "unpaired helper event")
            previous = None
            continue
        previous = entry, method, caller
        key = entry, method, offset, token
        if key in parents:
            require(caller == entry and op == "28", "expected direct wrapper call")
            active = key, parents[key], line
            seen.add(key)
            continue
        if active and (active[0][0], active[1]) != (entry, method):
            active = None
        child = method, offset, token
        if child not in children:
            continue
        site = children[child]
        require(active and (active[0], child) in pairs, "orphan child visit")
        require(caller == site["caller"] and OPS.get(op) == site["opcode"], "child identity mismatch")
        pending = (active[0], child), caller, active[2], line
    require(pending is None and seen == parents.keys(), "missing wrapper visits")
    require({child for _, child in matches} == children.keys(), "missing child visits")
    return matches


def summarize(matches, pairs):
    slots, instances, rows = set(), set(), []
    for pair, (handler, lines) in sorted(matches.items()):
        row, item = pairs[pair]
        parent, child = pair
        slot = row["module"], row["mvid"], row["definition"]
        slots.add(slot)
        instances.add((*slot, tuple(item["type_arguments"]), tuple(item["method_arguments"])))
        rows.append(dict(entry=parent[0], wrapper_site=parent[1:], helper_site=child,
                         caller_arguments=item["caller_arguments"], interface_slot=slot,
                         owner=row["owner"], name=row["name"], signature=row["signature"],
                         type_arguments=item["type_arguments"], method_arguments=item["method_arguments"],
                         native_event=handler[0], native_id=handler[1], audit_lines=lines))
    counts = dict(interface_slots=len(slots), closed_references=len(instances), contexts=len(rows),
                  native_dispatches=sum(len(r["audit_lines"]) for r in rows))
    missing = [dict(wrapper_site=p, helper_site=c) for p, c in sorted(pairs.keys() - matches.keys())]
    counts["unobserved_contexts"] = len(missing)
    return dict(status="ORDERED_NATIVE_DISPATCH", counts=counts, contexts=rows, unobserved=missing,
                audit_line_columns=["wrapper_call", "helper_call", "native_dispatch"])


def replay(signed, hosts, runtime, caller, out):
    report = baseline.read_json(signed, SIGNED)
    parents, children, pairs = index(report)
    summary = baseline.read_json(ARCHIVE / "priority-summary.json", PRIORITY)
    cases = caller.with_name("cases.tsv")
    require(digest(caller) == summary["dll_sha256"] and digest(cases) == summary["cases_sha256"],
            "caller or reference mismatch")
    loads = []
    for name, expected in IMAGES.items():
        image = runtime / name
        require(digest(image) == expected, f"wrong implementation: {name}")
        loads.extend(["--load", image.resolve()])
    out = out.resolve()
    out.mkdir()
    entries = {key[0] for key in parents}
    lines = [line for line in cases.read_text(encoding="utf-8-sig").splitlines()
             if "::".join(line.split("\t")[:2]) in entries]
    require(len(lines) == len(entries) == 27, "wrong case count")
    subset = out / "cases.tsv"
    subset.write_text("".join(line + "\n" for line in lines), encoding="utf-8", newline="\n")
    shutil.copyfile(caller, out / "Priority.dll")
    inputs = dict(IMAGES)
    inputs.update({"Priority.dll": summary["dll_sha256"], "signed.json": SIGNED,
                   "cases.tsv": digest(subset), "full_cases.tsv": summary["cases_sha256"]})
    for exe, extra in (("priority_plain.exe", []), ("bcl_audit_host.exe", ["audit.tsv", "managed.tsv"])):
        host = out / exe
        shutil.copyfile(hosts / exe, host)
        inputs[exe] = digest(host)
        result = subprocess.run([host, *loads, "Priority.dll", "cases.tsv", *extra],
                                cwd=out, capture_output=True, timeout=180)
        (out / (exe + ".log")).write_bytes(result.stdout + result.stderr)
        expected = [f"PASS {entry} 5" for entry in sorted(entries)]
        expected.append("NovaCLR priority methods=27 rows=135 exceptions=0")
        require(result.returncode == 0 and not result.stderr and result.stdout.decode().splitlines() == expected,
                f"{exe} did not match the reference")
    require(inputs["priority_plain.exe"] != inputs["bcl_audit_host.exe"], "duplicate hosts")
    with (out / "audit.tsv").open(encoding="utf-8") as events:
        result = summarize(observe(events, parents, children, pairs), pairs)
    result.update(inputs=inputs, audit_sha256=digest(out / "audit.tsv"),
                  managed_sha256=digest(out / "managed.tsv"))
    require(result["audit_sha256"] == AUDIT, "ordered dispatch baseline changed; review saved events")
    with (out / "contexts.json").open("x", encoding="utf-8", newline="\n") as stream:
        json.dump(result, stream, indent=2)
        stream.write("\n")
    print(result["status"], result["counts"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("signed", "hosts", "runtime", "caller", "out"):
        parser.add_argument("--" + name, required=True, type=Path)
    try:
        replay(**vars(parser.parse_args()))
    except (OSError, ValueError, KeyError, subprocess.SubprocessError) as exc:
        sys.exit(f"generic contexts rejected: {exc}")
