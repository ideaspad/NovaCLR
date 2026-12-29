"""Check the Priority host delta from the December 27 working tree (Windows x64 10.0.14).

The December 26 bcl-signed dispatch digest differs. The managed stream is identical.
Run from the checkout root. --previous is the baseline priority directory containing
Priority.dll, cases.tsv, trace.tsv, audit.log, audit.tsv and managed.tsv. Use --hosts
and --out for a fresh two-host run, or --probe for its offline replay. List each
expected migration explicitly with --promote. Without flags, require identical paths.
--prefer additionally checks an IL-first audit run against the removal build.
This tests individual calls and their subtrees. It does not publish a new ledger.
"""
import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from dataclasses import replace
from itertools import zip_longest
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path.cwd() / "tools/compat/bcl_audit"))
import mixed_counts
import report
from linked_events import LinkedFrame, parse_events, require
from mixed_returns import CORE_SHA
from classification_cases import PREDICATES, children
from scale_meta import DEFINITIONS as SCALE
from scale_returns import review_scale_direct
from test_mixed_delta import prior_root, read, reject


# Same input assembly, oracle, trace and typed events as bcl-signed. Keep the newer
# baseline separate so the frozen audit cannot report this as the historical build.
BASELINE_DISPATCH = "4b9d3432efad8a4b7d47eea8d1c191531605fd781dafd7df5071bd4da5849c11"
CHOICES = {"decimal", "bigmul", "span-i4", "classification"}
SCALE_GROUPS = {"060003F1": "decimal", "060003F3": "decimal",
                "0600063E": "bigmul", "06001CD9": "span-i4"}


def declarations():
    methods = mixed_counts.declarations(7, None)
    groups = dict(SCALE_GROUPS)
    for name, (single, double, code) in PREDICATES.items():
        for width, token, kind in (("Double", double, "0D"), ("Single", single, "0C")):
            methods[token] = dict(token=token, task="TASK-034", type="System." + width, name=name,
                                  signature=f"cc=00 arity=0 required=1 ({width})->Boolean",
                                  handler=f"MathScalar/0000{code}{kind}")
            groups[token] = "classification"
    return methods, groups


def inventory(old, promote):
    report.check_builtin(Path.cwd())
    require(report.digest(old / "audit.tsv") == BASELINE_DISPATCH, "wrong baseline dispatch")
    require(report.digest(old / "managed.tsv") == report.SIGNED["priority/managed.tsv"],
            "wrong baseline managed events")
    methods, groups = declarations()
    bindings, _ = mixed_counts.bindings_for(methods)
    visits, calls = mixed_counts.direct_visits(old, bindings)
    wanted = {site: token for site, (token, element, _) in calls.items()
              if groups[token] in promote and element in ("", "Int32")}
    require({groups[token] for token in wanted.values()} == promote, "missing expected group")
    return wanted, visits


def method_name(token):
    if token in SCALE_GROUPS:
        return "::".join(SCALE[token][:2])
    for name, (single, double, _) in PREDICATES.items():
        if token in (single, double):
            return ("System.Single" if token == single else "System.Double") + "::" + name
    raise ValueError(f"unknown promoted token {token}")


def check_change(call, token, image, line, frame):
    _, site, _, raw, entry, caller = call
    name = method_name(token)
    require(line == f"{name}\t{site}\t20000\t{token}\t{entry}\t{caller}\n".encode(),
            f"wrong dispatch {call}")
    root = (entry, image, caller, site, raw, CORE_SHA, token, name)
    require(isinstance(frame, LinkedFrame) and frame.row == root and frame.outcome == "return",
            f"wrong direct root {call}")
    if token in SCALE_GROUPS:
        review_scale_direct(frame)
    else:
        actual = [event.row + (event.event,) for event in frame.events()]
        kind, op = name.removeprefix("System.").split("::")
        nested = children(entry, token, kind, op)
        expected = [root + ("enter",), *map(tuple, nested), root + ("return",)]
        require(actual == expected, f"wrong classification subtree {call}")


def controls(call, token, image, before, after, frame):
    reject(check_change, call, token, image, before, frame)
    reject(check_change, call, token, image, after, frame.row)
    reject(check_change, call, token, CORE_SHA, after, frame)
    if frame.children:
        reject(check_change, call, token, image, after, replace(frame, children=()))


def compare(old, new, promote):
    desired, visits = inventory(old, promote)
    summary = report.baseline.read_json(report.ARCHIVE / "priority-summary.json")
    expected = [f"PASS {entry} 5" for entry in summary["entries"]]
    expected.append("NovaCLR priority methods=7114 rows=35570 exceptions=0")
    for file in (old / "audit.log", new / "plain.log", new / "audit.log"):
        require(file.read_text(encoding="utf-8").splitlines() == expected, f"result drift {file}")
    prior, current = parse_events(read(old)), parse_events(read(new))
    pending = None
    changes, totals = Counter(), Counter()
    with (old / "audit.tsv").open("rb") as left, (new / "audit.tsv").open("rb") as right:
        for i, (before, after) in enumerate(zip_longest(left, right), 1):
            require(before and after, f"dispatch length changed at {i}")
            if pending:
                token = desired[pending]
                frame = next(current, None)
                check_change(pending, token, summary["dll_sha256"], after, frame)
                if not totals[token]:
                    controls(pending, token, summary["dll_sha256"], before, after, frame)
                totals[token] += 1
                changes[pending] += 1
                pending = None
                continue
            require(before == after, f"unexpected dispatch change at {i}")
            if b"\t28\t0A" in before:
                call = tuple(before.decode().rstrip().split("\t"))
                if call in desired:
                    pending = call
            elif b"\t2000" in before and before.split(b"\t")[2] in (b"20000", b"20001"):
                require(list(prior_root(prior, summary["dll_sha256"])) ==
                        list(prior_root(current, summary["dll_sha256"])), f"previous tree changed at {i}")
    require(not pending and changes == {k: visits[k] for k in desired}, "missed migrated site")
    require(next(prior, None) is None and next(current, None) is None, "extra managed root")
    for token, count in sorted(totals.items()):
        print(token, method_name(token), count)
    print(f"PASS {i} dispatch rows, {totals.total()} direct transitions, preserved earlier managed paths")


def run_hosts(old, hosts, runtime, out, *, extra_images=()):
    report.verify_runtime(runtime)
    out.mkdir(parents=True)
    args = [part for name in ("Microsoft.VisualBasic.Core", "System.Runtime", "System.Private.CoreLib")
            for part in ("--load", runtime / (name + ".dll"))]
    args.extend(part for image in extra_images for part in ("--load", image))
    args.extend([old / "Priority.dll", old / "cases.tsv"])
    binaries = [hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe"]
    hashes = {p: report.digest(p) for p in [*binaries, *extra_images, old / "Priority.dll", old / "cases.tsv"]}
    for path, digest in hashes.items():
        print(path.name, digest, flush=True)

    def capture(label, binary, *extra):
        with (out / (label + ".log")).open("xb") as log, (out / (label + ".err")).open("xb") as err:
            subprocess.run([binary, *args, *extra], check=True, stdout=log, stderr=err, timeout=1800)

    with ThreadPoolExecutor(max_workers=2) as pool:
        plain = pool.submit(capture, "plain", binaries[0])
        audit = pool.submit(capture, "audit", binaries[1], out / "audit.tsv", out / "managed.tsv")
        plain.result()
        audit.result()
    require(all(report.digest(p) == sha for p, sha in hashes.items()), "inputs changed during run")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--previous", type=Path, required=True)
    parser.add_argument("--promote", choices=sorted(CHOICES), action="append", default=[])
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--probe", type=Path)
    mode.add_argument("--hosts", type=Path)
    parser.add_argument("--prefer", type=Path)
    parser.add_argument("--runtime", type=Path)
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    if args.hosts:
        if not args.runtime or not args.out:
            parser.error("fresh runs require --runtime and --out")
        run_hosts(args.previous, args.hosts, args.runtime, args.out)
    elif args.runtime or args.out:
        parser.error("offline replay cannot use --runtime or --out")
    candidate = args.probe or args.out
    if args.prefer:
        require(args.prefer.resolve() != candidate.resolve(), "expected separate preference and removal runs")
        for name in ("audit.tsv", "managed.tsv", "audit.log"):
            require(report.digest(args.prefer / name) == report.digest(candidate / name),
                    "IL-first and removal captures differ in " + name)
    compare(args.previous, candidate, set(args.promote))
