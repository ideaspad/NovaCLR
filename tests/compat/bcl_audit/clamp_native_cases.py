"""Check result bits, typed call sites, helper order, exception paths and constrained controls."""
import argparse
from collections import Counter
from pathlib import Path

from clamp_native_guard import FIXTURE, ORACLE
from decimal_cases import CORE, INPUTS, digest
from migration import require
from priority_clamp_native import TARGETS
from priority_replay import physical


# These identities are for the reference SDK fixture and unmodified NY5 baseline.
BASE = ("61daeca7171ba21c2c648556c87f2501e0e4a4e98d31d5b1da546d3d41961b35",
        "69340a26c3f01c098a7fbbe8558d1130d800c98eaf093b6fe502306d317e0b9a")
RESULTS = "795bb671be7149e0fbce14c0a3997d6240b1d9f4b4f2e1147553617d0e772a13"


def exception(key, entry, token):
    # The helper call in each wrapper is an exact MethodSpec.
    spec = "2B00017F" if key == "Single" else "2B000179"
    helper = "System.Math::ThrowMinMaxException"

    def event(caller, offset, target, method, action, raw=None):
        return physical([entry, CORE, caller, offset, raw or target, CORE, target, method, action])

    yield event(token, "IL_0006", "06000693", helper, "enter", spec)
    yield event("06000693", "IL_0000", "060020DB", "System.SR::get_Argument_MinMaxValue", "enter")
    yield event("060020DB", "IL_0005", "06001F56", "System.SR::GetResourceString", "service")
    yield event("06000693", "IL_0000", "060020DB", "System.SR::get_Argument_MinMaxValue", "return")
    yield event("06000693", "IL_0011", "06001F58", "System.SR::Format", "service")
    yield event("06000693", "IL_0016", "06000C87", "System.ArgumentException::.ctor", "service")
    yield event("06000693", "IL_001B", "06000693", helper, "throw", "00000000")
    yield event(token, "IL_0006", "06000693", helper, "unwind", spec)


def check_events(old, new, previous, current):
    expected = []
    visits = Counter()
    cursor = 0
    require(len(old) == len(new) == 832 and len(previous) == 369, "changed fixture scope")
    for i, (prior, now) in enumerate(zip(old, new, strict=True)):
        caller, site, code, value, entry, method = prior.decode("ascii").rstrip("\n").split("\t")
        if code != "100E5":
            require(now == prior, "unrelated dispatch changed")
            if code == "20000":
                # Every retained observation is a three-event BitConverter tree.
                expected.extend(previous[cursor:cursor+3])
                cursor += 3
            continue
        key = "Single" if entry.startswith("Entry::Single") else "Double"
        token, native, high, low = TARGETS[key]
        raw = "0A000009" if key == "Single" else "0A00000A"
        require(value == native and i and old[i-1] == physical([caller, site, "28", raw, entry, method]),
                "wrong direct caller or width")
        target = "System." + key + "::ClampNative"
        index = visits[entry]
        visits[entry] += 1
        failed = entry.endswith("Reversed") or (entry == "Entry::SingleMixed" and index == 4) or (
            entry == "Entry::DoubleMixed" and index == 3)
        require(now == physical([target, site, "20001" if failed else "20000", token, entry, method]),
                "wrong selected method or completion")
        root = [entry, FIXTURE, method, site, raw, CORE, token, target]
        expected.append(physical(root+["enter"]))
        if failed:
            expected.extend(exception(key, entry, token))
        else:
            for offset, nested, name in (("IL_000D", high, "MaxNative"), ("IL_0013", low, "MinNative")):
                frame = [entry, CORE, token, offset, nested, CORE, nested, f"System.{key}::{name}"]
                expected.extend(physical(frame+[action]) for action in ("enter", "return"))
        expected.append(physical(root+["unwind" if failed else "return"]))
    require(len(visits) == 25 and set(visits.values()) == {5}, "unexpected direct calls")
    require(cursor == len(previous) and expected == current and len(current) == 1167, "wrong ordered execution")
    adapters = Counter(x.split(b"\t")[3] for x in new if x.split(b"\t")[2] == b"10119")
    require(adapters == {b"0C000045": 5, b"0D000045": 5, b"00000045": 5}, "changed generic adapters")


def verify(folder):
    for phase in ("baseline", "prefer", "removed"):
        require(digest(folder/(phase+".tsv")) == ORACLE and digest(folder/(phase+".results.tsv")) == RESULTS,
                "bit-level oracle or ABI results differ")
        first = (folder/(phase+".priority_plain.log")).read_bytes()
        require(b"methods=28 rows=140 exceptions=0" in first and
                first == (folder/(phase+".bcl_audit_host.log")).read_bytes(), "host disagreement")
    raw = {}
    for kind, signature in zip(("dispatch", "managed"), BASE, strict=True):
        name = "." + kind + ".tsv"
        prior = folder/("baseline"+name)
        require(digest(prior) == signature, "wrong original fixture " + kind)
        newer = (folder/("removed"+name)).read_bytes()
        require(newer == (folder/("prefer"+name)).read_bytes(), "native fallback altered IL execution")
        raw[kind] = prior.read_bytes().splitlines(keepends=True), newer.splitlines(keepends=True)
    check_events(*raw["dispatch"], *raw["managed"])
    print("PASS 113 direct returns, 12 original throws and 15 retained generic calls in both phases")


def verify_bindings(folder):
    import csv

    native = "4f02cf4e27531829d03d97c1a11cbcdd7aa6690a3a7ff3f19a65f3f0c5233215"
    original = "15489f726a224d5e06aeb1389d30b4bbc1d482e28af65cec09af8dbbb8181241"
    events = "1f11b17d70c813def44c11b69b2c3abf963a0aeda70a486ce92dbdd053425b1e"
    for phase in ("baseline", "prefer", "removed"):
        for deps in ("empty", "core", "facade", "both", "reversed"):
            label = phase + "-" + deps
            selected = phase != "baseline" and deps in ("both", "reversed")
            rejected = not selected and (phase == "removed" or (phase == "prefer" and deps == "facade"))
            dispatch = folder/(label+".dispatch.tsv")
            managed = folder/(label+".managed.tsv")
            log = (folder/(label+".priority_plain.log")).read_bytes()
            require(log == (folder/(label+".bcl_audit_host.log")).read_bytes() and
                    b"methods=2 rows=10 exceptions=0" in log, "dependency host mismatch")
            with (folder/(label+".results.tsv")).open(encoding="utf8", newline="") as data:
                rows = list(csv.DictReader(data, delimiter="\t"))
            actual = [(row["entry"], int(row["input"]), int(row["actual_or_sentinel"]), int(row["abi_status"]))
                      for row in rows]
            wanted = [(name, x, -2147483648 if rejected else value, 5 if rejected else 0)
                      for name in ("SingleRange", "DoubleRange")
                      for x, value in zip(INPUTS, (0, 1, -1, -2, 3), strict=True)]
            require(actual == wanted, "wrong dependency result " + label)
            if rejected:
                reason = b"assembly: missing identity" if deps == "facade" else b"unbound external method"
                require(log.count(reason) == 10 and not dispatch.read_bytes() and not managed.read_bytes(),
                        "missing dependency produced execution " + label)
            else:
                require(digest(dispatch) == (original if selected else native), "wrong binding " + label)
                require(digest(managed) == events if selected else not managed.read_bytes(),
                        "wrong helper path " + label)
    print("PASS five dependency sets on each of three host pairs")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--bindings", type=Path)
    options = parser.parse_args()
    verify(options.folder)
    if options.bindings:
        verify_bindings(options.bindings)
