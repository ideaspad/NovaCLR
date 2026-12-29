"""TASK-054 Windows x64 read-only probes for four unbound .NET 10.0.14 calls.

Run icall_cases.py --hosts HOSTS --runtime FX --out NEW [--report REPORT].
Exit 0 reproduces the specific caller-side refusals and successful controls, not VM support.
The optional report checks a frozen bcl-mixed or bcl-signed declaration inventory.
"""
import argparse
from collections import Counter
import csv
import hashlib
import json
from pathlib import Path
import subprocess

from decimal_cases import CORE, INPUTS, PROJECT, answers, invoke
from decimal_scale import table
from external_cases import build
from migration import require
from scalar_cases import framework

TEMPLATE = Path(__file__).with_name("icall") / "Probe.cs.in"
MVID = "47f87616-cc44-40db-91db-a39140060003"
INTEROP = "bde2bb33524a73e2964cd47ddf753150d685b31ebb1c4779e66ca426b2b419bf"
REPORTS = {
    "996ddc296e07bcff598d7df858d714bdc088c4ca4fd6982acdf298e43c185218",  # bcl-mixed
    "e31db595909a7cb5d4618576e6ef97ea1a97f25da9b8d2bf93013c50256a7a7e",  # bcl-signed
}
MARSHAL = "System.Runtime.InteropServices.Marshal"
JIT = "System.Runtime.JitInfo"
ENV = "System.Environment"
# CoreLib MethodDef, declaring type, method name and exact CLR signature bytes.
DEFS = {
    "0600054B": (ENV, "get_ExitCode", "000008"),
    "0600054C": (ENV, "set_ExitCode", "00010108"),
    "06004D49": (JIT, "GetCompiledILBytes", "00010A02"),
    "06004D4A": (JIT, "GetCompiledMethodCount", "00010A02"),
    "06007AFA": (MARSHAL, "AreComObjectsAvailableForCleanup", "000002"),
    "06007AD6": (MARSHAL, "GetExceptionCode", "000008"),
    "06007AD5": (MARSHAL, "GetExceptionPointers", "000018"),
}
# A supported query first makes the typed planner's own diagnostic observable.
# Discard moving JIT counts to isolate the call from Int64 conversion or formatting.
PROBES = [
    ("0600054B", ("ExitRead", "State"), 9, "=> Environment.Is64BitProcess ? Environment.ExitCode : x;"),
    ("06004D49", ("Bytes", "Volume"), 13,
     "{ if (!Environment.Is64BitProcess) return 0; JitInfo.GetCompiledILBytes(x != 0); return x; }"),
    ("06004D4A", ("Methods", "Count"), 13,
     "{ if (!Environment.Is64BitProcess) return 0; JitInfo.GetCompiledMethodCount(x != 0); return x; }"),
    ("06007AFA", ("ComAvailable", "Present"), 7,
     "=> Environment.Is64BitProcess && Marshal.AreComObjectsAvailableForCleanup() ? 1 : 0;"),
]
PROJECT_EXE = '<OutputType>Exe</OutputType><UseAppHost>false</UseAppHost>' + PROJECT


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def scope(owner):
    name = "System.Runtime.InteropServices" if owner == MARSHAL else "System.Runtime"
    return name + ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a"


def inventory(report):
    summary = report / "summary.json"
    require(digest(summary) in REPORTS, "expected the bcl-mixed or bcl-signed batch")
    hashes = json.loads(summary.read_bytes())["hashes"]
    for name in ("ledger.csv", "boundaries.csv", "migration.csv", "linked.json"):
        require(digest(report / name) == hashes[name], "wrong " + name)
    with (report / "ledger.csv").open(encoding="utf-8", newline="") as stream:
        rows = [r for r in csv.DictReader(stream) if r["static"] == "InternalCall" and r["observed"] == "UNKNOWN"]
    require(len(rows) == 6 and Counter(t for r in rows for t in r["tokens"].split()) == Counter(DEFS.keys()),
            "unknown declaration set")
    for row in rows:
        owner, name, _ = DEFS[row["tokens"].split()[0]]
        key = ("property", "ExitCode") if owner == ENV else ("method", name)
        require(row["module"] == "System.Private.CoreLib" and row["assembly_identity"] == scope(owner)
                and row["type"] == owner and (row["kind"], row["name"]) == key and row["indexed"] == "0"
                and row["task"] == ("TASK-043" if owner == MARSHAL else "TASK-048"), "declaration mismatch")
    with (report / "boundaries.csv").open(encoding="utf-8", newline="") as stream:
        targets = [r for r in csv.DictReader(stream) if r["token"] in DEFS and r["module"] == "System.Private.CoreLib"]
    require(len(targets) == 7 and all(r["mvid"] == MVID and r["body"] == "InternalCall"
            and (r["type"], r["name"]) == DEFS[r["token"]][:2] and r["direct_static_reach"] == "1"
            for r in targets), "boundary mismatch")
    print("PASS six unindexed declarations, seven CoreLib definitions, static self reach only")


def prepare(out, variant):
    wrappers, probes, calls = [], [], {}
    for target, names, il, body in (reversed(PROBES) if variant else PROBES):
        name = names[variant]
        wrappers.append(f"public static int {name}(int x) {body}")
        probes.append(f"(Entry.{name}, [0, {il}]),")
        calls[name] = target, f"IL_{il:04X}"
    code = TEMPLATE.read_text(encoding="utf-8-sig").replace("// WRAPPERS", "\n    ".join(wrappers))
    code = code.replace("// PROBES", "\n            ".join(probes))
    caller = build(out / "caller", ("ReadOnlyCalls", "OtherQueries")[variant], code, PROJECT_EXE)
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                          cwd=out, capture_output=True, timeout=120)
    (out / "oracle.tsv").write_bytes(proc.stdout)
    (out / "sites.tsv").write_bytes(proc.stderr)
    require(proc.returncode == 0, f"reference process failed, inspect {out}/sites.tsv")
    lines = [r.split("\t") for r in proc.stdout.decode().splitlines()]
    require([r[:2] for r in lines] == [["Entry", n] for n in ("Scalar", *calls, "Normal", "Native", "Recovered")]
            and all(len(r) == 7 for r in lines), "incomplete oracle")
    return caller, calls, {row[1]: list(map(int, row[2:])) for row in lines}


CONTROLS = {
    "06000567": (ENV, "get_Is64BitProcess", "000002"),
    "0600068C": ("System.Math", "Sign", "00010808"),
    "06001683": ("System.Int32", "PopCount", "00010808"),
}


def verify_sites(text, calls):
    rows = [tuple(line.split("\t")) for line in text.splitlines()]
    require(rows[:1] == [("core", MVID, CORE.upper())], "wrong oracle CoreLib")
    definitions = [("definition", owner, name, token, sig) for token, (owner, name, sig) in DEFS.items()]
    require(rows[1:8] == definitions, "wrong InternalCall signature")
    expected = {(n, "IL_0000"): "06000567" for n in (*calls, "Native", "Recovered")}
    expected.update({(n, il): target for n, (target, il) in calls.items()})
    expected["Native", "IL_000A"] = "06001683"
    expected["Normal", "IL_0001"] = "0600068C"
    methods = {name: f"{0x06000001+i:08X}" for i, name in enumerate(
        (*calls, "Scalar", "Normal", "Native", "Recovered"))}
    sites, references = {}, {}
    for row in rows[8:]:
        label, name, caller, il, ref, assembly, owner, member, sig, token = row
        key = name, il
        require(label == "site" and key not in sites and expected.get(key) == token, "unexpected target")
        require(methods[name] == caller and assembly == scope(owner) and (owner, member, sig)
                == (DEFS | CONTROLS)[token], "wrong implementation identity")
        require(ref.startswith("0A") and references.setdefault(token, ref) == ref, "wrong MemberRef")
        sites[key] = caller, ref
    require(sites.keys() == expected.keys() and len(set(references.values())) == 7, "missing or aliased call")
    return sites


def check_group(label, caller, calls, sites, values, actual, log, raw, frames):
    expected = {}
    diagnostics = []
    for name, answers_for_name in values.items():
        rows = answers(name, answers_for_name, "reject") if name in calls else [(n, 0) for n in answers_for_name]
        for x, (got, status), ref in zip(INPUTS, rows, answers_for_name, strict=True):
            expected[name, x] = got, status
            if status == 5:
                il = calls[name][1]
                token = sites[name, il][0]
                diagnostics += [f"Entry::{name} input={x} expected={ref} actual={got} status=5",
                                f"  invoke: 0x{token} {il}: unbound external method [{caller.name}!Entry.{name}]"]
    passed = [f"PASS Entry::{n} 5" for n in values if n not in calls]
    status = f"NovaCLR priority methods={len(values)} rows={len(expected)} exceptions=0"
    require(actual == expected and log.splitlines() == [*passed, status, *diagnostics],
            label + " wrong first rejection, status or output")
    expected_raw, expected_frames = [], []
    if label == "recovery":
        def pair(name, il, code, operation):
            token, operand = sites[name, il]
            return [["Entry::" + name, il, op, target, "Entry::" + name, token]
                    for op, target in (("28", operand), (code, operation))]

        guard = ("IL_0000", "10084", "2000001F")
        expected_raw += (pair("Native", *guard) + pair("Native", "IL_000A", "10003", "00000009")) * 5
        expected_raw += pair("Recovered", *guard) * 5
        method, operand = sites["Normal", "IL_0001"]
        expected_frames = [["Entry::Normal", digest(caller), method, "IL_0001", operand, CORE,
                            "0600068C", "System.Math::Sign"]] * 5
    require(raw == expected_raw and frames == expected_frames, label + " wrong dispatch or managed return")


def reject(change, fn, *args):
    try:
        fn(*args)
    except ValueError:
        print("REJECT", change)
        return
    raise ValueError("accepted " + change)


def exercise(hosts, images, out, variant, hashes, summary):
    caller, calls, oracle = prepare(out, variant)
    hashes.update({p: digest(p) for p in (caller, out / "sites.tsv", out / "oracle.tsv")})
    text = (out / "sites.tsv").read_text(encoding="utf-8")
    sites = verify_sites(text, calls)
    if not variant:
        for before, after, kind in [(MVID, "different", "CoreLib MVID"),
                                    ("get_ExitCode\t000008", "get_ExitCode\t000002", "signature"),
                                    ("000008\t0600054B", "000008\t0600054C", "other accessor"),
                                    ("00010A02\t06004D49", "00010A02\t06004D4A", "same signature")]:
            reject(kind, verify_sites, text.replace(before, after, 1), calls)
    queries = {name: oracle[name] for name in calls}
    for label, deps, values in (("loaded", images, queries), ("reverse", images[::-1], queries),
                                ("none", [], queries), ("recovery", images, oracle)):
        observed, raw, managed = invoke(hosts, out, label, deps, caller, values)
        log = (out / (label + ".priority_plain.log")).read_text(encoding="utf-8")
        frames = [r.split("\t") for r in managed.read_text(encoding="utf-8").splitlines()]
        params = label, caller, calls, sites, values
        check_group(*params, observed, log, raw, frames)
        if label == "loaded" and not variant:
            reject("wrong caller IL", check_group, *params, observed, log.replace("IL_0009", "IL_0008"), raw, frames)
            bad = dict(observed)
            bad["ExitRead", 0] = 0, 5
            reject("changed sentinel", check_group, *params, bad, log, raw, frames)
            reject("dispatch before refusal", check_group, *params, observed, log, [["ExitRead"]], frames)
        if label == "recovery" and not variant:
            reject("missing recovery", check_group, *params, observed, log, raw, frames[:-1])
        summary.append((out.name + "-" + label, len(observed), sum(s == 5 for _, s in observed.values()),
                        sum(s == 6 for _, s in observed.values()), sum(row[2] in ("10084", "10003") for row in raw), len(frames)))
    return {target: sites[name, il] for name, (target, il) in calls.items()}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, required=True, type=Path)
    parser.add_argument("--report", type=Path)
    opt = parser.parse_args()
    out, hosts, runtime = opt.out.resolve(), opt.hosts.resolve(), opt.runtime.resolve()
    if opt.report:
        inventory(opt.report)
    facade, core = framework(runtime)
    interop = runtime / "System.Runtime.InteropServices.dll"
    require(digest(interop) == INTEROP, "wrong interop facade")
    images = [facade, interop, core]
    out.mkdir(parents=True)
    (out / "global.json").write_text('{"sdk":{"version":"10.0.403","rollForward":"disable"}}', encoding="ascii")
    files = [*images, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe", Path(__file__), TEMPLATE]
    hashes = {p: digest(p) for p in files}
    summary = []
    runs = [exercise(hosts, images, out / folder, n, hashes, summary)
            for n, folder in enumerate(("original", "renamed"))]
    require(all(all(a != b for a, b in zip(positions, runs[1][key], strict=True))
                for key, positions in runs[0].items()), "caller or MemberRef did not move")
    require(all(digest(p) == h for p, h in hashes.items()), "inputs changed during run")
    with (out / "inputs.sha256").open("w", encoding="ascii", newline="") as stream:
        for path, value in hashes.items():
            key = path.relative_to(out).as_posix() if path.is_relative_to(out) else path.name
            stream.write(f"{value}  {key}\n")
    table(out / "summary.tsv", "group rows status5 status6 native_dispatches linked_roots", summary)
    print("PASS two callers per key, 4 unbound external targets, 160 refusals and 40 controls per host")


if __name__ == "__main__":
    main()
