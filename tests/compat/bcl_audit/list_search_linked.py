"""Run ListSearch.cs on x64 .NET 10.0.14 and both NovaCLR hosts.

python -B tests/compat/bcl_audit/list_search_linked.py --hosts HOSTS --runtime FX --out NEW
Optional --baseline checks the previous native sites on the exact same caller.
Optional --ablated requires byte-identical records after removing only the old
closed search registrations. --binding runs list_search_binding on the matrix.
"""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from list_add import COLLECTIONS
from list_add_linked import reference
from migration import require

LIST = "System.Collections.Generic.List`1::"
ARRAY = "System.Array::IndexOf"
ROOTS = {
    "C": ("0600A459", LIST + "Contains"), "R": ("0600A47E", LIST + "Remove"),
    "I": ("0600A474", LIST + "IndexOf"), "S": ("0600A476", LIST + "IndexOf"),
    "L": ("0600A477", LIST + "IndexOf"), "A": ("060002CD", ARRAY), "B": ("060002CE", ARRAY),
    "D": ("060002CF", ARRAY),
}
PATHS = {
    "Empty": "CIRL", "Prefix": "IICR", "Slice": "ISLLLC", "Mutate": "RRRI", "Last": "RCRI",
    "Blocks": "ILLRC", "Plain": "CI", "Negative": "S", "Beyond": "S", "CountFault": "L", "Mixed": "L",
    "Missing": "", "StartThrow": "S", "IndexThrow": "S", "CountThrow": "L", "ArrayFull": "ABD",
    "ArrayInvalid": "D", "ArrayNull": "A", "ArrayThrow": "D",
}
FAULTS = {
    "Negative": "06002458", "Beyond": "06002453", "CountFault": "0600245A", "Mixed": "0600245A",
    "StartThrow": "06002458", "IndexThrow": "06002453", "CountThrow": "0600245A",
    "ArrayInvalid": "06002458", "ArrayNull": "06002473", "ArrayThrow": "0600245A",
}
SITES = {"06002458": "IL_0007", "06002453": "IL_0008", "0600245A": "IL_0008", "06002473": "IL_000B"}
SCALAR = [
    ("060002CF", "IL_0021", "2B000054", "06008110", "service"),
    ("060002CF", "IL_0099", "2B000030", "06007BA9", "service"),
    ("060002CF", "IL_009E", "2B00005C", "06008362", "service"),
    ("060002CF", "IL_00A4", "2B000037", "06008363", "service"),
    ("060002CF", "IL_00AA", "2B00005D", "06008369", "service"),
    ("060002CF", "IL_00B0", "2B00005E", "06001ED6", "enter"),
    ("06001ED6", "IL_0003", "2B000523", "06001ED8", "enter"),
    ("06001ED8", "IL_0000", "06001F22", "06001F22", "enter"),
    ("06001F22", "IL_0000", "060078A1", "060078A1", "service"),
    ("06001ED8", "IL_006E", "2B000526", "06001ED9", "enter"),
    ("06001ED9", "IL_0000", "06004F37", "06004F37", "service"),
]


def check_path(frame, caller, name, label, fault=None):
    entry = "Entry::" + name
    token, method = ROOTS[label]
    root = frame.row
    require(root[:2] == (entry, caller) and root[4].startswith("2B" if label in "ABD" else "0A")
            and root[5:] == (CORE, token, method), f"{name} wrong search binding")
    require(frame.outcome == ("unwind" if fault else "return"), f"{name} wrong search outcome")
    events = list(frame.events())[1:-1]
    require(all(e.row[:2] == (entry, CORE) and e.row[5] == CORE for e in events), "foreign search call")
    thrown = [(e.row[2], e.row[3]) for e in events if e.event == "throw"]
    require(thrown == ([(fault, SITES[fault])] if fault else []), "wrong search exception origin")
    reached = [e for e in events if e.event in ("enter", "service")]
    if label == "C" and name == "Empty":
        require(not reached, "empty Contains did not short-circuit")
    elif label in "CR":
        pc = "IL_000A" if label == "C" else "IL_0002"
        require(reached and reached[0].row[2:7] == (token, pc, "0A002052", CORE, "0600A474")
                and reached[0].event == "enter", "missing nested IndexOf")
    array_calls = [e for e in reached if e.row[6] == "060002CF"]
    expected = int((label != "D" and not (label == "C" and name == "Empty")) and
                   (not fault or fault == "06002458"))
    require(len(array_calls) == expected, "unexpected nested Array.IndexOf")
    if array_calls:
        call = array_calls[0]
        site = {"I": "IL_000E", "S": "IL_001E", "L": "IL_002B", "A": "IL_000F", "B": "IL_0011"}
        via = "I" if label in "CR" else label
        require(call.event == "enter" and call.row[2:5] == (ROOTS[via][0], site[via],
                "2B000053" if label in "AB" else "2B00021D"), "wrong Array.IndexOf MethodSpec")
    nested = [(e.row[2], e.row[3], e.row[4], e.row[6], e.event) for e in reached
              if e.row[2] in {"060002CF", "06001ED6", "06001ED8", "06001F22", "06001ED9"}]
    comparisons = 0
    if not fault and (array_calls or label == "D"):
        require(nested[:len(SCALAR)] == SCALAR, "wrong scalar CoreLib path")
        rest = nested[len(SCALAR):]
        require(len(rest) % 3 == 0, "incomplete scalar comparison")
        for i in range(0, len(rest), 3):
            a, b, c = rest[i:i + 3]
            require(a[0] == b[0] == c[0] == "06001ED9" and
                    a[2:] == ("2B000509", "06008366", "service") and
                    b[2:] == ("0A000135", "0600169B", "enter") and
                    c[2:] == ("0A000986", "06001F16", "enter"), "missing constrained MethodImpl")
            comparisons += 1
    else:
        require(not any(e[3] == "06001ED9" for e in nested), "search executed after a failed guard")
    return comparisons


def replay(hosts, fx, out, caller, rows, label):
    observed, dispatch, frames = capture(hosts, fx, out, caller, label, tuple(PATHS), rows)
    log = (out / (label + ".priority_plain.log")).read_text(encoding="utf-8")
    for name, values in rows.items():
        for x, expected in zip(INPUTS, values, strict=True):
            wanted = (-2147483648, 6) if name.endswith("Throw") else (expected, 0)
            require(observed[name, x] == wanted, f"{label} {name}({x}) wrong result")
        if name.endswith("Throw"):
            fault = FAULTS[name]
            origin = f"[ListSearch.dll!Entry.{name}] origin=0x{fault} {SITES[fault]} " \
                     "[System.Private.CoreLib.dll!System.ThrowHelper."
            require(log.count("System.ArgumentOutOfRangeException " + origin) == len(INPUTS), "bad exception source")
    pending = [(name, code) for name, path in PATHS.items() for _ in INPUTS for code in path]
    active = [f for f in frames if f.row[6:] in ROOTS.values()]
    counts = Counter()
    seen = Counter()
    caller_id = digest(caller)
    records = []
    for frame, (name, code) in zip(active, pending, strict=True):
        count = check_path(frame, caller_id, name, code, FAULTS.get(name))
        if count:
            counts[name] += count
        for event in frame.events():
            seen[event.row[6], event.event] += 1
            if event.event == "enter" and event.row[6] == "0600A481":
                require(event.row[2:5] == ("0600A47E", "IL_000E", "0A002063"), "wrong RemoveAt")
            if event.event == "enter" and event.row[6] == "0600027F":
                require(event.row[2:5] == ("0600A481", "IL_003D", "0600027F"), "wrong RemoveAt copy")
        entry, _, method, pc, operand, _, token, target = frame.row
        opcode = "28" if code in "ABD" else "6F"
        outcome = "20001" if name in FAULTS else "20000"
        records.append(([entry, pc, opcode, operand, entry, method], [target, pc, outcome, token, entry, method]))
    require(counts == {"Prefix": 20, "Slice": 35, "Mutate": 55, "Last": 25, "Blocks": 2025, "Plain": 15,
                       "ArrayFull": 25}, "wrong comparison counts")
    require(seen["0600A481", "enter"] == 20 and seen["0600027F", "enter"] == 15
            and seen["06001ED9", "enter"] == 155 and seen["06001EAB", "enter"] == 15,
            "missing removal or scalar path")
    actual = [(dispatch[i - 1], row) for i, row in enumerate(dispatch)
              if row[2] in ("20000", "20001") and (row[3], row[0]) in ROOTS.values()]
    require(actual == records, "search callsite mismatch")
    require(not any(row[2] == "10044" or (row[2] == "100B8" and row[3] in {"0000000F", "00000013", "00000014"})
                    for row in dispatch), "native search registration executed")
    print(f"PASS {label} normal=75 unhandled=20 roots={len(records)} scalar=155 comparisons={sum(counts.values())}")


def verify(hosts, runtime, out, baseline=None, ablated=None, binding=None):
    out.mkdir(parents=True)
    images = {**IMAGES, "System.Collections.dll": COLLECTIONS}
    fx = [runtime / name for name in images]
    require(all(digest(p) == images[p.name] for p in fx), "framework drift")
    source = Path(__file__).with_name("ListSearch.cs").read_text(encoding="utf-8")
    caller, rows = reference(out, "ListSearch", source, tuple(PATHS))
    if baseline:
        observed, trace, frames = capture(baseline, fx, out, caller, "baseline", tuple(PATHS), rows)
        old = Counter((row[2], row[3]) for row in trace)
        require(old["100B8", "0000000F"] == 40 and old["100B8", "00000013"] == 30
                and old["100B8", "00000014"] == 110 and old["10044", "00000000"] == 30
                and not any(f.row[6:] in ROOTS.values() for f in frames), "unexpected baseline")
        for name in ("Negative", "Beyond", "CountFault", "Mixed", "ArrayInvalid", "ArrayNull"):
            require(all(observed[name, x] == (-2, 0) for x in INPUTS), "baseline exception detail drift")
        print("PASS baseline native list=180 array=30 wrong exception details=30")
    replay(hosts, fx, out, caller, rows, "normal")
    replay(hosts, fx[::-1], out, caller, rows, "reverse")
    if ablated:
        replay(ablated, fx, out, caller, rows, "ablated")
        for suffix in ("dispatch.tsv", "managed.tsv", "priority_plain.log", "bcl_audit_host.log"):
            require((out / ("normal." + suffix)).read_bytes() == (out / ("ablated." + suffix)).read_bytes(),
                    "ablation drift " + suffix)
        print("PASS identical logs without the old List and Array search registrations")
    if binding:
        matrix = out / "matrix.tsv"
        with matrix.open("wb") as stream:
            process = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller, "matrix"],
                                     stdout=stream, stderr=subprocess.PIPE, timeout=240, check=True)
        require(digest(Path(process.stderr.decode().strip())) == CORE, "matrix CoreLib mismatch")
        runs = subprocess.run([binding, matrix, runtime / "System.Private.CoreLib.dll"], capture_output=True,
                              timeout=300)
        (out / "binding.log").write_bytes(runs.stdout + runs.stderr)
        require(not runs.returncode and b"PASS snapshots=1610" in runs.stdout, "inspect binding.log")
        print(runs.stdout.decode("utf-8").strip())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out", "baseline", "ablated", "binding"):
        parser.add_argument("--" + key, type=Path, required=key in ("hosts", "runtime", "out"))
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(), args.baseline, args.ablated, args.binding)
