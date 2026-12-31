"""TEST-051: compare the scalar baseline with authenticated managed candidate calls."""
import argparse
from collections import Counter
import csv
import json
from pathlib import Path
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from bodies import bodies
from measure import measure, require, digest, positions

ISOLATED = {"Indirect": 0x29, "TypedValue": 0xC2, "TypedKind": 0xFE1D, "Varargs": 0xFE00,
            "DiscardPointer": 0xFE07, "StaticSlot": 0xFE07,
            "DiscardBuffer": 0xFE0F, "ShortBuffer": 0xFE0F, "CopiedBuffer": 0xFE0F,
            "OrderedIndirect": 0xFE13, "OrderedReturn": 0xFE13}
VARIANTS = {0x52: "M52Byte", 0x29: "M29Indirect", 0x5B: "M5BFloat",
            0x5D: "M5DFloat", 0x5E: "M5ENative"}
ORIGINAL = {
    "interior": ("Interior", 37, 37),
    "fill": ("Fill", 41, 42),
    "dispatch": ("Dispatch", 25, 26),
    "unwind": ("Unwind", 1, 13),
    "filter": ("Unwind", 2147483647, 51),
}


def generate(runtime, work):
    cases = bodies()
    with (work / "methods.tsv").open("w", encoding="ascii", newline="\n") as stream:
        for name, item in cases.items():
            print(name, item["il"], item["locals"], item["eh"], sep="\t", file=stream)
    with (work / "generated.txt").open("w", encoding="ascii") as stream:
        for name in cases:
            print(name, name, 7, file=stream)
    with (work / "original.txt").open("w", encoding="ascii") as stream:
        for name, (method, arg, _) in ORIGINAL.items():
            print(name, method, arg, file=stream)
    sdk = runtime.parents[2]
    dotnet = sdk / "dotnet.exe"
    csc = sdk / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    refs = sorted((sdk / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0").glob("*.dll"))
    settings = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                "framework": {"name": "Microsoft.NETCore.App", "version": "10.0.14"}}}
    (work / "Gen.runtimeconfig.json").write_text(json.dumps(settings), encoding="utf-8")
    subprocess.run([dotnet, csc, "-nologo", "-noconfig", "-nostdlib+", "-langversion:14",
                    "-target:exe", "-optimize+", "-deterministic+", "-warnaserror+", "-out:Gen.dll",
                    *["-r:" + str(p) for p in refs], HERE / "ManagedFixtures.cs"], cwd=work, check=True, timeout=120)
    manifest = subprocess.check_output([dotnet, "Gen.dll"], cwd=work, timeout=120).decode("ascii")
    (work / "generated.tsv").write_bytes(manifest.encode("ascii"))
    with (work / "isolated.txt").open("w", encoding="ascii") as stream:
        for line in manifest.splitlines():
            name, token, *_ = line.split("\t")
            if name in ISOLATED:
                print(name, token, file=stream)
    return cases


def read_manifest(manifest, cases, catalog):
    definitions = {}
    for line in manifest.splitlines():
        name, token, raw, locals_, eh_count = line.split("\t")
        require(name not in definitions and int(token) == 0x06000001 + len(definitions), "method table drift")
        definitions[name] = (int(token), raw)
        if name in cases:
            case = cases[name]
            require((raw, locals_, int(eh_count)) == (case["il"], case["locals"], case["clauses"]),
                    f"{name}: generated IL, locals or EH drift")
            source = definitions["Varargs"][1] if name == "MFE00" else raw
            require(case["op"] in {op for _, op in positions(source, catalog)}, f"{name}: missing target")
    require(set(definitions) == set(cases) | set(ISOLATED) |
            {".ctor", "Value", "Identity", "GetAddress", "Derived..ctor", "Derived.Value"},
            "missing definition")
    require(definitions["Derived..ctor"] == (0x06000096, "0228010000062A") and
            definitions["Derived.Value"] == (0x06000097, "1F0C2A"), "wrong override metadata")
    require(definitions["DiscardPointer"] == (0x06000098, "7301000006FE070200000626022A") and
            definitions["StaticSlot"] == (0x06000099, "739600000625FE0703000006730300000A6F0400000A2A"),
            "wrong virtual pointer controls")
    require(definitions["GetAddress"] == (0x06000092, "FE06030000062A"), "invalid pointer producer")
    require(definitions["DiscardBuffer"] == (0x0600009A, "1AE0FE0F26022A") and
            definitions["ShortBuffer"] == (0x0600009B, "1F19E0FE0F1F0D730500000A0A1200280600000A02582A") and
            definitions["CopiedBuffer"] == (0x0600009C, "1F1AE0FE0F1F0D730500000A0A06261200280600000A02582A"),
            "stack window control changed")
    require(definitions["OrderedIndirect"] == (0x0600009D, "0F00FE1371030000012A") and
            definitions["OrderedReturn"] == (0x0600009E, "02FE132A"), "volatile controls changed")
    for name, target in ISOLATED.items():
        require(target in {op for _, op in positions(definitions[name][1], catalog)}, "isolated target missing")
    return definitions


def reconcile(rows, manifest, emitted):
    catalog = {int(row["encoding"], 16): [row["mnemonic"], row["operand"]] for row in rows}
    cases = bodies()
    targets = {case["op"] for case in cases.values()}
    require(len(catalog) == len(rows) == 219 and len(targets) == 136, "wrong opcode or carrier count")
    require(set(cases) == {f"M{op:02X}" for op in targets} | set(VARIANTS.values()), "probe inventory drift")
    require(all(case["op"] in catalog for case in cases.values()), "unknown target")
    definitions = read_manifest(manifest, cases, catalog)
    generated = {token: raw for token, raw in definitions.values()}
    originals = {"interior": 6, "fill": 7, "dispatch": 8, "unwind": 10, "filter": 10}
    records = {}
    names = set(cases) | set(ORIGINAL) | set(ISOLATED)
    for line in emitted.splitlines():
        kind, name, *fields = line.split("\t")
        require(name in names, "unexpected managed test")
        record = records.setdefault(name, {"methods": {}})
        methods = record["methods"]
        require("outcome" not in record, f"{name}: duplicate result or late data")
        if name in ISOLATED:
            require(kind == "isolated" and int(fields[0]) == definitions[name][0], "isolated identity mismatch")
            stage = fields[1]
            record.update(outcome=kind, stage=stage, token=int(fields[0]), category="ISOLATED_PLAN")
            if stage == "encoded":
                require(len(fields) == 2, "spurious isolated execution")
            else:
                _, _, status, image, failed, offset, reason = fields
                require(stage in ("bind", "prepare", "encode") and status in
                        ("Unsupported", "BadImage", "ResolutionFailed") and reason, "invalid isolated refusal")
                direct = (int(image) == 0 and int(failed) == int(fields[0]) and
                          (int(offset), ISOLATED[name]) in positions(definitions[name][1], catalog))
                record.update(status=status, image=int(image), failedToken=int(failed),
                              offset=int(offset), reason=reason, atTarget=direct)
            if name == "StaticSlot":
                require(stage == "prepare" and record.get("atTarget") and record["status"] == "BadImage",
                        "ldvirtftn accepted a static slot or rejected at an unrelated instruction")
            if name == "OrderedReturn":
                require(stage == "prepare" and record.get("atTarget") and record["status"] == "BadImage",
                        "volatile.ret was accepted or rejection missed the prefix")
            if name in ("DiscardBuffer", "ShortBuffer"):
                require(stage == "prepare" and record.get("atTarget") and record["status"] == "Unsupported",
                        "unproven stack buffer escaped preflight or was rejected for another reason")
            if name == "CopiedBuffer":
                require(stage == "encoded", "frame-local copied stack buffer was not encoded")
            continue
        if kind == "collections":
            require("collections" not in record and methods and len(fields) == 3 and
                    int(fields[0]) > 0 and set(fields[1:]) <= {"0", "1"}, "invalid collection observation")
            record["collections"] = list(map(int, fields))
            continue
        if kind == "local-bytes":
            require("localBytes" not in record and methods and len(fields) == 1 and int(fields[0]) > 0,
                    "invalid stack window observation")
            record["localBytes"] = int(fields[0])
            continue
        if kind == "transfers":
            require("transfers" not in record and methods and len(fields) == 4, "invalid transfer observation")
            record["transfers"] = list(map(int, fields))
            continue
        if kind == "method":
            mid, image, token, raw, offsets = fields
            mid, image, token = int(mid), int(image), int(token)
            require(mid > 0 and mid not in methods and 0 <= image <= 3, f"{name}: invalid method identity")
            if image == 0 and name in cases:
                require(generated.get(token) == raw, f"{name}: incorrect generated method body")
            sites = positions(raw, catalog)
            ir = [value.split(":") for value in offsets.split(",") if value]
            checked = [int(offset) for offset, _ in ir]
            require(all(kind in ("N", "I", "B", "R") for _, kind in ir), "unknown IR marker")
            # A metered position can be retained after a type query or a
            # constant branch has been replaced. It is not evidence of running
            # the replaced operation. Identity conversions and pop are distinct.
            kinds = {int(offset): kind for offset, kind in ir}
            if name == "MFE0F" and image == 0:
                require(kinds.get(3) == "R", "allocation replaced by a non-allocating operation")
            if name == "MFE13" and image == 0 and token == definitions[name][0]:
                require(all(kinds.get(at) == "R" for at in (9, 14, 21, 26, 33)), "volatile access replaced")
            if name == "MFE07" and image == 0 and token == definitions[name][0]:
                require(all(kinds.get(at) == "R" for at in (6, 12, 17)), "virtual delegate site replaced")
            projected = [at for at, op in sites if kinds.get(at) in ("N", "I", "B") and
                         (op in (0x28, 0x6F, 0xD0) or 0x2C <= op <= 0x45 and op != 0x38)]
            require(checked and checked == sorted(set(checked)) and set(checked) <= {v for v, _ in sites},
                    f"{name}: illegal checked position")
            methods[mid] = dict(token=token, image=image, il=raw, checked=checked, decoded=sites, projected=projected)
            continue

        token = definitions[name][0] if name in cases else 0x06000000 + originals[name]
        require(int(fields[0]) == token, f"{name}: entry mismatch")
        record.update(token=token, outcome=kind, expected=cases[name]["expected"] if name in cases else ORIGINAL[name][2],
                      argument=7 if name in cases else ORIGINAL[name][1])
        if kind == "reject":
            require("collections" not in record, "collection observed on refusal")
            require("transfers" not in record and "localBytes" not in record, "positive counter on a refusal")
            _, stage, status, image, failed, offset, file_at, steps, reason = fields
            require(stage in ("bind", "prepare", "encode", "execute") and status in
                    ("Unsupported", "ResolutionFailed", "BadImage", "ManagedException"), "invalid diagnostic")
            require(reason and (stage == "execute" or int(steps) == 0), "preflight ran managed code")
            require(bool(methods) == (stage in ("encode", "execute")), "rejection stage disagrees with checked plan")
            directly = False
            if name in cases:
                target = "Varargs" if name == "MFE00" else name
                owner, source = definitions[target]
                directly = (int(image) == 0 and int(failed) == owner and
                            (int(offset), cases[name]["op"]) in positions(source, catalog))
            category = ("LATE_REJECTION" if stage == "execute" else
                        "BAD_IMAGE_REVIEW" if status == "BadImage" else
                        "UNSUPPORTED_AT_TARGET" if directly and status == "Unsupported" else
                        "DEPENDENCY_OR_OTHER")
            record.update(category=category, stage=stage, status=status, image=int(image), failedToken=int(failed),
                          offset=int(offset), fileOffset=int(file_at), steps=int(steps), reason=reason)
            continue

        require(kind == "return" and len(fields) == 4, "unexpected managed result")
        _, value, steps, trace = fields
        events = [tuple(map(int, pair.split(":"))) for pair in trace.split(",") if pair]
        require(events and len(events) == int(steps) and int(value) == record["expected"], f"{name}: wrong result")
        for mid, at in events:
            require(mid in methods and at in methods[mid]["checked"], f"{name}: unverified event")
        root, first = events[0]
        require(first == 0 and methods[root]["image"] == 0 and methods[root]["token"] == token,
                f"{name}: wrong trace root")
        path = [at for mid, at in events if mid == root]
        if name in cases:
            # These generated bodies are straight-line, including the taken
            # catch/finally handlers. The switch skips the fallthrough return.
            target = definitions["Varargs" if name == "MFE00" else name][0]
            require(any(methods[mid]["image"] == 0 and methods[mid]["token"] == target and
                        (at, cases[name]["op"]) in methods[mid]["decoded"] for mid, at in events),
                    f"{name}: missing target event in the declaring method")
            expected = sorted({at for at, _ in positions(cases[name]["il"], catalog)})
            if name == "MFE13":
                require(record.get("collections") == [1, 1, 1], "missing publication, write or explicit collection")
                begin, end = events.index((root, 21)), events.index((root, 26))
                frames = [(methods[mid]["image"], methods[mid]["token"], at) for mid, at in events[begin + 1:end]]
                require(frames == [(1, 0x060005DA, at) for at in (0, 1, 2, 3)] +
                        [(1, 0x060005CD, at) for at in (0, 1, 2, 4, 5, 6, 7, 8, 9, 14)] +
                        [(1, 0x060005DA, 8)], "wrong framework GC.Collect path between publication and read")
            if name == "MFE0F":
                require(record.get("localBytes") == 26, "wrong frame buffer peak")
                entered = [(methods[mid]["image"], methods[mid]["token"], at) for mid, at in events]
                require(entered == [(0, token, at) for at in (0, 2, 3, 5, 7)] +
                        [(1, 0x06001E76, at) for at in (0, 5, 22, 23, 24, 31, 32, 33, 38, 39, 40, 45)] +
                        [(0, token, at) for at in (12, 13, 15)] +
                        [(1, 0x06001E7A, at) for at in (0, 1, 6)] +
                        [(0, token, at) for at in (20, 21, 22)], "wrong Span producer or consumer execution")
                require(methods[root]["checked"] == path and (3, 0xFE0F) in methods[root]["decoded"],
                        "missing checked localloc")
            if name == "MFE07":
                start = events.index((root, 6))
                suffix = [(methods[mid]["image"], methods[mid]["token"], at) for mid, at in events[start:]]
                override = definitions["Derived.Value"][0]
                require(suffix == [(0, token, at) for at in (6, 12, 17)] +
                        [(0, override, 0), (0, override, 2), (0, token, 22)],
                        "virtual delegate did not invoke the override before returning")
            if name in ("M27", "MFE14", "M01"):
                counts = {"M27": [1, 0, 0, 1], "MFE14": [0, 1, 0, 1], "M01": [0, 0, 1, 1]}
                require(record.get("transfers") == counts[name], f"{name}: missing transfer or extra frame")
                if name == "MFE14":
                    require(expected[-1] == 8, "unexpected tail-call layout")
                    expected.pop()  # Mandatory ret in the source, never charged after transfer.
                if name != "M01":
                    forwarded = [(methods[mid]["image"], methods[mid]["token"], at) for mid, at in events]
                    require(forwarded == [(0, token, at) for at in expected] +
                            [(0, definitions["Identity"][0], at) for at in (0, 1)], "wrong downstream frame")
            if name == "M45":
                expected.remove(12)
                expected.remove(13)
            require(path == expected, f"{name}: trace skipped or duplicated an entry instruction")
        else:
            require(events[-1][0] == root and (path[-1], 0x2A) in methods[root]["decoded"], "missing root return")
            if name in ("filter", "unwind"):
                expect = [0, 1, 6, 7]
                expect += [12, 13] if name == "unwind" else [15, 20, 21, 27, 28, 33, 34, 36, 37, 39, 41, 42, 44, 45]
                require(path == expect + [47, 52, 54, 55, 60, 61, 62, 67, 68], f"{name}: wrong EH edge")
        record.update(category="RETURNED", value=int(value), steps=int(steps), trace=events)
    require(set(records) == names and all("category" in item for item in records.values()), "missing result")
    return records


def report(rows, records):
    cases = bodies()
    generated, original, framework, checks, projected = (Counter() for _ in range(5))
    for name, item in records.items():
        events = Counter(item.get("trace", []))
        for mid, body in item["methods"].items():
            for at, op in body["decoded"]:
                if at in body["checked"]:
                    checks[op] += 1
                source = framework if body["image"] != 0 else generated if name in cases else original
                if at in body["projected"]:
                    projected[op] += events[mid, at]
                else:
                    source[op] += events[mid, at]
    merged = []
    for row in rows:
        enc = row["encoding"]
        op = int(enc, 16)
        scalar = int(row["executedEvents"])
        name = "M" + enc
        carrier = records.get(name, {})
        variant = records.get(VARIANTS.get(op), {})
        seen = scalar + original[op] + generated[op] + framework[op]
        if carrier.get("category") == "RETURNED":
            require(generated[op] + projected[op] > 0, f"{name}: missing generated target event")
        merged.append(dict(encoding=enc, mnemonic=row["mnemonic"], group=cases.get(name, {}).get("group", "baseline"),
                           scalarEvents=scalar, managedChecked=checks[op], originalEvents=original[op],
                           generatedEvents=generated[op], frameworkEvents=framework[op], projectedEvents=projected[op], totalEvents=seen,
                           status="EXECUTED" if seen else "NOT_EXECUTED", probe=carrier.get("category", ""),
                           alternative=variant.get("category", ""), altReason=variant.get("reason", ""),
                           stage=carrier.get("stage", ""), failure=carrier.get("status", ""),
                           image=carrier.get("image", ""), failedToken=carrier.get("failedToken", ""),
                           il=carrier.get("offset", ""), reason=carrier.get("reason", "")))
    return merged


def run(root, source, runtime, fixtures, candidate, out, debug):
    require(not out.exists(), "choose a fresh output directory")
    inputs = [HERE / p for p in ("managed.py", "managed.cpp", "ManagedFixtures.cs", "bodies.py")]
    inputs += [candidate, fixtures / "original/KernelCases.dll"]
    inputs += [runtime / (name + ".dll") for name in ("System.Private.CoreLib", "System.Runtime", "System.Collections")]
    hashes = {p.name: digest(p) for p in inputs}
    out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=out.parent) as directory:
        work = Path(directory)
        baseline = measure(root, source, runtime, fixtures, candidate, work / "scalar", debug)
        require(baseline["inputSha256"][candidate.name] == hashes[candidate.name], "mixed candidates")
        with (work / "scalar/opcodes.csv").open(encoding="utf-8", newline="") as stream:
            rows = list(csv.DictReader(stream))
        cases = generate(runtime, work)
        subprocess.run(["cl", "/nologo", "/std:c++17", "/EHsc", "/utf-8", "/W4", "/WX", "/permissive-",
                        *baseline["options"], "/I" + str(source / "src"), HERE / "managed.cpp",
                        candidate, "bcrypt.lib", "/Fe:managed.exe"], cwd=work, check=True, timeout=120)
        dll = work / "Coverage.dll"
        hashes[dll.name] = digest(dll)
        raw = subprocess.check_output([work / "managed.exe", fixtures / "original/KernelCases.dll", runtime],
                                      cwd=work, timeout=120)
        (work / "observed.tsv").write_bytes(raw)
        subprocess.run([runtime.parents[2] / "dotnet.exe", "Gen.dll", fixtures / "original/KernelCases.dll",
                        *inputs[-3:]], cwd=work, check=True, timeout=120)
        require(hashes == {p.name: digest(p) for p in [*inputs, dll]}, "inputs changed during measurement")
        records = reconcile(rows, (work / "generated.tsv").read_text(encoding="ascii"), raw.decode("ascii"))
        merged = report(rows, records)
        with (work / "opcodes.csv").open("w", encoding="utf-8", newline="") as stream:
            writer = csv.DictWriter(stream, fieldnames=list(merged[0]), lineterminator="\n")
            writer.writeheader()
            writer.writerows(merged)
        missing = [row["encoding"] for row in merged if not row["totalEvents"]]
        primary = {k: v for k, v in cases.items() if k not in VARIANTS.values()}
        summary = dict(target="win-x64", backend="NovaCLR slot interpreter", patch=baseline["patch"],
                       corpusSha256=baseline["corpusSha256"], inputSha256=hashes, total=len(merged),
                       scalar=baseline["executed"], executed=len(merged) - len(missing), notExecuted=missing,
                       checked=sum(bool(int(row["checkedSites"]) or item["managedChecked"])
                                   for row, item in zip(rows, merged)),
                       managedEvents=sum(r.get("steps", 0) for r in records.values() if r["outcome"] == "return"),
                       projectedEvents=sum(item["projectedEvents"] for item in merged),
                       original={name: records[name]["category"] for name in ORIGINAL},
                       groups={g: Counter(records[k]["category"] for k, v in primary.items() if v["group"] == g)
                               for g in sorted({v["group"] for v in cases.values()})},
                       generated=Counter(records[k]["category"] for k in primary),
                       alternatives={k: records[k]["category"] for k in VARIANTS.values()},
                       isolated={k: records[k] for k in ISOLATED},
                       rejectedAtExecution=[k for k, rec in records.items() if rec.get("stage") == "execute"],
                       rawSha256=digest(work / "observed.tsv"), executableSha256=digest(work / "managed.exe"),
                       completion="PARTIAL")
        for filename, content in (("summary.json", summary), ("cases.json", records)):
            (work / filename).write_text(json.dumps(content, sort_keys=True, indent=2) + "\n",
                                         encoding="utf-8", newline="\n")
        out.mkdir()
        for filename in ("scalar", "opcodes.csv", "summary.json", "observed.tsv", "generated.tsv", "methods.tsv",
                         "Coverage.dll", "cases.json"):
            (work / filename).rename(out / filename)
        return summary


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=HERE.parents[3])
    for key in ("runtime", "fixtures", "candidate", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--source", type=Path, help="candidate source directory if different from --root")
    parser.add_argument("--debug", action="store_true")
    parser.add_argument("--require-complete", action="store_true")
    args = parser.parse_args()
    result = run(args.root.resolve(), (args.source or args.root).resolve(), args.runtime.resolve(),
                 args.fixtures.resolve(), args.candidate.resolve(), args.out.resolve(), args.debug)
    print(f"TEST-051 PARTIAL: {result['scalar']} scalar, {result['checked']} checked, "
          f"{result['executed']}/{result['total']} executed, {len(result['notExecuted'])} missing, "
          f"late rejections {result['rejectedAtExecution']}")
    return 3 if args.require_complete and (result["notExecuted"] or result["rejectedAtExecution"]) else 0


if __name__ == "__main__":
    raise SystemExit(main())
