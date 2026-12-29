"""Replay two ISA evidence sets for reviewed BCL batches without rebuilds or changes to any archive."""
import argparse
from collections import Counter
import csv
import json
from pathlib import Path
import re
import sys

ROOT = Path.cwd()
sys.path.insert(0, str(ROOT / "tools/compat/coverage"))
import evidence
import isa_pointer_refs
import isa_refs
from assign import PACK_VERSION, digest, require
from verify_boundaries import check_coverage, reviewed_batch

CSV = ROOT / "tests/compat/coverage"
COLUMNS = ("assembly_identity", "type", "kind", "name", "signature")
SAMPLES = (0, 1, -1, -2147483648, 2147483647)
# These are installed SDK reports. The frozen coverage index uses a different SDK.
PREFLIGHT_SHA256 = {
    6: "4f0be0cc2038e7f2670cfb8ee57ad8dd0dceea3c80a6db7ac52b3f1fb85c4366",
    7: "a03f5588c845db3e1216407f9616eae39e122273e4edfb7d3a68cea13f1118c1",
}


def rows(path):
    with path.open(encoding="utf-8", newline="") as stream:
        yield from csv.DictReader(stream)


def key(member):
    return tuple(member[column] for column in COLUMNS)


def call_key(site):
    return (site["identity"], site["type"], "method", site["name"], site["signature"])


def outcomes(member, line):
    gather = member["type"] == "System.Runtime.Intrinsics.X86.Avx2" and member["name"].startswith("Gather")
    values = line.split("\t")
    require(values[:2] == ["IsaCases", member["probe"]], "oracle entry mismatch")
    result = Counter()
    for x, y in zip(SAMPLES, values[2:], strict=True):
        if gather and x & 255 not in (1, 2, 4, 8):
            require(int(y) == x ^ 555, "expected ArgumentOutOfRangeException")
            result["range"] += 1
        else:
            require(int(y) == ~x, "expected PlatformNotSupportedException")
            result["platform"] += 1
    return result


def archive_check(paths, api, assets, run, hosts, archive=CSV):
    src = paths / ("isa" if api is isa_refs else "isa-pointer") / api.ARCHIVE.name
    require(src.read_bytes() == (archive / api.ARCHIVE.name).read_bytes(), "archive differs from live probes")
    record = json.loads(src.read_bytes())
    require({name: record[name] for name in hosts} == hosts, "batch host drift")
    sites = api.check_record(record)
    files = {"image": "priority/Isa.dll", "reference": "reference.out", "members": "members.csv",
             "calls": "calls.out"}
    for name, expect in record["artifacts"].items():
        require(digest(assets / files[name]) == expect, "wrong " + name)
    if api is isa_pointer_refs:
        for name, expect in record["rejections"].items():
            require(digest(assets / name) == expect, "nonzero pointer test drift")
        saved = json.loads((run / "summary.json").read_bytes())
        require(saved["reference"] == record["runtime"] and saved["sdk"] == record["sdk"] and
                saved["worklist"] == api.isa_pointer.WORKLIST and saved["methods"] == len(sites) and
                saved["inputs"] == len(sites) * len(SAMPLES), "pointer run metadata drift")
        require((assets / "sdk.out").read_text(encoding="ascii").strip() == record["sdk"] and
                not (assets / "reference.err").read_bytes(), "pointer reference drift")
        reject = assets / "reject"
        require((reject / "cases.tsv").read_bytes() ==
                (assets / "reference.out").read_bytes().splitlines(keepends=True)[0], "wrong rejection case")
        for label in ("plain", "traced"):
            require((reject / (label + ".out")).read_text(encoding="ascii").splitlines() ==
                    [f"NovaCLR priority methods=1 rows={len(SAMPLES)} exceptions=0"], "wrong rejection log")
        require(saved["hosts"] == {"plain": hosts["plain"], "traced": hosts["native"]}, "wrong hosts")
        require(saved["DOTNET_EnableHWIntrinsic"] == "0" and saved["gather_methods"] == 48,
                "wrong pointer suite mode")
        expected_files = {"calls.out", "members.csv", "priority/Isa.dll", "reference.out", "run/plain.out",
                          "run/raw.tsv", "run/trace.tsv", "run/traced.out", *record["rejections"]}
        require(set(saved["files"]) == expected_files, "unexpected ISA pointer file list")
        for name, expected in saved["files"].items():
            require(digest(assets / name) == expected, "pointer input drift")
    calls = [row for row in map(json.loads, (assets / "calls.out").read_text(encoding="utf-8").splitlines())
             if row.get("op") and row["caller"].startswith("IsaCases::") and row["suite"] == "priority"]
    members = list(rows(assets / "members.csv"))
    outcomes_log = (assets / "reference.out").read_text(encoding="ascii").splitlines()
    expected_trace = []
    expected_passes = []
    declarations = {}
    tally = Counter()
    for m, s, c, line in zip(members, sites, calls, outcomes_log, strict=True):
        require(key(m) not in declarations and call_key(c) == key(m), "duplicate or wrong SRM key")
        require(c["op"] == s["opcode"] == "28" and c["flags"] == 0 and not c["instantiation"],
                "not a direct static ISA call")
        require(c["token"] == s["token"] == m["member_ref"] and c["method"] == s["method"] == m["method_token"]
                and c["site"] == s["site"] == m["site"] and c["caller"] == s["entry"] == "IsaCases::" + m["probe"],
                "wrong caller or IL site")
        expected_trace.append(isa_refs.isa_direct.site(m))
        expected_passes.append("PASS " + s["entry"] + " 5")
        declarations[key(m)] = (api.LABEL, s["caller"] + "#" + s["method"], s["site"], s["binding"])
        tally.update(outcomes(m, line))
    expected_passes.append(f"NovaCLR priority methods={len(members)} rows={len(members) * 5} exceptions=0")
    for name in ("plain", "traced"):
        require((run / (name + ".out")).read_text(encoding="ascii").splitlines() == expected_passes,
                "incomplete PASS log")
        require(not (run / (name + ".err")).read_bytes(), "unexpected host error")
    raw = (run / "raw.tsv").read_text(encoding="ascii").splitlines()
    require(raw == [site for site in expected_trace for _ in SAMPLES], "raw trace mismatch")
    header = "\t".join(("caller", "site", "opcode", "token", "entry", "method"))
    require((run / "trace.tsv").read_text(encoding="ascii").splitlines() == [header, *expected_trace],
            "site trace mismatch")
    print(f"{api.SUITE} unique={len(declarations)} platform={tally['platform']} range={tally['range']} "
          f"per_host={len(raw)} image={record['artifacts']['image']}")
    return declarations, tally


def check_preflight(r, phase):
    summary = r / "preflight/summary.json"
    preflight = json.loads(summary.read_bytes())
    require(preflight["reference_pack"] == PACK_VERSION, "wrong preflight reference pack")
    require(digest(CSV / "evidence.csv") == preflight["evidence_sha256"] ==
            "dd99299090f4d7a658135bd446eb33dc49bd7d79c13ba01ee48f497e7f17054a", "preflight source drift")
    require(digest(r / "preflight/members.csv") == preflight["missing_members_sha256"] ==
            "37c6a0ce96d1a57c4a5f51e05a91ffa0fd7d3a473129d411ea758aff69dbd89a", "preflight drift")
    require(digest(summary) == PREFLIGHT_SHA256.get(phase), "wrong preflight SDK batch")


def reconcile(r, merged, archive, phase):
    report = r / "fresh/report"
    for name in ("priority-summary.json", "priority-sites.csv"):
        require((r / "probes/priority" / name).read_bytes() == (archive / name).read_bytes(),
                "priority archive drift")
    emitted = {v[3] for v in merged.values()}
    primary = list(rows(archive / "priority-sites.csv"))
    main = {s["binding"] for s in primary}
    require(len(emitted) == len(merged) == 9014 and not emitted & main, "binding count or overlap")
    print(f"priority sites={len(primary)} bindings={len(main)} shared_with_ISA={len(emitted & main)}")
    suites = evidence.traced_sites(archive)
    for label, traced in suites.items():
        linked = {s[3] for s in traced} & emitted
        expected = 7258 if label == isa_refs.SUITE else 1756 if label == isa_pointer_refs.SUITE else 0
        require(len(linked) == expected, "other explicit probe overlap " + label)
    check_preflight(r, phase)
    indexed = Counter()
    for m in rows(CSV / "evidence.csv"):
        k = key(m)
        if k in merged:
            require((m["source"], m["caller"], m["site"]) == merged[k][:3], "wrong indexed site")
            require(m["task"] == m["case_task"] == "TASK-034" and m["opcode"] == "28"
                    and m["level"] == "MANAGED_CASE" and m["call_signature"] == m["signature"]
                    and m["member_ref"] == m["name"] and not m["instantiation"], "bad indexed ISA case")
            indexed[k] += 1
    require(indexed == Counter(merged.keys()), "ISA indexed more or less than once")
    missing = {key(row) for row in rows(r / "preflight/members.csv")}
    require(len(missing) == 24168 and not missing & merged.keys(), "ISA reported missing")
    print(f"checked {len(suites)} traced groups and evidence.csv, no other ISA source")
    unknown = Counter()
    task_unknown = Counter()
    assigned = Counter()
    definitions = {}
    for m in rows(report / "ledger.csv"):
        k = key(m)
        require((m["indexed"] == "0") == (k in missing), "preflight and ledger disagree")
        if m["observed"] == "UNKNOWN":
            group = "ISA" if k in merged else "other_indexed" if m["indexed"] == "1" else "no_index"
            unknown[group] += 1
            if m["task"] == "TASK-034":
                task_unknown[group] += 1
        if k in merged:
            require(m["task"] == "TASK-034" and m["scope"] == "public" and m["indexed"] == "1"
                    and m["module"] == "System.Private.CoreLib" and m["static"] == "IL"
                    and m["observed"] == "UNKNOWN" and not m["handler_ids"] and not m["witness"],
                    "ISA ledger provenance drift")
            require(m["tokens"] not in definitions, "shared MethodDef")
            definitions[m["tokens"]] = m
            assigned[m["type"].split(".")[3]] += 1
    require(len(definitions) == len(merged), "missing ISA definition")
    require(digest(r / "fresh/capture/scan.jsonl") ==
            "a9e110f854334214af53bb7b0d96fb3a9ae4acadec763ee6f0f6297dfa3d193d", "wrong scan")
    forward = {}
    with (r / "fresh/capture/scan.jsonl").open(encoding="utf-8") as stream:
        for line in stream:
            if line.startswith('["forward",'):
                _, module, typ, target = json.loads(line)
                forward[module, typ] = target

    def resolve(asm, owner):
        visited = set()
        while (asm, owner.split("+")[0]) in forward:
            require(asm not in visited, "forwarding cycle")
            visited.add(asm)
            asm = forward[asm, owner.split("+")[0]]
        return asm

    def normalize(sig):
        return re.sub(r"\[([\w.]+)\]([\w.+\x60]+)", lambda m: f"[{resolve(m[1], m[2])}]{m[2]}", sig)

    for m in rows(report / "methods.csv"):
        if m["module"] != "System.Private.CoreLib" or m["token"] not in definitions:
            continue
        d = definitions.pop(m["token"])
        require(resolve(d["assembly_identity"].split(",")[0], d["type"]) == m["module"]
                and d["type"] == m["type"] and d["name"] == m["name"]
                and normalize(d["signature"]) == normalize(m["signature"]), "wrong implementation target")
        require(m["mvid"] == "47f87616-cc44-40db-91db-a39140060003" and m["body"] == "IL"
                and m["static"] == "True" and m["intrinsic_attribute"] == "False", "metadata mismatch")
    require(not definitions, "missing MethodDef")
    require(unknown == {"ISA": 9014, "other_indexed": 1342, "no_index": 24168}, "UNKNOWN mismatch")
    require(task_unknown == {"ISA": 9014, "other_indexed": 95, "no_index": 199}, "TASK-034 mismatch")
    print(f"TASK-034 UNKNOWN={sum(task_unknown.values())} split={dict(task_unknown)}")
    print(f"unique CoreLib MethodDefs={sum(assigned.values())} by namespace={dict(assigned)}")
    print(f"UNKNOWN={sum(unknown.values())} split={dict(unknown)}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--accept", type=Path, required=True)
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--coverage", type=Path,
                        help="complete eight-file archive (default: frozen bcl-signed probes)")
    args = parser.parse_args()
    _, phase = reviewed_batch(args.accept / "fresh")
    coverage = check_coverage(args.coverage, phase)
    probes = args.accept / "probes"
    basic = probes / "isa-reference"
    pointer = probes / "isa-pointer/isa_pointer_refs"
    plain, native = args.hosts / "priority_plain.exe", args.hosts / "compat_priority.exe"
    hosts = {"plain": digest(plain), "native": digest(native)}
    isa_refs.isa_direct.verify(basic, probes / "isa/run", plain, native)
    a, ac = archive_check(probes, isa_refs, basic, probes / "isa/run", hosts, coverage)
    b, bc = archive_check(probes, isa_pointer_refs, pointer, pointer / "run", hosts, coverage)
    require(not a.keys() & b.keys(), "declaration overlap")
    collisions = {s[1] for s in a.values()} & {s[1] for s in b.values()}
    require(len(collisions) == 1756, "unexpected caller overlap")
    require(ac + bc == {"platform": 44878, "range": 192}, "unexpected exception distribution")
    print(f"matching caller-name/token pairs across two distinct images={len(collisions)}, declaration overlap=0")
    reconcile(args.accept, a | b, coverage, phase)
    print(f"PASS R{phase + 1} ISA exception evidence only, no inferred arithmetic or body hits")


if __name__ == "__main__":
    main()

