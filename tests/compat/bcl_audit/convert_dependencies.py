"""Verify Convert dependency failures and recovery on the original C ABI handles.

Run from the checkout root with --probe EXE --out NEW and four directories
produced by convert_numeric.py (--leaf, --range, --edge, --casts in order of
the default, --checked, --edges and --casts modes). Optional --before EXE
checks the old primitive service independently. It never relaxes --probe.
"""
import argparse
from collections import Counter
from contextlib import closing
from dataclasses import dataclass
import hashlib
import json
from pathlib import Path
import shutil
import subprocess

from convert_numeric import CASTS, PROGRAM, TAGS, methods, program
from priority_joint import Image, check
from scalar_leaf import RUNTIME, rows
from sum_il import PATCH, check_files


GROUPS = {"leaf": None, "range": "range", "edge": "range", "casts": "casts"}
LANES = {
    "facade-first": ("missing", "facade", "both", "duplicate-facade"),
    "core-first": ("missing", "core", "both", "duplicate-core"),
    "version": ("wrong", "both"),
}
UNTOUCHED = [-781911, -781912, -781913, -781914, -781915]
BITS = {"Single": ("SingleToInt32Bits", "0001080c"), "Double": ("DoubleToInt64Bits", "00010a0d")}


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def wrong_version(facade, out):
    # Keep the name, key and PE layout. Only change the AssemblyDef major version.
    with closing(Image(facade, RUNTIME[facade.name])) as image:
        check(image.assembly == "System.Runtime" and image.version == "10.0.0.0", "unexpected facade")
        offset = image.tables[32][0] + 4
    altered = bytearray(facade.read_bytes())
    altered[offset] = 9
    path = out / "wrong" / facade.name
    path.parent.mkdir()
    path.write_bytes(altered)
    with closing(Image(path, digest(path))) as image:
        check(image.assembly == "System.Runtime" and image.version == "9.0.0.0", "bad version control")
    return path


def verify_call(app, source, il, member, owner, target, signature):
    check(member.startswith("0A") and len(member) == 8, "expected MemberRef")
    code, operand = app.site(source, il, member)
    check(code.startswith("28") and operand == (target, signature, ""), f"wrong call {source} {il}")
    parent = app.row(10, int(member[2:], 16))[0]
    check(parent & 7 == 1, "expected TypeRef")
    scope, name, namespace = app.row(1, parent >> 3)
    check((app.string(namespace), app.string(name)) == ("System", owner) and scope & 3 == 2,
          "wrong MemberRef owner or scope")
    ref = app.row(35, scope >> 2)
    check(ref[:5] == (10, 0, 0, 0, 0) and app.string(ref[6]) == "System.Runtime" and
          not app.string(ref[7]) and app.blob(ref[5]).hex() == "b03f5f7f11d50a3a", "wrong AssemblyRef")


@dataclass
class Case:
    name: str
    src: str
    dst: str
    source: str
    il: str
    token: str
    outcomes: str
    expected: list[int]


def read_cases(data, label, app, core):
    group = GROUPS[label]
    check((data / (PROGRAM + ".cs")).read_text(encoding="ascii") == program(group, label == "edge"),
          f"{label}: stale source")
    sites = rows(data / "sites.tsv")
    oracle = rows(data / "oracle.tsv")
    cases = []
    for (name, src, dst), site, values in zip(methods(group), sites, oracle, strict=True):
        caller, source, il, member, token, outcomes = site
        check(caller == name and values[:2] == [PROGRAM, name] and len(values) == 7 and
              len(outcomes) == 5 and set(outcomes) <= {"R", "X"}, f"wrong oracle {name}")
        if label == "casts":
            check(outcomes == "XXXXX" and token == CASTS[name][0], f"wrong cast {name}")
        entry = app.method(source)
        target = core.method(token)
        sig = bytes([0, 1, TAGS[dst], TAGS[src]])
        check(entry.ordinary_il() and entry.full_name == PROGRAM + "::" + name and
              entry.signature == bytes([0, 1, 8, 8]), f"wrong caller {name}")
        check(target.ordinary_il() and target.full_name == "System.Convert::To" + dst and
              target.signature == sig, f"wrong overload {name}")
        verify_call(app, source, il, member, "Convert", "To" + dst, sig.hex())
        if dst in BITS:
            # On old builds only this subsequent call may reject an unregistered dependency.
            pos = int(il[3:], 16) + 5
            bits = int.from_bytes(entry.code[pos + 1:pos + 5], "little")
            verify_call(app, source, f"IL_{pos:04X}", f"{bits:08X}", "BitConverter", *BITS[dst])
        cases.append(Case(name, src, dst, source, il, token, outcomes, list(map(int, values[2:]))))
    return cases


def rejection(case, label, phase, before):
    absent = phase in ("missing", "core")
    if phase == "both":
        return None
    if before and absent and case.name != "Int32ToInt32":
        if case.dst not in BITS:
            return None
        return f"IL_{int(case.il[3:], 16) + 5:04X}", "unbound external method"
    # The scalar and typed binders use distinct diagnostics at the same IL call.
    if label == "leaf" and case.src not in ("Int32", "Single", "Double"):
        if absent or case.src == "Boolean" or case.dst in ("Boolean", "Single", "Double"):
            return case.il, "unsupported MemberRef call"
        return case.il, "unresolved linked MemberRef"
    if absent:
        return case.il, "unbound external method"
    if phase.startswith("duplicate-"):
        return case.il, "assembly: ambiguous identity"
    return case.il, "assembly: missing identity"


def verify_report(report, cases, label, before):
    expected = ((lane, phase, case) for lane, phases in LANES.items() for phase in phases for case in cases)
    handles = {}
    counts = Counter()
    for (lane, phase, case), row in zip(expected, rows(report), strict=True):
        key = f"{label}/{lane}/{phase}/{case.name}"
        check(len(row) == 12 and row[:3] == [lane, phase, case.name], f"wrong row {key}")
        handle, status, single, batch = row[3:7]
        actual = list(map(int, row[7:]))
        check(0 < int(handle) < 2**64 - 1 and handles.setdefault((lane, case.name), handle) == handle,
              f"changed handle {key}")
        failure = rejection(case, label, phase, before)
        if failure:
            il, reason = failure
            diag = f"0x{case.source} {il}: {reason} [{PROGRAM}.dll!{PROGRAM}.{case.name}]"
            check(status == "5" and actual == UNTOUCHED and single == "invoke: " + diag and
                  batch == "invoke: row=0 " + diag, f"expected rejection {key}: {row}")
            counts["rejected"] += 1
            if il != case.il:
                counts["rejected_at_bitconverter"] += 1
            continue
        check((status, single, batch) == ("0", "-", "-"), f"expected success {key}: {row}")
        if phase == "both":
            check(actual == case.expected, f"wrong recovery {key}: {actual} vs {case.expected}")
            counts["recovered"] += 1
        else:
            check(before and phase in ("missing", "core"), f"unregistered success {key}")
            counts["unregistered_success"] += 1
            for got, wanted, kind in zip(actual, case.expected, case.outcomes, strict=True):
                if got != wanted:
                    check(kind == "X", f"unexpected old value {key}: {actual} vs {case.expected}")
                    counts["different_fault_values"] += 1
    for lane in LANES:
        check(len({handles[lane, case.name] for case in cases}) == len(cases), "aliased method handles")
    return counts


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--probe", type=Path, required=True)
    parser.add_argument("--before", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    for label in GROUPS:
        parser.add_argument("--" + label, required=True, type=Path)
    args = parser.parse_args()
    out = args.out.resolve()
    out.mkdir(parents=True)
    dotnet = Path(shutil.which("dotnet")).resolve(strict=True)
    runtime = dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH
    check_files(runtime, RUNTIME)
    facade = runtime / "System.Runtime.dll"
    core = runtime / "System.Private.CoreLib.dll"
    wrong = wrong_version(facade, out)
    probes = {"after": args.probe.resolve(strict=True)}
    if args.before:
        probes["before"] = args.before.resolve(strict=True)
    totals = {name: Counter() for name in probes}
    summary = {"runtime": RUNTIME, "probes": {name: digest(host) for name, host in probes.items()},
               "groups": {}, "totals": totals}
    overloads = {}
    for label in GROUPS:
        data = getattr(args, label).resolve(strict=True)
        work = out / label
        work.mkdir()
        dll = data / (PROGRAM + ".dll")
        with closing(Image(dll, digest(dll))) as app, closing(Image(core, RUNTIME[core.name])) as image:
            cases = read_cases(data, label, app, image)
        for case in cases:
            check(overloads.setdefault((case.src, case.dst), case.token) == case.token, "changed overload")
        # Regenerate the oracle and call sites in a fresh directory. Never append to the supplied files.
        with (work / "oracle.tsv").open("xb") as stream:
            subprocess.run([dotnet, "exec", "--fx-version", PATCH, dll], cwd=work,
                           stdout=stream, timeout=120, check=True)
        for name in ("oracle.tsv", "sites.tsv"):
            check(rows(work / name) == rows(data / name), f"{label}: stale {name}")
        result = {"dll": digest(dll), "methods": len(cases), "inputs": 5 * len(cases)}
        for name, host in probes.items():
            report = work / (name + ".tsv")
            proc = subprocess.run([host, dll, work / "oracle.tsv", facade, core, wrong],
                                  cwd=work, capture_output=True, timeout=600)
            report.write_bytes(proc.stdout)
            (work / (name + ".err")).write_bytes(proc.stderr)
            check(not proc.returncode and not proc.stderr, f"{label}/{name}: failed probe {proc.stderr!r}")
            result[name] = verify_report(report, cases, label, name == "before")
            totals[name].update(result[name])
        summary["groups"][label] = result
        print(label, result, flush=True)
    check(set(overloads) == {(src, dst) for src in TAGS for dst in TAGS} and
          len(set(overloads.values())) == 144, "incomplete overload set")
    check(totals["after"] == {"rejected": 1449, "recovered": 621}, "wrong registration totals")
    if args.before:
        check(totals["before"] == {"rejected": 903, "rejected_at_bitconverter": 72, "recovered": 621,
                                   "unregistered_success": 546, "different_fault_values": 858},
              "wrong old service profile")
    summary["overloads"] = len(overloads)
    check_files(runtime, RUNTIME)
    (out / "summary.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf8")
    print("overloads", len(overloads), totals)


if __name__ == "__main__":
    main()
