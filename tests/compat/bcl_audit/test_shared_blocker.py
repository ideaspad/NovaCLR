"""Replay the isolated List<int>.Add ablation. No production missing table is written."""
import argparse
import csv
import json
from pathlib import Path, PureWindowsPath
import shutil
import subprocess
import sys
import tempfile

import list_add
from list_add import COLLECTIONS, CORE, CS, IMAGES, INPUTS, NAMES, SITES, digest
from migration import ROOT, require

sys.path.insert(0, str(ROOT / "tools/compat/bcl_audit"))
from frozen import reviewed_snapshot
from instances import Instances
from potential_graph import Potential


LIB = "System.Private.CoreLib"
MVID = "47f87616-cc44-40db-91db-a39140060003"
OWNER = "System.Collections.Generic.List`1"
SIGNATURE = "cc=20 arity=0 required=1 (!0)->Void"
ADD = (LIB, "0600A450", ("Int32",), ())
RANGE = (LIB, "0600A453", ("Int32",), ())
DYNAMIC = ("System.Private.DataContractSerialization", "060013FE", ("Int32",), ())
INTERFACE = (LIB, "0600A3FB", ("Int32",), ())
TABLE = ("assembly_identity", "type", "kind", "name", "signature")
PHASES = ("baseline", "without", "restore")
FILES = (".tsv", ".priority_plain.log", ".bcl_audit_host.log", ".managed.tsv", ".dispatch.tsv")


def declarations(ledger, audit):
    evidence, summary = reviewed_snapshot(ledger)
    require(evidence.name in ("bcl-mixed", "bcl-signed"), "expected reviewed mixed or signed capture")
    require(digest(ledger.parent / "summary.json") == digest(evidence / "summary.json") and
            all(digest(ledger.parent / name) == summary["hashes"][name]
                for name in ("migration.csv", "linked.json")), "mixed report inputs")
    require(audit.graph.modules[LIB] == MVID, "CoreLib MVID")
    with ledger.open(encoding="utf-8", newline="") as stream:
        rows = [r for r in csv.DictReader(stream) if r["type"] == OWNER and r["name"] in ("Add", "AddRange")]
    require(len(rows) == 2, "ambiguous reference members")
    result = {}
    for node, name in ((ADD, "Add"), (RANGE, "AddRange")):
        row, = [r for r in rows if r["name"] == name]
        decl = tuple(row[k] for k in TABLE)
        require(row["task"] == "TASK-039" and (node != ADD or row["handler_ids"] == "IntList/0000000B"),
                "wrong task or handler")
        require((row["module"], row["tokens"], row["static"], row["observed"]) == (*node[:2], "IL", "NATIVE"),
                "reviewed implementation")
        require(audit.graph.find(decl[0].split(",")[0], *decl[1:]) == [node[:2]], "reference forwarding")
        result[node] = decl
    require(result[ADD][-1] == SIGNATURE, "unexpected Add signature")
    return result


def candidates(audit):
    # Slice only these two real sites. A hypothetical T=Int32 never supplies the receiver.
    direct = (126, "direct", ADD)
    unknown = (12, "dynamic_or_address", INTERFACE)
    require(direct in audit.expand(RANGE), "AddRange IL_007E")
    require(unknown in audit.expand(DYNAMIC), "interface IL_000C")
    require(audit.graph.methods[INTERFACE[:2]][:2] ==
            ["System.Collections.Generic.ICollection`1", "Add"], "wrong interface")
    require(audit.graph.methods[INTERFACE[:2]][4] == "Abstract" and audit.shapes[INTERFACE[:2]][2],
            "concrete method substituted for interface")
    graph = {RANGE: [direct], DYNAMIC: [unknown]}
    for synthetic in (False, True):
        if synthetic:
            # This repetition and cycle are a unit control only.
            graph[RANGE].append((300, "direct", ADD))
            graph[ADD] = [(301, "direct", RANGE)]
        view = Potential([ADD, RANGE, DYNAMIC], lambda n: graph.get(n, ()), 8)
        require(view.hits[ADD] == 0b011 and view.stopped == [(DYNAMIC, *unknown)], "static reach or dynamic leak")
        require(view.hits[RANGE] == (0b011 if synthetic else 0b010) and len(view.sites) == (3 if synthetic else 1),
                "cycle or repeated edge lost")
    return ({node for i, node in enumerate(view.roots) if view.hits[ADD] & (1 << i)},
            {source for source, *_ in view.stopped})


def caller_sites(dll):
    # Scan the caller as metadata. The local manifest cannot attest its own receiver.
    with tempfile.TemporaryDirectory(prefix="list-add-") as temp:
        work = Path(temp)
        image = work / "image"
        image.mkdir()
        shutil.copyfile(dll, image / dll.name)
        project = ROOT / "tools/compat/bcl_audit/Scan.csproj"
        result = subprocess.run(["dotnet", "build", project, "--artifacts-path", work, "-c", "Release",
                                 "-p:NuGetAudit=false", "--nologo", "-v:q"], capture_output=True, timeout=180)
        require(result.returncode == 0, (result.stdout + result.stderr).decode("utf-8", errors="replace"))
        scan = work / "caller.jsonl"
        subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", work / "bin/Scan/release/Scan.dll",
                        image, scan], check=True, timeout=60)
        calls = []
        for line in scan.read_text(encoding="utf-8").splitlines():
            row = json.loads(line)
            if row[0] == "method":
                method = row[1:5]
            elif row[0] == "edge" and len(row) == 8 and row[6] == "Add":
                calls.append("\t".join([*method, *map(str, row[1:])]))
        return calls


def inputs(folder, runtime, build):
    pairs = [line.split("  ", 1) for line in (folder / "inputs.sha256").read_text(encoding="utf-8").splitlines()]
    pinned = {PureWindowsPath(path).name: h for h, path in pairs}
    require(len(pairs) == len(pinned) == 9, "manifest membership")
    for name, h in {**IMAGES, "System.Collections.dll": COLLECTIONS}.items():
        require(pinned[name] == h, "wrong runtime image " + name)
    source = ROOT / "src/vm/typed/list_value.cpp"
    dll = folder / "caller/bin/Release/net10.0/ListResize.dll"
    hosts = build / "tests/compat/priority"
    artifacts = (source, dll, Path(list_add.__file__), build / "novaclr.lib", hosts / "priority_plain.exe",
                 hosts / "bcl_audit_host.exe", *(runtime / n for n in (*IMAGES, "System.Collections.dll")))
    require({p.name for p in artifacts} == pinned.keys(), "unexpected manifest member")
    for item in artifacts:
        require(pinned[item.name] == digest(item), "manifest mismatch " + item.name)
    require((folder / "caller/ListResize.cs").read_text(encoding="utf-8") == CS, "different oracle")
    data = source.read_bytes()
    start = data.index(b"constexpr Entry entries[] = {")
    end = data.index(b"\n};", start)
    row = b"""    {"Add", Op::Add, 'V', "T"},"""
    require(data[start:end].count(row) == 1 and (folder / "without.cpp").read_bytes() ==
            data[:start] + data[start:end].replace(row, b"") + data[end:], "not a single binding ablation")
    names = ["oracle.tsv", "sites.tsv"] + [p + f for p in PHASES for f in FILES]
    for suffix in FILES:
        require((folder / ("baseline" + suffix)).read_bytes() == (folder / ("restore" + suffix)).read_bytes(),
                "restoration differs " + suffix)
    files = {name: (folder / name).read_text(encoding="utf-8").splitlines() for name in names}
    files["caller.il"] = caller_sites(dll)
    return digest(dll), files


def observations(caller, files):
    answers = dict(zip(NAMES, ((101,) * 5, (202,) * 5, INPUTS, tuple(~x for x in INPUTS), (0, 1, 1, 34, 33)),
                       strict=True))
    oracle = ["\t".join(("Entry", name, *map(str, values))) for name, values in answers.items()]
    require(files["oracle.tsv"] == oracle, "oracle values")
    sites = files["sites.tsv"]
    require(PureWindowsPath(sites[0]).parts[-2:] == ("10.0.14", LIB + ".dll"), "oracle image")
    expected = [f"{name}\t0600000{i}\t{pc}\t0A000011\t0600A450"
                for i, (name, pc) in enumerate(SITES.items(), 2)]
    require(sites[1:] == expected, "caller/token/PC mismatch")
    calls = [f"Entry\t{name}\tcc=00 arity=0 required=1 (Int32)->Int32\t0600000{i}\t{int(pc[3:], 16)}\t"
             f"callvirt\t0A000011\t\tclass [System.Collections]{OWNER}<Int32>\tAdd\t{SIGNATURE}"
             for i, (name, pc) in enumerate(SITES.items(), 2)]
    require(files["caller.il"] == calls, "wrong closed List<Int32>.Add calls")
    control = ["\t".join(("Entry::Control", caller, "06000005", "IL_0004", "0A000013", CORE,
                          "06000632", "System.Math::Abs", event)) for event in ("enter", "return")] * 5
    counts = "NovaCLR priority methods=5 rows=25 exceptions=0"
    passing = [f"PASS Entry::{n} 5" for n in NAMES] + [counts]
    failures = [passing[0], passing[-2], counts]
    baseline = [line.split("\t") for line in files["baseline.dispatch.tsv"]]
    require(all(len(r) == 6 for r in baseline) and
            sum(r[2:4] in (["6F", "0A000011"], ["100B8", "0000000B"]) for r in baseline)
            == 2 * len(SITES) * len(INPUTS), "unexpected List.Add dispatch count")
    changed = {"Entry::" + n for n in SITES}
    witnesses = []
    for line in sites[1:]:
        name, method, pc, raw, target = line.split("\t")
        root = "Entry::" + name
        pair = [[root, pc, op, arg, root, method] for op, arg in (("6F", raw), ("100B8", "0000000B"))]
        require([r for r in baseline if r[:2] == [root, pc]] == pair * 5, "native List.Add dispatch")
        for x, value in zip(INPUTS, answers[name], strict=True):
            sentinel = 2147483647 if value == -2147483648 else -2147483648
            failures += [f"{root} input={x} expected={value} actual={sentinel} status=5",
                         f"  invoke: 0x{method} {pc}: unsupported constructed receiver [ListResize.dll!Entry.{name}]"]
            witnesses.append(((LIB, target, ("Int32",), ()), (caller, method, pc, raw), x))
    for phase in PHASES:
        sites = [("Existing", "06000001", "IL_0010", "IL_0019")]
        if phase != "without":
            sites.append(("Resize", "06000002", "IL_0018", "IL_0021"))
        readers = ["\t".join(("Entry::" + name, caller, method, pc, raw, CORE,
                             target, OWNER + "::get_" + getter, event))
                   for name, method, count, capacity in sites for _ in INPUTS
                   for pc, raw, target, getter in ((count, "0A00000F", "0600A445", "Count"),
                                                 (capacity, "0A000010", "0600A443", "Capacity"))
                   for event in ("enter", "return")]
        require(files[phase + ".tsv"] == oracle and files[phase + ".managed.tsv"] == readers + control,
                "control drift")
        expected = failures if phase == "without" else passing
        for host in (".priority_plain.log", ".bcl_audit_host.log"):
            require(files[phase + host] == expected, "host mismatch " + phase + host)
        rows = [r for r in baseline if phase != "without" or r[4] not in changed]
        require(files[phase + ".dispatch.tsv"] == ["\t".join(r) for r in rows], "dispatch drift " + phase)
    return witnesses


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("list", "report", "scan", "shapes", "runtime", "build"):
        parser.add_argument("--" + key, required=True, type=Path)
    args = parser.parse_args()
    caller, files = inputs(args.list, args.runtime, args.build)
    events = observations(caller, files)
    audit = Instances(args.scan, args.shapes)
    refs = declarations(args.report / "ledger.csv", audit)
    static, dynamic = candidates(audit)
    # A declaration, not its three caller methods, is the unit of impact for one binding.
    measured = {}
    for target, site, value in events:
        key = ("10.0.14", "win-x64", CORE, MVID, *target, OWNER, "Add", refs[target][-1], "2001011300")
        measured.setdefault(key, set()).add(refs[target])
    require(len(set(events)) == len(events) == 15 and len({site for _, site, _ in events}) == 3, "witnesses")
    require(len(measured) == 1 and next(iter(measured.values())) == {refs[ADD]}, "measured impact")
    require({refs[n] for n in static} - {refs[ADD]} == {refs[RANGE]} and dynamic == {DYNAMIC}, "partition")
    print("PASS ablation only: witnesses=15 caller_sites=3 binding_keys=1 measured_declarations=1")
    print("PASS static_including_measured=2 static_only=1 dynamic_unknown=1 production_missing=unassessed")
    print("binding", *next(iter(measured)))
    print("declaration TASK-039 IntList/0000000B", *refs[ADD])
    print("first Entry::Resize", *events[0][1], "input", events[0][2], "status=5 unsupported constructed receiver")
    print("static-only", *refs[RANGE])
    print("unknown", DYNAMIC, "IL_000C dynamic_or_address", INTERFACE)
    cases = [("caller.il", 0, "<Int32>", "<UInt32>"),
             ("sites.tsv", 1, "0600A450", "0600A453"),
             ("sites.tsv", 2, "0A000011", "0A000012"),
             ("baseline.dispatch.tsv", None, "0000000B", "0000000C"),
             ("without.priority_plain.log", 3, "status=5", "status=0"),
             ("without.bcl_audit_host.log", 4, "IL_0012", "IL_0011"),
             ("without.priority_plain.log", 3, "actual=-2147483648", "actual=0"),
             ("restore.managed.tsv", None, "06000632", "0600A450"),
             ("restore.managed.tsv", 0, "0600A445", "0600A450"),
             ("restore.managed.tsv", 2, "0600A443", "0600A450"),
             ("restore.priority_plain.log", 1, "PASS", "FAIL"),
             ("without.dispatch.tsv", -1, "", "forged"),
             ("without.bcl_audit_host.log", -1, "Entry.After", "Entry.Before")]
    variants = []
    for name, i, old, new in cases:
        lines = files[name].copy()
        if i is None:
            i = next(j for j, line in enumerate(lines) if old in line)
        require(old in lines[i], "unused negative")
        lines[i] = lines[i].replace(old, new, 1)
        variants.append((name, {name: lines}))
    extra = "Entry::Resize\tIL_07FF\t100B8\t0000000B\tEntry::Resize\t06000002"
    variants.append(("extra dispatch", {key: files[key] + [extra]
                                        for key in ("baseline.dispatch.tsv", "restore.dispatch.tsv")}))
    for name, changes in variants:
        try:
            observations(caller, {**files, **changes})
        except ValueError:
            continue
        raise ValueError("accepted altered evidence " + name)
    print("PASS rejected_mutations=" + str(len(variants)) + " synthetic_duplicate_cycle=1")


if __name__ == "__main__":
    main()
