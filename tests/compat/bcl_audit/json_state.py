"""TASK-047. Check JSON option snapshots, field reads, writes and retries.

python -B tests/compat/bcl_audit/json_state.py --hosts NEW --runtime FX --out NEW_DIR
Add --before OLD for the previous hosts, --recovery EXE for json_state_recovery.c
linked with the new library. Both host directories contain priority_plain.exe
and bcl_audit_host.exe. FX is shared/Microsoft.NETCore.App/10.0.14.
"""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

from json_getters import IMAGES, JSON, checked_reads, digest, linked_events, prepare_probe, require, run_probe


# The existing opcode is shared between some getters and setters. Match
# the *caller location* before deciding whether a native call disappeared.
METHODS = {
    "67": ("get_CommentHandling", 3), "69": ("get_MaxDepth", 2),
    "6B": ("get_AllowTrailingCommas", 5), "6C": ("set_AllowTrailingCommas", 5),
    "6D": ("get_AllowMultipleValues", 4), "6E": ("set_AllowMultipleValues", 4),
    "6F": (".ctor", 1), "71": ("get_Options", 6), "87": ("get_CurrentState", 15),
    "6A": ("set_MaxDepth", 2), "88": (".ctor", 0), "89": (".ctor", 0),
}
CONTROLS = {"68": "set_CommentHandling"}
SHAPES = {
    "Initial": "71 69 67", "Trailing": "6C 6B 6D", "Multiple": "6E 6B 6D",
    "OptionsCopy": "6C 6E 6B 6C 6D 6E 6B 6D 6B 6D",
    "StateCopy": "6A 68 6C 6F 6C 71 6B 6C 71 69 67 6B 6B",
    "Resume": "6A 6C 6E 6F 88 87 71 6C 88 87 71 69 6B 6D", "Roots": "6E 89 6E 87 71 6D",
}


def prepare(runtime, out):
    dll, values, members = prepare_probe(runtime, out, "JsonStateProbe", SHAPES)
    shapes = {name: [] for name in SHAPES}
    sites = {name: [] for name in SHAPES}
    for line in members:
        name, caller, offset, member, target, label = line.split("\t")
        key = target[-2:]
        owner = "JsonReaderState" if key in ("6F", "71") else "JsonReaderOptions"
        if key in ("87", "88", "89"):
            owner = "Utf8JsonReader"
        method = CONTROLS[key] if key in CONTROLS else METHODS[key][0]
        require(target == "060003" + key and label == f"System.Text.Json.{owner}::{method}", line)
        shapes[name].append(key)
        if key in METHODS:
            sites[name].append((caller, offset, member, target, label, METHODS[key][1]))
    require({k: " ".join(v) for k, v in shapes.items()} == SHAPES, "unexpected call inventory")
    return dll, sites, values


def check(hosts, fixture, images, case, *, old=False, subset=(), answers=None, diagnostic=None, status=5):
    dll, sites, values = fixture
    names = subset or tuple(values)
    reject = status if diagnostic else 0
    raw, calls = run_probe(hosts, dll, images, case, names, values, answers, reject, diagnostic)
    source = digest(dll)
    candidates = [file for file in images if file.name == JSON or file.name not in IMAGES]
    require(len(candidates) == int(case != "without-json"), case)
    target = digest(candidates[0]) if candidates else IMAGES[JSON]
    actual = [line.split("\t") for line in calls.read_text(encoding="utf-8").splitlines()]
    require(all(len(row) == 9 for row in actual), calls)
    locations, legacy, events = set(), [], []
    for name in names:
        for _ in range(5):
            for caller, offset, member, token, label, opcode in sites[name]:
                entry = "Entry::" + name
                locations.add((entry, offset))
                if old:
                    legacy.append((entry, offset, opcode))
                elif not reject:
                    edge = [entry, source, caller, offset, member, target, token, label]
                    events += linked_events(edge, default_depth=name != "Resume")
    rows = [line.split("\t") for line in raw.read_text(encoding="utf-8").splitlines()]
    require(all(len(row) == 6 for row in rows), raw)
    if not old:
        actual, reads = checked_reads(actual, rows, source, target)
        if not subset:
            require(len(reads) == 42, "unexpected state reader count")
    # Keep nested CoreLib calls until the entire Read subtree is checked.
    actual = [row for row in actual if target in (row[1], row[5]) or row[7].startswith("System.Text.Json.")]
    require(actual == events, f"unexpected linked events in {calls}")
    native = [(row[0], row[1], int(row[3], 16)) for row in rows if row[2] == "1011F"]
    selected = [row for row in native if row[:2] in locations]
    require(selected == legacy, f"unexpected native state calls in {raw}")
    if not subset:
        controls = Counter(row[2] for row in native if row[:2] not in locations)
        # Five Resume and five Roots calls exhaust their spans in IL.
        # Only calls reaching a token producer still emit the native opcode.
        require(controls == {3: 5, 7: 42 if old else 32}, controls)
    print(f"PASS {case} hosts=2 rows/host={5*len(names)} events={len(events)} "
          f"legacy={len(selected)} status={reject}", flush=True)


def recovery(host, fixture, images):
    dll, sites, values = fixture
    records = []
    require(values["Initial"] == [0, 1, -1, -2147483648, 2147483647], "identity probe")
    for name in ("Initial", "Trailing", "Multiple"):
        caller, offset = sites[name][0][:2]
        answers = "identity" if name == "Initial" else "".join(map(str, values[name]))
        records += [name, caller, offset, answers]
    run = subprocess.run([host, dll, *images, *records], capture_output=True, timeout=180)
    log = dll.parent / "recovery.log"
    log.write_bytes(run.stdout + run.stderr)
    lines = run.stdout.decode("ascii").splitlines()
    require(run.returncode == 0 and not run.stderr and len(lines) == 13, log)
    require(lines[-1] == "PASS JSON recovery accepted=72 rejected=72", log)
    print(lines[-1], flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("hosts", "runtime", "out", "before", "recovery"):
        parser.add_argument("--" + name, type=Path, required=name not in ("before", "recovery"))
    args = parser.parse_args()
    out, runtime, hosts = args.out.resolve(), args.runtime.resolve(), args.hosts.resolve()
    out.mkdir(parents=True)
    fixture = prepare(runtime, out)
    images = tuple(runtime / name for name in IMAGES)
    if args.before:
        check(args.before.resolve(), fixture, images, "before", old=True)
    check(hosts, fixture, images, "after")
    check(hosts, fixture, images[:-1], "without-json", old=True)
    small = ("Initial", "Trailing", "Multiple")
    check(hosts, fixture, images[1:], "missing-core", subset=small, diagnostic="assembly: missing identity")
    check(hosts, fixture, (images[0], *images[2:]), "missing-runtime", subset=small,
          diagnostic="assembly: missing identity")

    # Only the isolated NovaCLR executions consume modified images.
    original = images[-1].read_bytes()

    def variant(label, first, replacement):
        start, end = bytes.fromhex(first), bytes.fromhex(replacement)
        require(len(start) == len(end) and original.count(start) == 1, label)
        copy = out / (label + ".dll")
        copy.write_bytes(original.replace(start, end))
        return (*images[:-1], copy)

    store = "02037D9E0000042A"
    changed = variant("swap-bool", store, "02037D9F0000042A")
    if args.before:
        check(args.before.resolve(), fixture, changed, "before-swap", old=True, subset=("Trailing",))
    check(hosts, fixture, changed, "swap-bool", subset=("Trailing",),
          answers=[2 * x for x in fixture[2]["Trailing"]])
    for name, bad in (("wrong-owner", "A2"), ("wrong-tag", "9C")):
        changed = variant(name, store, "02037D" + bad + "0000042A")
        check(hosts, fixture, changed, name, subset=("Trailing",), diagnostic="0x0600036C IL_0002")
    changed = variant("wrong-state", "027BA80000042A", "027BA90000042A")
    check(hosts, fixture, changed, "wrong-state", subset=("Initial",), diagnostic="0x06000371 IL_0001")
    # Reject a different initobj type, cross-owner reads/writes and an
    # equal-width field taken from the wrong part of a continuation.
    changed = variant("wrong-stack", "027CA9000004FE151E0000022A", "027CA9000004FE15390000022A")
    check(hosts, fixture, changed, "wrong-stack", subset=("StateCopy",), diagnostic="0x0600036F IL_0047")
    changed = variant("wrong-source", "027BB4000004027BB500000473700300062A",
                      "027BA8000004027BB500000473700300062A")
    check(hosts, fixture, changed, "wrong-source", subset=("Roots",), diagnostic="0x06000387 IL_0031")
    changed = variant("wrong-target", "020E097DA8000004020E0A7DA90000042A",
                      "020E097DB4000004020E0A7DA90000042A")
    check(hosts, fixture, changed, "wrong-target", subset=("Roots",), diagnostic="0x06000370 IL_0040")
    changed = variant("wrong-part", "027BAD000004027BAE000004027BB0000004",
                      "027BAE000004027BAE000004027BB0000004")
    check(hosts, fixture, changed, "wrong-part", subset=("Roots",), diagnostic="0x06000387 IL_003C", status=3)
    caller = fixture[0].read_bytes()
    require(caller.count(b"JsonCommentHandling\0") == 1, "comment enum TypeRef drift")
    wrong = out / "wrong-enum.dll"
    wrong.write_bytes(caller.replace(b"JsonCommentHandling\0", b"JsonCommentHandlinQ\0"))
    token, offset = fixture[1]["Initial"][-1][:2]
    check(hosts, (wrong, *fixture[1:]), images, "wrong-enum", subset=("Initial",),
          diagnostic=f"0x{token} {offset}: assembly: missing type")
    require(digest(images[-1]) == IMAGES[JSON], "input image changed")
    check(hosts, fixture, tuple(reversed(images)), "restored")
    if args.recovery:
        recovery(args.recovery.resolve(), fixture, images)


if __name__ == "__main__":
    main()
