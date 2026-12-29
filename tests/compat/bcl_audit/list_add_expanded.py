"""Differential, audit, refusal, and recovery verification for expanded List<T> CoreLib IL.

Covers:
  - NY19 List<int>.get_Capacity regression fix (IntGcRegression)
  - List<float> / List<double> set_Capacity, EnsureCapacity, TrimExcess, get_Item, set_Item
  - List<uint> / List<long> / List<ulong> / List<string> full .ctor / Add / capacity / indexer IL
  - List<string> GC root liveness + reclamation + Buffer.BulkMoveWithWriteBarrier + Thread.FastPollGC
  - ICollection<int>.Add / get_Count on List<int> and IList<int> coexisting with HashSet<int> and Dictionary.Keys
  - Dual-host (priority_plain + bcl_audit_host), forward & reverse load orders, refusal & recovery controls
"""
import argparse
from collections import Counter
from pathlib import Path
import re
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tests/compat/bcl_audit"))
sys.path.insert(0, str(ROOT / "tools/compat/bcl_audit"))

from decimal_cases import CORE, IMAGES, INPUTS, PROJECT, digest
from external_cases import build
from linked_events import parse_events
from list_add import COLLECTIONS
from migration import require
from scalar_cases import args as load_args

OWNER = "ListAddExpanded"
NAMES = (
    "IntGcRegression",
    "FloatCapacity",
    "FloatFaults",
    "DoubleCapacity",
    "UInt32Growth",
    "Int64Growth",
    "UInt64Growth",
    "StringGrowthGC",
    "InterfaceAdd",
    "NullReceivers",
    "Recover",
)
CLOSED_ONLY = (
    "FloatCapacity",
    "FloatFaults",
    "DoubleCapacity",
    "UInt32Growth",
    "Int64Growth",
    "UInt64Growth",
    "StringGrowthGC",
    "NullReceivers",
)
LIST = "System.Collections.Generic.List`1::"
# InterfaceAdd also traverses HashSet<int>.AddIfNotPresent and Dictionary<int,int>.TryInsert.
# Pin the Type virtual call and both constrained Int32 hash calls to .NET 10.0.14.
INTERFACE_SLOTS = (
    (CORE, "06000ACC", "IL_0001", "06000ACD", CORE, "06000880", "System.RuntimeType::IsValueTypeImpl"),
    (CORE, "0600A3D6", "IL_003D", "060006F3", CORE, "0600165D", "System.Int32::GetHashCode"),
    (CORE, "0600A333", "IL_004B", "060006F3", CORE, "0600165D", "System.Int32::GetHashCode"),
)
VIRTUAL_CALLS = {
    *INTERFACE_SLOTS,
    (CORE, "0600812F", "IL_000B", "06000B0D", CORE, "060008C0", "System.RuntimeType::get_TypeHandle"),
    (CORE, "060080FA", "IL_001C", "060007C3", CORE, "060007C5",
     "System.RuntimeFieldInfoStub::System.IRuntimeFieldInfo.get_Value"),
    (CORE, "06008170", "IL_000A", "06000B0D", CORE, "060008C0", "System.RuntimeType::get_TypeHandle"),
}


def reference(out: Path, source: Path):
    project = "<OutputType>Exe</OutputType><OutputPath>bin/Release/</OutputPath>" + PROJECT
    caller = build(out / "caller", OWNER, source.read_text(encoding="utf-8"), project)
    oracle = subprocess.run(
        ["dotnet", "exec", "--fx-version", "10.0.14", caller],
        capture_output=True,
        check=True,
        timeout=90,
    )
    require(digest(Path(oracle.stderr.decode("utf-8").strip())) == CORE, "oracle CoreLib mismatch")
    (out / "oracle.tsv").write_bytes(oracle.stdout)
    rows = {}
    for line in oracle.stdout.decode("ascii").splitlines():
        owner, name, *outputs = line.split("\t")
        require(owner == OWNER and name not in rows and len(outputs) == len(INPUTS), line)
        rows[name] = list(map(int, outputs))
    require(tuple(rows) == NAMES, f"oracle names mismatch: {tuple(rows)}")
    return caller, rows


def capture_group(hosts: Path, fx, out: Path, caller: Path, group: str, names, oracle):
    cases = out / f"{group}.tsv"
    cases.write_text(
        "".join(f"{OWNER}\t{name}\t" + "\t".join(map(str, oracle[name])) + "\n" for name in names),
        encoding="ascii",
    )
    dispatch = out / f"{group}.dispatch.tsv"
    managed = out / f"{group}.managed.tsv"
    results = []
    for host in ("priority_plain", "bcl_audit_host"):
        extra = [dispatch, managed] if host == "bcl_audit_host" else []
        proc = subprocess.run(
            [hosts / f"{host}.exe", *load_args(fx), caller, cases, *extra],
            capture_output=True,
            timeout=240,
        )
        log = proc.stdout + proc.stderr
        (out / f"{group}.{host}.log").write_bytes(log)
        results.append((proc.returncode, log))
    require(results[0] == results[1], f"{group}: priority_plain vs bcl_audit_host discrepancy")
    status, data = results[0]
    log = data.decode("utf-8", errors="replace")
    require("sentinel overwritten" not in log and f"methods={len(names)} rows={len(names) * 5} " in log,
            f"{group}: incomplete replay or corruption")
    actual = {(n, x): (v, 0) for n in names for x, v in zip(INPUTS, oracle[n])}
    failures = set()
    pattern = rf"{OWNER}::(\w+) input=(-?\d+) expected=(-?\d+) actual=(-?\d+) status=(\d+)"
    for method, x, wanted, got, code in re.findall(pattern, log):
        key = method, int(x)
        require(key not in failures and actual[key] == (int(wanted), 0), f"{group}: unexpected row {key}")
        failures.add(key)
        actual[key] = int(got), int(code)
    passed = [n for n in names if not any((n, x) in failures for x in INPUTS)]
    require(status == int(bool(failures)) and re.findall(rf"PASS {OWNER}::(\w+) 5", log) == passed,
            f"{group}: bad host counters (status={status}, passed={passed})")
    traces = [line.split("\t") for line in dispatch.read_text(encoding="utf-8").splitlines()]
    raw_managed = managed.read_text(encoding="utf-8").splitlines()
    frames = list(parse_events((line.split("\t") for line in raw_managed), virtual_calls=VIRTUAL_CALLS))
    print(f"{group} rows={len(actual)} mismatches={len(failures)} host_exit={status} roots={len(frames)}", flush=True)
    return actual, traces, frames, log


def audit_complete(group: str, caller_hash: str, actual, oracle, traces, frames):
    for name in NAMES:
        for x, want in zip(INPUTS, oracle[name], strict=True):
            require(actual[name, x] == (want, 0), f"{group}: {name}({x})={actual[name, x]} != {(want, 0)}")

    # Every List<T> frame must come from the exact authenticated .NET 10.0.14 CoreLib.
    for frame in frames:
        require(frame.row[1] == caller_hash, f"{group}: unexpected caller hash on {frame.row}")
        for ev in frame.events():
            require(ev.row[5] == CORE, f"{group}: non-CoreLib target {ev.row}")

    by_entry = lambda entry: [f for f in frames if f.row[0] == f"{OWNER}::{entry}"]
    events_of = lambda entry: Counter((e.row[6], e.row[7], e.event) for f in by_entry(entry) for e in f.events())

    # 1. NY19 regression: IntGcRegression exercises List<int>.get_Capacity, get_Count, set_Capacity, RemoveAt, Add.
    ig = events_of("IntGcRegression")
    for token, name in (
        ("0600A443", LIST + "get_Capacity"),
        ("0600A444", LIST + "set_Capacity"),
        ("0600A445", LIST + "get_Count"),
        ("0600A44B", LIST + "get_Item"),
        ("0600A450", LIST + "Add"),
        ("0600A481", LIST + "RemoveAt"),
        ("0600027E", "System.Array::Copy"),
        ("06001EAB", "System.SpanHelpers::Memmove"),
    ):
        require(ig[token, name, "enter"] >= 5 and ig[token, name, "return"] >= 5,
                f"{group}: IntGcRegression missing {token} {name}")

    # 2. Closed primitive lists (float, double, uint, long, ulong) execute full CoreLib IL including Memmove.
    for entry in ("FloatCapacity", "DoubleCapacity", "UInt32Growth", "Int64Growth", "UInt64Growth"):
        ev = events_of(entry)
        for token, name in (
            ("0600A443", LIST + "get_Capacity"),
            ("0600A444", LIST + "set_Capacity"),
            ("0600A445", LIST + "get_Count"),
            ("0600A44B", LIST + "get_Item"),
            ("0600A44C", LIST + "set_Item"),
            ("0600A450", LIST + "Add"),
            ("0600A451", LIST + "AddWithResize"),
            ("0600A460", LIST + "EnsureCapacity"),
            ("0600A461", LIST + "Grow"),
            ("0600A463", LIST + "GetNewCapacity"),
            ("0600A48A", LIST + "TrimExcess"),
            ("0600027E", "System.Array::Copy"),
            ("06001EAB", "System.SpanHelpers::Memmove"),
        ):
            require(ev[token, name, "enter"] >= 5 and ev[token, name, "return"] >= 5,
                    f"{group}: {entry} missing {token} {name}")
        require(ev["0600036C", "System.Buffer::BulkMoveWithWriteBarrier", "enter"] == 0,
                f"{group}: {entry} unexpectedly hit write barrier")

    # 3. FloatFaults must unwind through CoreLib ThrowHelper for all 5 range faults (25 total).
    ff = events_of("FloatFaults")
    require(ff["06002476", "System.ThrowHelper::ThrowArgumentOutOfRangeException", "unwind"] == 15,
            f"{group}: FloatFaults capacity/ensure/ctor unwinds={ff}")
    require(ff["06002452", "System.ThrowHelper::ThrowArgumentOutOfRange_IndexMustBeLessException", "unwind"] == 10,
            f"{group}: FloatFaults get/set indexer unwinds={ff}")

    # 4. StringGrowthGC must execute CoreLib Buffer.BulkMoveWithWriteBarrier + FastPollGC (NOT SpanHelpers.Memmove).
    sg = events_of("StringGrowthGC")
    for token, name in (
        ("0600A441", LIST + ".ctor"),
        ("0600A443", LIST + "get_Capacity"),
        ("0600A444", LIST + "set_Capacity"),
        ("0600A445", LIST + "get_Count"),
        ("0600A44B", LIST + "get_Item"),
        ("0600A44C", LIST + "set_Item"),
        ("0600A450", LIST + "Add"),
        ("0600A451", LIST + "AddWithResize"),
        ("0600A460", LIST + "EnsureCapacity"),
        ("0600A461", LIST + "Grow"),
        ("0600A463", LIST + "GetNewCapacity"),
        ("0600A48A", LIST + "TrimExcess"),
        ("0600027E", "System.Array::Copy"),
        ("06008143", "System.Runtime.CompilerServices.MethodTable::get_ContainsGCPointers"),
        ("0600036C", "System.Buffer::BulkMoveWithWriteBarrier"),
    ):
        require(sg[token, name, "enter"] >= 5 and sg[token, name, "return"] >= 5,
                f"{group}: StringGrowthGC missing {token} {name}")
    require(sg["06000360", "System.Buffer::BulkMoveWithWriteBarrierInternal", "service"] >= 20,
            f"{group}: StringGrowthGC missing BulkMoveWithWriteBarrierInternal")
    require(sg["06003EAC", "System.Threading.Thread::FastPollGC", "service"] >= 20,
            f"{group}: StringGrowthGC missing Thread.FastPollGC")
    require(sg["06001EAB", "System.SpanHelpers::Memmove", "enter"] == 0,
            f"{group}: StringGrowthGC used primitive Memmove instead of write barrier")
    require(sg["0600A44B", LIST + "get_Item", "unwind"] == 5 and
            sg["0600A444", LIST + "set_Capacity", "unwind"] == 5,
            f"{group}: StringGrowthGC missing expected range unwinds")

    # 5. InterfaceAdd: List<int> via IList<int> and ICollection<int> runs CoreLib List<T>.Add/get_Count,
    #    coexisting cleanly with HashSet<int> SetSlot and Dictionary<int,int>.Keys.
    ia = events_of("InterfaceAdd")
    slots = Counter((event.row[1:], event.event) for frame in by_entry("InterfaceAdd")
                    for event in frame.events() if event.row[1:] in INTERFACE_SLOTS)
    for slot, count in zip(INTERFACE_SLOTS, (40, 10, 5), strict=True):
        require(slots[slot, "enter"] == slots[slot, "return"] == count,
                f"{group}: InterfaceAdd unexpected virtual dispatch count at {slot}")
    require(ia["0600A450", LIST + "Add", "enter"] == 15 and ia["0600A450", LIST + "Add", "return"] == 15,
            f"{group}: InterfaceAdd List.Add count mismatch")
    require(ia["0600A445", LIST + "get_Count", "enter"] == 15 and ia["0600A445", LIST + "get_Count", "return"] == 15,
            f"{group}: InterfaceAdd List.get_Count count mismatch")
    require(ia["0600A3AD", "System.Collections.Generic.HashSet`1::System.Collections.Generic.ICollection<T>.Add", "enter"] == 10,
            f"{group}: InterfaceAdd HashSet.ICollection<T>.Add count mismatch")
    require(ia["0600A3B3", "System.Collections.Generic.HashSet`1::get_Count", "enter"] == 5,
            f"{group}: InterfaceAdd HashSet.get_Count count mismatch")
    require(ia["0600A31E", "System.Collections.Generic.Dictionary`2::get_Keys", "enter"] == 5,
            f"{group}: InterfaceAdd Dictionary.get_Keys count mismatch")

    # 6. Zero legacy 100B8 fallback on closed lists or on any migrated operation.
    for row in traces:
        if row[2] != "100B8":
            continue
        entry = row[4].removeprefix(OWNER + "::")
        require(entry in ("IntGcRegression", "InterfaceAdd") and row[3] in ("00000001", "00000002"),
                f"{group}: unexpected legacy 100B8 dispatch {row}")


def make_tampered_core(core_path: Path, out: Path) -> Path:
    data = bytearray(core_path.read_bytes())
    # Tamper List`1's AddWithResize string in #Strings heap so CoreLib metadata check refuses pre-execution.
    needle = b"\x00AddWithResize\x00"
    pos = data.find(needle)
    require(pos != -1, "could not locate AddWithResize in CoreLib")
    data[pos + 1] = ord("X")
    target = out / "tampered" / "System.Private.CoreLib.dll"
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(data)
    return target


def verify_refusal(hosts: Path, fx, out: Path, caller: Path, group: str, expected_refused, oracle):
    names = tuple(expected_refused) + ("Recover",)
    actual, traces, frames, _ = capture_group(hosts, fx, out, caller, group, names, oracle)
    for name in expected_refused:
        for x in INPUTS:
            _, status = actual[name, x]
            require(status in (3, 4, 5), f"{group}: expected pre-exec refusal for {name}({x}), got status={status}")
    for x, want in zip(INPUTS, oracle["Recover"], strict=True):
        require(actual["Recover", x] == (want, 0), f"{group}: Recover({x}) failed after refusal: {actual['Recover', x]}")
    # Refused closed-list methods must never execute CoreLib List<T> IL or legacy 100B8 list ops.
    for row in traces:
        if row[2] == "100B8":
            entry = row[4].removeprefix(OWNER + "::")
            require(entry not in CLOSED_ONLY, f"{group}: refused closed list hit legacy 100B8: {row}")
    require(not any(f.row[0].removeprefix(OWNER + "::") in expected_refused for f in frames),
            f"{group}: refused method entered CoreLib IL")


def verify(hosts: Path, runtime: Path, out: Path, source: Path):
    if out.exists():
        shutil.rmtree(out)
    out.mkdir(parents=True)
    expected = {**IMAGES, "System.Collections.dll": COLLECTIONS}
    fx = [runtime / name for name in expected]
    require(all(digest(p) == expected[p.name] for p in fx), "unexpected .NET 10.0.14 framework digest")

    caller, oracle = reference(out, source)
    caller_hash = digest(caller)

    # Positive + differential + audit across both load orders on both hosts.
    for group, loads in (("forward", fx), ("reverse", fx[::-1])):
        actual, traces, frames, _ = capture_group(hosts, loads, out, caller, group, NAMES, oracle)
        audit_complete(group, caller_hash, actual, oracle, traces, frames)

    # Refusal + same-context recovery matrix on both hosts.
    verify_refusal(hosts, [p for p in fx if p.name != "System.Private.CoreLib.dll"],
                   out, caller, "no_core", CLOSED_ONLY + ("InterfaceAdd",), oracle)
    verify_refusal(hosts, [p for p in fx if p.name != "System.Collections.dll"],
                   out, caller, "no_collections", CLOSED_ONLY, oracle)
    verify_refusal(hosts, [p for p in fx if p.name != "System.Runtime.dll"],
                   out, caller, "no_runtime", CLOSED_ONLY + ("InterfaceAdd",), oracle)
    tampered = make_tampered_core(runtime / "System.Private.CoreLib.dll", out)
    tampered_fx = [tampered if p.name == "System.Private.CoreLib.dll" else p for p in fx]
    verify_refusal(hosts, tampered_fx, out, caller, "tampered_core",
                   ("IntGcRegression",) + CLOSED_ONLY + ("InterfaceAdd",), oracle)

    print("PASS list_add_expanded: forward=55 reverse=55 refusals=4 recovery=20 dual-host=exact", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--runtime", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("ListAddExpanded.cs"))
    ns = parser.parse_args()
    verify(ns.hosts.resolve(), ns.runtime.resolve(), ns.out.resolve(), ns.source.resolve())
