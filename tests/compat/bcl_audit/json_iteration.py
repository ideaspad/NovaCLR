"""TASK-047. Check original JSON reader methods and marked token producers.

python -B tests/compat/bcl_audit/json_iteration.py --hosts NEW --runtime FX --out NEW_DIR [--recovery EXE]
NEW contains priority_plain.exe and bcl_audit_host.exe. FX points to the
official Windows x64 Microsoft.NETCore.App/10.0.14 directory. Diagnostic
variants stay in NEW_DIR and are never executed by the reference process.
Build bcl_json_skip_recovery and pass --recovery to include same-handle retries
and in-place batch checks. JsonSegmentCases is also compiled from the checked-in
source and retains all five values per method, including when JSON is absent.
"""
import argparse
import subprocess
from collections import Counter
from pathlib import Path

from json_getters import IMAGES, JSON, checked_reads, digest, prepare_probe, require, run_probe


NAMES = ("OpenDepth", "Property", "Complete", "Strict", "Continuation", "BadValue",
         "EmptyFinal", "EmptyMultiple", "EmptyNonFinal",
         "InvalidKey", "MissingEnd", "PartialComma", "EmptyArray")
RECOVERY = ("SkipSource", "PartialResult")
SKIPS = ("Property", "Complete", "Strict", "BadValue", *RECOVERY)


def skip_sites(members):
    sites = {key: {} for key in SKIPS}
    for line in members:
        name, caller, offset, member, target, method = line.split("\t")
        if name not in sites:
            require(method == ".ctor", line)
            continue
        kind = "ctor" if method == ".ctor" else "skip"
        if kind == "ctor":
            require(target in ("06000388", "06000389"), line)
        elif name in ("Strict", "SkipSource"):
            require((target, method) == ("0600038B", "Skip"), line)
        else:
            require((target, method) == ("0600038D", "TrySkip"), line)
        require(kind not in sites[name] and member.startswith("0A"), line)
        sites[name][kind] = (caller, offset, member, target, method)
    for name, pair in sites.items():
        require(set(pair) == {"ctor", "skip"} and pair["ctor"][0] == pair["skip"][0], name)
    return sites


def retry(host, dll, images, info, accepted):
    run = subprocess.run([host, dll, *images, *info], capture_output=True, timeout=180)
    log = dll.parent / "recovery.log"
    log.write_bytes(run.stdout + run.stderr)
    lines = run.stdout.decode("ascii").splitlines()
    require(run.returncode == 0 and not run.stderr and len(lines) == 1 + accepted // 3, log)
    require(lines[-1] == f"PASS JSON skip recovery accepted={accepted} rejected={2 * accepted}", log)
    print(lines[-1], flush=True)


def recovery(host, fixture, images):
    dll, values, members = fixture
    sites = skip_sites(members)
    info = []
    for name in RECOVERY:
        pair = sites[name]
        info.extend((name, *pair["skip"][:2], pair["ctor"][1]))
    info.extend(map(str, values["SkipSource"]))
    info.append("".join(map(str, values["PartialResult"])))
    retry(host, dll, images, info, 48)


def check(hosts, fixture, images, case, subset=NAMES, answers=None, reject=None, *, owner="Entry"):
    dll, values, _ = fixture
    status = 5 if reject else 0
    raw, calls = run_probe(hosts, dll, images, case, subset, values, answers, status, reject, owner=owner)
    native = [line.split("\t") for line in raw.read_text(encoding="utf-8").splitlines()]
    events = [line.split("\t") for line in calls.read_text(encoding="utf-8").splitlines()]
    require(all(len(row) == 6 for row in native) and all(len(row) == 9 for row in events), case)
    if reject:
        require(not events and not native, f"side effects before rejection in {case}")
        if subset == SKIPS:
            kind = "skip" if reject == "unbound external method" else "ctor"
            sites = skip_sites(fixture[2])
            expected = []
            for name in subset:
                caller, offset = sites[name][kind][:2]
                expected.extend([f"invoke: 0x{caller} {offset}: {reject} [{dll.name}!Entry.{name}]"] * 5)
            for host in ("priority_plain", "bcl_audit_host"):
                log = dll.parent / f"{case}-{host}.log"
                lines = log.read_text(encoding="utf-8").splitlines()
                require([line.strip() for line in lines if "invoke:" in line] == expected, log)
        print(f"PASS {case} rejected before entry, rows/host={len(subset) * 5}", flush=True)
        return
    legacy = [row for row in native if row[2] == "1011F"]
    require(all(row[3] not in ("00000008", "00000009") for row in legacy), case)
    if case == "without-json":
        slots = Counter(row[3] for row in legacy)
        require(all(slots[slot] for slot in ("00000007", "0000000C", "00000012")), slots)
        require(not any(row[7].startswith("System.Text.Json.") for row in events), case)
        print(f"PASS {case} rows/host={len(subset) * 5}", flush=True)
        return
    require(all(row[3] == "00000007" for row in legacy), case)
    target = digest(images[-1])
    assembly = digest(dll)
    _, reads = checked_reads(events, native, assembly, target)
    methods = Counter()
    for row in events:
        if row[7].startswith("System.Text.Json."):
            require(row[5] == target and row[1] in (assembly, target), row)
            if row[8] == "enter":
                methods[row[6]] += 1
    direct = sum(row[1] == assembly for row in reads)
    nested = len(reads) - direct
    projected = sum(row[2] == "0600037C" and row[6] == "0600022B" and row[8] == "enter" for row in events)
    require(methods["0600037C"] == projected and methods["0600039E"] == len(reads), methods)
    if subset == RECOVERY:
        sites = skip_sites(fixture[2])
        for name, outcome in zip(RECOVERY, ("unwind", "return")):
            caller, offset, member, token, method = sites[name]["skip"]
            expected = ["Entry::" + name, assembly, caller, offset, member, target, token,
                        "System.Text.Json.Utf8JsonReader::" + method]
            require([row[8] for row in events if row[:8] == expected] == ["enter", outcome] * 5, name)
    if subset == NAMES:
        for token, count in {"0600038B": 5, "0600038C": 11, "0600038D": 15,
                             "0600038E": 7, "06000377": 20, "06000185": 2,
                             "0600037C": 90, "0600038A": 169, "0600018C": 15,
                             "0600039F": 189, "060003A2": 20, "060003B2": 33}.items():
            require(methods[token] == count, (token, methods))
        require((direct, nested, len(legacy)) == (117, 52, 140), (direct, nested, len(legacy)))
    print(f"PASS {case} rows/host={len(subset) * 5} depth={methods['0600037C']} "
          f"direct-read={direct} nested-read={nested} producers={len(legacy)}", flush=True)


def segment_cases(hosts, runtime, out, images, client):
    # Compile the checked-in coverage case unchanged. The reference process
    # reports the caller token and both constructor sites for this exact DLL.
    out.mkdir()
    owner = "JsonSegmentCases"
    names = ("WhitespaceAndText", "PartialProperty", "CommaRollback", "SeparatedRoots",
             "InvalidKey", "MissingEnd", "WhitespaceContinuation")
    source = Path(__file__).resolve().parents[1] / "coverage/cases/JsonSegmentCases.cs"
    fixture = prepare_probe(runtime, out, "JsonIterationProbe", names, owner=owner, sources=(source,))
    dll, values, members = fixture
    method = "PartialProperty"
    sites = [row.split("\t") for row in members if row.startswith(method + "\t")]
    require([row[4:] for row in sites] == [["06000388", ".ctor"], ["06000388", ".ctor"],
                                           ["0600038D", "TrySkip"]], sites)
    caller, offset, reference = sites[-1][1:4]
    require(all(row[1] == caller and row[3].startswith("0A") for row in sites), sites)
    check(hosts, fixture, images, "complete", names, owner=owner)
    edge = [owner + "::" + method, digest(dll), caller, offset, reference, IMAGES[JSON],
            "0600038D", "System.Text.Json.Utf8JsonReader::TrySkip"]
    events = (out / "complete.calls.tsv").read_text(encoding="utf-8").splitlines()
    actual = [line.split("\t") for line in events]
    require([row[8] for row in actual if row[:8] == edge] == ["enter", "return"] * 5, method)
    others = tuple(name for name in names if name != method)
    check(hosts, fixture, (), "without-json", others, owner=owner)
    check(hosts, fixture, (), "absent", (method,), owner=owner,
          reject=f"0x{caller} {offset}: unbound external method [{dll.name}!{owner}.{method}]")
    check(hosts, fixture, images[-1:], "partial", (method,), owner=owner,
          reject=f"0x{caller} {sites[0][2]}: assembly: missing identity [{dll.name}!{owner}.{method}]")
    if client:
        info = [method, caller, offset, sites[0][2], *map(str, values[method])]
        retry(client.resolve(strict=True), dll, images, info, 24)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--recovery", type=Path)
    args = parser.parse_args()
    hosts, runtime, out = args.hosts.resolve(), args.runtime.resolve(), args.out.resolve()
    out.mkdir(parents=True)
    fixture = prepare_probe(runtime, out, "JsonIterationProbe", (*NAMES, *RECOVERY))
    images = tuple(runtime / name for name in IMAGES)
    check(hosts, fixture, images, "after")
    check(hosts, fixture, images, "skip", RECOVERY)
    # Keep all five inputs for every former fallback case. The two retired
    # overloads now fail at their exact MemberRef before executing any code.
    remaining = tuple(name for name in NAMES if name not in SKIPS)
    check(hosts, fixture, images[:-1], "without-json", remaining)
    for label, group in (("none", ()), ("no-json", images[:-1])):
        check(hosts, fixture, group, label, SKIPS, reject="unbound external method")
    for label, group in (("only-json", images[-1:]), ("no-memory", (*images[:2], *images[3:]))):
        check(hosts, fixture, group, label, SKIPS, reject="assembly: missing identity")
    if args.recovery:
        recovery(args.recovery.resolve(strict=True), fixture, images)
    segment_cases(hosts, runtime, out / "segment", images, args.recovery)
    original = images[-1].read_bytes()

    def variant(label, source, replacement):
        before, after = bytes.fromhex(source), bytes.fromhex(replacement)
        require(original.count(before) == 1 and len(before) == len(after), label)
        file = out / (label + ".dll")
        file.write_bytes(original.replace(before, after))
        return (*images[:-1], file)

    # For an opening token change stackDepth - 1 to stackDepth + 1.
    changed = variant("depth", "082C040617590A062A", "082C040617580A062A")
    check(hosts, fixture, changed, "depth", ("OpenDepth",), [n + 2 for n in fixture[1]["OpenDepth"]])
    # On final input keep SkipHelper's side effects but change TrySkip's result.
    changed = variant("result", "02288C030006172A02713A000002", "02288C030006162A02713A000002")
    check(hosts, fixture, changed, "result", ("Complete",), [n - 100 for n in fixture[1]["Complete"]])
    # Change Read's comparison of the current token to None. A final
    # empty document should now return false after consuming its whitespace.
    changed = variant("empty-check", "02287E03000616331F027CB4000004", "02287E03000617331F027CB4000004")
    check(hosts, fixture, changed, "empty-check", ("EmptyFinal",),
          [n - 100 for n in fixture[1]["EmptyFinal"]])
    # Change only the Boolean field read by the options getter. The
    # continuation still holds AllowMultipleValues, but Read sees the
    # actual trailing-comma field and should now reject an empty buffer.
    changed = variant("option-read", "027B9F0000042A", "027B9E0000042A")
    check(hosts, fixture, changed, "option-read", ("EmptyMultiple",),
          [n + 100 for n in fixture[1]["EmptyMultiple"]])
    # The segment can report false after actually consuming the end token.
    changed = variant("end-result", "020728B20300060A2B02170A062A020728A1030006",
                     "020728B20300060A2B02160A062A020728A1030006")
    check(hosts, fixture, changed, "end-result", ("EmptyArray",),
          [n - 100 for n in fixture[1]["EmptyArray"]])
    # The whitespace loop now stops on the first space. The bad property
    # marker is reported at byte 1, before any token producer is called.
    changed = variant("space", "280200000A470B071F202E0F071F0D2E0A", "280200000A470B071F212E0F071F0D2E0A")
    check(hosts, fixture, changed, "space", ("InvalidKey",), [110] * 5)
    # Report no data even for a nonempty span. The cold producer must stay cold.
    changed = variant("available", "021F16161200FE150100001B06288C010006162A172A",
                      "021F16161200FE150100001B06288C010006162A162A")
    check(hosts, fixture, changed, "available", ("OpenDepth",), [0] * 5)
    # Change the rollback test from NotEnoughData to IncompleteNoRollback.
    # The comma and trivia then remain consumed by the partial producer.
    changed = variant("partial", "110517332402067DAF0000040209", "110518332402067DAF0000040209")
    check(hosts, fixture, changed, "partial", ("PartialComma",),
          [n + delta for n, delta in zip(fixture[1]["PartialComma"], (3, 2, 2, 2, 2))])
    # Mismatches must reject the graph even when that branch would be cold.
    for label, source, replacement, entry, diagnostic in (
        ("buffer", "027BAF0000046A027CAA000004280100000A6E326B",
         "027BAF0000046A027CBD000004280100000A6E326B", "OpenDepth", "0x0600039F IL_0008"),
        ("buffer-local", "1200027BAF000004280200000A47", "1201027BAF000004280200000A47",
         "OpenDepth", "0x060003A2 IL_0009"),
        ("producer", "020328B30300061305", "020328A30300061305", "OpenDepth", "0x060003B2 IL_0026"),
        ("segment", "02289E0300062B060228C5030006", "0228C50300062B060228C5030006",
         "Complete", "0x0600038A IL_0009"),
        ("sequence", "02289E0300062B060228C5030006", "02289E0300062B0602289E030006",
         "Complete", "0x0600038A IL_0011"),
        ("thrower", "02030405288D0100067A", "02030405288C0100067A",
         "OpenDepth", "0x0600018C IL_0004"),
        ("options", "027CB4000004286D0300062D12", "027CB5000004286D0300062D12",
         "EmptyNonFinal", "0x0600038A IL_002B"),
        ("local", "1200FE150100001B06288C0100062A", "1200FE152800001B06288C0100062A",
         "EmptyFinal", "0x0600038A IL_003D"),
        ("stack", "027B380000042A", "027BAF0000042A", "OpenDepth", "0x0600022B IL_0001"),
        ("copy", "0206813A0000022A", "020681330000022A", "Property", "0x0600038D IL_0028"),
        ("callee", "02288A030006260802287C030006", "02288D030006260802287C030006",
         "Complete", "0x0600038C IL_0030"),
        ("span", "027BBD0000042A", "027BAA0000042A", "Property", "0x06000377 IL_0001"),
    ):
        changed = variant(label, source, replacement)
        check(hosts, fixture, changed, label, (entry,), reject=diagnostic)
    require(digest(images[-1]) == IMAGES[JSON], "framework input changed")
    check(hosts, fixture, images, "restored")


if __name__ == "__main__":
    main()
