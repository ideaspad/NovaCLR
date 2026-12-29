"""Replay cross-invocation List<int> instance fields, including an unhandled predicate.
Use --hosts HOSTS --runtime FX --out NEW [--baseline PREVIOUS] [--binding CLIENT].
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


NAMES = ("Aliases", "Replace", "Partial", "Recover", "Reclaim")
LIST = "System.Collections.Generic.List`1::"
DIRECT = {
    ("0600A450", "Add"): 68,
    ("0600A44B", "get_Item"): 35,
    ("0600A445", "get_Count"): 30,
    ("0600A443", "get_Capacity"): 15,
    ("0600A44C", "set_Item"): 5,
    ("0600A460", "EnsureCapacity"): 5,
    ("0600A467", "FindIndex"): 5,
    ("0600A47B", "LastIndexOf"): 5,
    ("0600A480", "RemoveAll"): 5,
    ("0600A48A", "TrimExcess"): 5,
}


def check_values(hosts, fx, out, caller, label, rows, previous):
    observed, dispatch, frames = capture(hosts, fx, out, caller, label, NAMES, rows)
    for name in NAMES:
        for x, expected in zip(INPUTS, rows[name], strict=True):
            refused = previous and (name in ("Replace", "Recover") or (name == "Aliases" and x != 0))
            wanted = (-2147483648, 5) if refused else (expected, 0)
            if name == "Partial":
                wanted = (-2147483648, 6)
            require(observed[name, x] == wanted, f"wrong {label} result for {name}({x})")
    log = (out / (label + ".priority_plain.log")).read_text(encoding="utf-8")
    require(log.count("System.InvalidOperationException [ListPersistent.dll!Entry.Throw]") == 5,
            "exception source differs")
    require(log.count("list field belongs to another invocation") == (14 if previous else 0),
            "wrong stale field count")
    if previous:
        print("PASS baseline stale field refusals=14")
        return

    caller_id = digest(caller)
    before, after, methods = Counter(), Counter(), Counter()
    for frame in frames:
        entry, source, method, pc, operand, image, token, target = frame.row
        if source != caller_id:
            continue
        require(image == CORE and target.startswith(LIST), "unexpected direct managed target")
        methods[token, target[len(LIST):]] += 1
        failed = target == LIST + "RemoveAll"
        require(frame.outcome == ("unwind" if failed else "return"), "wrong root outcome")
        before[pc, "6F", operand, entry, method] += 1
        after[target, pc, "20001" if failed else "20000", token, entry, method] += 1
    require(methods == DIRECT, "wrong direct CoreLib methods " + str(methods))
    sites = Counter(tuple(row[1:]) for row in dispatch if row[2] in ("6F", "28"))
    actual = Counter(tuple(row) for row in dispatch if row[2] in ("20000", "20001"))
    require(not (before - sites) and after == actual, "call sites or managed traces differ")
    # This fixture additionally uses two constructor registrations. Do not
    # allow native execution of the methods under test.
    require(not any(r[2] == "10045" or (r[2] == "100B8" and r[3] not in ("00000001", "00000002"))
                    for r in dispatch), "unexpected native list operation")
    raw = (out / (label + ".managed.tsv")).read_text(encoding="utf-8")
    events = [line.split("\t") for line in raw.splitlines()]
    callbacks = [(row[5], row[7], row[8]) for row in events if row[8].startswith("callback")]
    match = [(caller_id, "Entry+Holder::Match", action) for action in ("callback", "callback-return")]
    visit = [(caller_id, "Entry::Throw", action) for action in ("callback", "callback-return")]
    fault = [(caller_id, "Entry::Throw", action) for action in ("callback", "callback-unwind")]
    require(callbacks == match * 5 + (visit * 2 + fault) * 5, "wrong user callback chronology")
    require(sum(row[5:] == [CORE, "06000BDD", "System.Predicate`1::Invoke", "service"]
                for row in events) == 20, "wrong Predicate.Invoke count")
    print(f"PASS persistent values=20 predicate_unwinds=5 direct={sum(methods.values())} callbacks=20")


def verify(hosts, runtime, out, baseline=None, binding=None):
    out.mkdir(parents=True)
    images = {**IMAGES, "System.Collections.dll": COLLECTIONS}
    fx = [runtime / name for name in images]
    require(all(digest(p) == images[p.name] for p in fx), "framework drift")
    source = Path(__file__).with_name("ListPersistent.cs").read_text(encoding="utf-8")
    caller, rows = reference(out, "ListPersistent", source, NAMES)
    if baseline:
        check_values(baseline, fx, out, caller, "previous", rows, True)
    check_values(hosts, fx, out, caller, "current", rows, False)
    if binding:
        run = subprocess.run([binding, caller], capture_output=True, timeout=180)
        (out / "binding.log").write_bytes(run.stdout + run.stderr)
        require(not run.returncode and b"PASS field roots" in run.stdout, "inspect binding.log")
        print(run.stdout.decode("utf-8").strip())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out", "baseline", "binding"):
        parser.add_argument("--" + key, type=Path, required=key in ("hosts", "runtime", "out"))
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(), args.baseline, args.binding)
