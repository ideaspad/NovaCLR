"""R8 local evidence review. Research observations never discharge release tests."""
import argparse
from collections import Counter
from contextlib import redirect_stdout
import csv
import hashlib
import io
import json
from pathlib import Path, PureWindowsPath
import re
import sys
from zipfile import BadZipFile, ZipFile


PATCH = "10.0.14"
SDK = "10.0.403"
TARGET = "win-x64"
CONFIGS = ("Debug", "Release")
SAMPLES = ("inventory", "manifest", "language", "il", "wasm", "upstream", "audit", "library")


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def sha(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def identity(value):
    require(re.fullmatch("[0-9a-f]{64}", value), "invalid digest")
    return value


def member(root, name):
    path = root / name
    require(not PureWindowsPath(name).drive and not Path(name).is_absolute()
            and path.resolve().is_relative_to(root.resolve()), "external evidence path")
    return path


def unique(pairs):
    result = dict(pairs)
    require(len(result) == len(pairs), "duplicate JSON key")
    return result


def read(path):
    return json.loads(path.read_text(encoding="utf-8-sig"), object_pairs_hook=unique)


def rows(path):
    with path.open(encoding="utf-8-sig", newline="") as stream:
        reader = csv.DictReader(stream, delimiter="\t" if path.suffix == ".tsv" else ",", strict=True)
        require(reader.fieldnames and len(set(reader.fieldnames)) == len(reader.fieldnames), "CSV header")
        for row in reader:
            require(None not in row and None not in row.values(), "CSV row width")
            yield row


def library(inputs):
    matches = [digest.lower() for path, digest in inputs if PureWindowsPath(path).name == "novaclr.lib"]
    require(len(matches) == 1, "expected one native library")
    return identity(matches[0])


def inventory(folder):
    data = read(folder / "summary.json")
    require((data["patch"], data["sdk"], data["managed"], data["target"], data["execution"])
            == (PATCH, SDK, 172, ".NETCoreApp,Version=v10.0/win-x64", "NOT_RUN"), "inventory identity")
    require(len(data["files"]) == 14 and "members.csv" in data["files"], "missing inventory files")
    for name, pin in data["files"].items():
        require(sha(member(folder, name)) == pin, "inventory input drift")
    cases, keys = set(), set()
    for row in rows(folder / "members.csv"):
        cases.add(identity(row["case_id"]))
        key = tuple(row[k] for k in ("assembly_identity", "type", "kind", "name", "signature"))
        require(key not in keys and row["execution"] == "NOT_RUN", "duplicate or executed declaration")
        keys.add(key)
    counts = data["declarations"]
    require(len(keys) == len(cases) == counts["unique"] == counts["unverified"] == 54602
            and counts["duplicate_keys"] == 0, "member denominator")
    return dict(summary=sha(folder / "summary.json"), implementation=identity(data["implementation_sha256"]),
                reference=identity(data["reference_sha256"]), not_run=len(cases)), cases


def manifest(folder):
    libraries = {}
    transcripts = set()
    for config in CONFIGS:
        base = folder / ("result-" + config)
        observed = base / "reference/observed.tsv"
        receipts = list(rows(base / "hashes.csv"))
        libraries[config] = library((r["Path"], r["Hash"]) for r in receipts)
        pin = sha(observed)
        require(any(PureWindowsPath(r["Path"]).name == observed.name and r["Hash"].lower() == pin
                    for r in receipts), "framework transcript hash")
        transcripts.add(pin)
        refs = list(rows(observed))
        resolved = [r for r in refs if r["resolved"] != "outside-package"]
        require(len({(r["source"], r["ref"]) for r in refs}) == len(refs) == 965
                and len(resolved) == 932 and sum(r["request"] != r["resolved"] for r in resolved) == 126,
                "framework edges")
        log = (base / "manifest.log").read_text(encoding="utf-8-sig").splitlines()
        require(log == [
            "BindingScope assemblies=172 AssemblyRef=932 redirects=126 outside-package=33 TypeRef=14449 altered-rejected=172",
            "Catalog ordinary=64 framework=172 full-seal rejection-recovery generation-reset OK",
        ], "invalid manifest probe")
    require(len(transcripts) == 1, "framework reference differs between configurations")
    return dict(libraries=libraries, transcript=transcripts.pop(), resolved=932, outside=33, redirects=126)


def language(folder):
    data = read(folder / "summary.json")
    evidence = {}
    transcripts = []
    for config in CONFIGS:
        base = folder / config
        path = base / "observations.jsonl"
        summary = data["results"][config]
        require(sha(path) == summary["observations"], "language transcript changed")
        names, counts, modes = set(), Counter(), Counter()
        records = []
        with path.open(encoding="utf-8") as source:
            for line in source:
                row = json.loads(line, object_pairs_hook=unique)
                require(row.pop("abi_configuration") == config and row["executor"] == "NovaCLR", "executor")
                names.add(tuple(row[k] for k in ("optimization", "image", "entry", "argument")))
                verdict = row["verdict"]
                control = row["expected"] == "missing"
                modes[row["optimization"], control] += 1
                if verdict == "control":
                    require(control and tuple(row[k] for k in ("operation", "code", "phase", "effects", "steps",
                                                               "health", "disposition")) == ("resolve", 6, 6, 0, 0, 1, 1),
                            "invalid resolution control")
                if verdict == "match":
                    require(not control and row["code"] == 0 and row["actual"] == row["expected"],
                            "incorrect match")
                counts[verdict] += 1
                records.append(row)
        require(len(records) == len(names) == 1520 and dict(counts) == summary["counts"]
                and all(modes[m, False] == 718 and modes[m, True] == 42 for m in CONFIGS), "language denominator")
        evidence[config] = dict(library=library(read(base / "build.json")["inputs"].items()),
                                observations=sha(path), counts=dict(counts))
        transcripts.append(records)
    parity = transcripts[0] == transcripts[1]
    ok = parity and all(v["counts"] == {"match": 1436, "control": 84} for v in evidence.values())
    require(data["parity"] is parity and data["matrix_passed"] is ok, "language result drift")
    return dict(configs=evidence, reference=identity(data["reference"]), parity=parity, registered_pass=ok)


def opcodes(folder, base):
    data = read(folder / "summary.json")
    require((data["target"], data["patch"], data["backend"]) == (TARGET, PATCH, "NovaCLR slot interpreter")
            and data["corpusSha256"] == base["implementation"], "IL target or pack")
    require(sha(folder / "observed.tsv") == data["rawSha256"], "IL raw trace")
    missing, seen = [], set()
    for row in rows(folder / "opcodes.csv"):
        code = row["encoding"]
        require(code not in seen, "duplicate opcode")
        seen.add(code)
        fields = ("scalarEvents", "originalEvents", "generatedEvents", "frameworkEvents")
        events = [int(row[k]) for k in fields]
        total = sum(events)
        require(min(events) >= 0 and total == int(row["totalEvents"]) and
                row["status"] == ("EXECUTED" if total else "NOT_EXECUTED"), "opcode event count")
        if not total:
            missing.append(code)
    require(data["total"] == len(seen) == 219 and data["notExecuted"] == missing and
            data["executed"] == len(seen) - len(missing), "IL denominator")
    return dict(library=identity(data["inputSha256"]["novaclr.lib"]), executed=data["executed"],
                missing=len(missing), projected=data["projectedEvents"], raw=data["rawSha256"])


def check_event(row, raw):
    require(sha(raw) == row["raw"], "raw trace changed")
    receipt = read(raw)
    fields = ("application", "corpus", "header", "library", "runner", "target")
    require(receipt["identity"] == {key: row[key] for key in fields}, "receipt identity")
    caller, token, il, step, role = row["call_site"].split(":")
    require(re.fullmatch("step[1-9][0-9]*", step), "invalid call site")
    index = int(step[4:]) - 1
    trace, images = receipt["trace"], receipt["images"]
    origin = trace[index]
    require(origin["step"] == index + 1 and 0 <= origin["image"] < len(images)
            and 0 <= origin["target_image"] < len(images) and images[origin["image"]] == caller
            and f'{origin["token"]:08X}' == token and f'IL_{origin["il"]:04X}' == il
            and images[origin["target_image"]] == row["image"]
            and f'{origin["target_token"]:08X}' == row["token"], "caller or target drift")
    body = row["source"] == "original_il"
    entered = trace[index + 1] if body else origin
    if body:
        require(entered["image"] == origin["target_image"] and entered["token"] == origin["target_token"],
                "missing callee")
    require(body == (role == "body") and entered["backend"] == row["backend"], "wrong physical backend")


def audit(folder, base, cases):
    data = read(folder / "summary.json")
    require(data["inventory"] == base["summary"], "audit for another inventory")
    states = {}
    for row in rows(folder / "declarations.csv"):
        key = row["case_id"]
        require(key in cases and key not in states, "foreign or duplicate declaration")
        states[key] = row["state"]
    require(len(states) == data["declarations"] and states.keys() == cases and Counter(states.values()) == {
        "NOT_RUN": data["not_run"], "REVIEW_REQUIRED": data["review"]}, "incomplete audit denominator")
    events, calls, libs, reviewed = Counter(), Counter(), set(), set()
    for path in sorted(folder.glob("*/events.csv")):
        for row in rows(path):
            require(row["runner"] == "NovaCLR" and row["target"] == TARGET
                    and row["corpus"] == base["implementation"], "wrong execution subject")
            raw = path.parent / "blobs" / identity(row["raw"])
            check_event(row, raw)
            libs.add(identity(row["library"]))
            reviewed.add(row["case_id"])
            events[row["source"]] += 1
        for case in read(path.with_name("runs.json")):
            calls[case["status"]] += 1
            if case["status"] == "MATCH":
                require(case["reference"] == case["result"], "audit result differs")
    require(len(libs) == 1 and dict(events) == data["mapped"] and dict(calls) == data["runs"]
            and reviewed == {key for key, state in states.items() if state == "REVIEW_REQUIRED"},
            "audit path or run mismatch")
    return dict(library=libs.pop(), observed=dict(events), runs=dict(calls), review=len(reviewed),
                not_run=data["not_run"])


def upstream(folder):
    data = read(folder / "comparison.json")
    require((data["target"], data["sdk"], data["patch"]) == (TARGET, SDK, PATCH), "upstream identity")
    results, calls, files = Counter(), set(), set()
    for case in data["cases"]:
        key = tuple(case[k] for k in ("assembly", "type", "method", "signature"))
        require(key not in calls and sha(member(folder, key[0])) == case["dll"], "upstream fixture")
        calls.add(key)
        files.add(case["dll"])
        results[case["status"]] += 1
        if case["status"] == "MATCH":
            require(case["expected"] == case["observed"] and case["exit_code"] == 0, "upstream mismatch")
    require(len(calls) == 24 and len(files) == 23 and len(set(data["void_not_run"])) == 20,
            "expected expanded upstream selection")
    return dict(library=identity(data["candidate"]["library"]), counts=dict(results), void_not_run=20)


def library_probe(folder):
    data = read(folder / "library.json")
    ref, client = folder / "reference", folder / "client"
    require(data["application_approved"] is False and
            sha(ref / "Euclid.dll") == sha(client / "Euclid.dll") == data["dll"], "library identity")
    for name, (_, digest) in data["sources"].items():
        require(sha(member(ref, name)) == digest, "library source changed")
    expected = list(rows(ref / "microsoft.stdout"))
    require(len(data["rows"]) == len(expected) == 19, "library denominator")
    outcomes = Counter()
    for oracle, row in zip(expected, data["rows"], strict=True):
        method, arg, value = (row[k] for k in ("method", "input", "result"))
        require(all(row[k] == v for k, v in oracle.items()), "library reference mismatch")
        name = method + "-" + arg
        code, command = read(member(client, name + ".json"))
        require(command[-2:] == [method, arg] and code == row["code"], "library command mismatch")
        actual = member(client, name + ".stdout").read_text(encoding="utf-8")
        require(actual.splitlines() == row["actual"].splitlines(), "library transcript mismatch")
        status = "MATCH" if actual.splitlines() == ["method,input,result", f"{method},{arg},{value}"] else "DIFFER"
        require(row["status"] == ("REJECTED" if code else status), "library verdict")
        outcomes[row["status"]] += 1
    require(dict(outcomes) == data["states"], "library totals")
    return dict(library=identity(data["files"]["novaclr.lib"]), approved_application=False,
                dll=data["dll"], outcomes=dict(outcomes))


def wasm(folder):
    data = read(folder / "summary.json")
    require(data["target"] == "wasm32" and data["result"].startswith("PASS wasm32 ")
            and data["node"] and len(set(data["browsers"])) >= 2, "Wasm sample scope")
    require(data["result"] in (folder / "node.log").read_text(encoding="utf-8"), "Node result absent")
    for i, agent in enumerate(data["browsers"]):
        log = (folder / f"browser{i}.log").read_text(encoding="utf-8")
        require(agent in log and data["result"] in log, "browser result absent")
    return dict(library=identity(data["sha256"]["library"]), tool_pack=data["pack"], measured=data["result"],
                browsers=len(data["browsers"]), summary=sha(folder / "summary.json"))


def product(folder, package, archive):
    report = read(folder / "product.json")
    require(report["schema"] == 1 and report["target"] == TARGET and report["zip_sha256"] == package
            and report["release"] is False, "foreign product or release claim")
    checks = report["checks"]
    required = {"049.members", "053.inputs", "053.upstream", "053.application", "053.deployment",
                "053.symbols", "053.safety", "053.licenses", "053.performance", "053.rollback", "053.approval"}
    require(checks.keys() == required and set(checks.values()) <= {"MISSING", "PARTIAL"}
            and {item.split(" ", 1)[0] for item in report["blockers"]} == required, "incomplete product review")
    require("distribution.csv" in report["evidence"], "missing product inventory")
    for name, digest in report["evidence"].items():
        require(sha(member(folder, name)) == identity(digest), "product receipt changed")
    listing = {}
    with ZipFile(archive) as package_file:
        for row in rows(folder / "distribution.csv"):
            name = row["path"]
            require(name not in listing and int(row["size"]) == package_file.getinfo(name).file_size,
                    "duplicate or mismatched product entry")
            with package_file.open(name) as source:
                digest = hashlib.file_digest(source, "sha256").hexdigest()
            require(digest == row["sha256"], "product member drift")
            listing[name] = digest
        require(sorted(listing) == sorted(package_file.namelist()) and len(listing) == report["files"]
                and hashlib.sha256("\n".join(sorted(listing)).encode()).hexdigest() == report["members_sha256"],
                "product inventory drift")
    drills = [f"rollback-{c}.json" for c in CONFIGS if f"rollback-{c}.json" in report["evidence"]]
    if drills:
        require(len(drills) == 2 and "prior.json" in report["evidence"], "incomplete rollback")
        prior = read(folder / "prior.json")["digest"]
        for config, name in zip(CONFIGS, drills, strict=True):
            drill = read(folder / name)
            old, new, restored = (drill[k] for k in ("baseline", "candidate", "restored"))
            require(old["package"] == restored["package"] == prior != package == new["package"]
                    and old["library"] == restored["library"] and new["library"] == listing[f"{config}/lib/novaclr.lib"]
                    and len({old["generation"], new["generation"], restored["generation"]}) == 3
                    and new["rejected_generation"] == old["generation"]
                    and restored["rejected_generation"] == new["generation"], "rollback identity mismatch")
    return dict(stage=report["stage"], package=package, blockers=report["blockers"],
                receipt=sha(folder / "product.json"), checked_members=len(listing), local_drills=len(drills))


def candidate(args):
    require(args.zip.is_file() and sha(args.zip) == identity(args.sha256), "candidate package mismatch")
    result = product(args.product, args.sha256, args.zip)
    if args.bundle:
        sys.path.insert(0, str(Path(__file__).resolve().parent))
        import check

        with redirect_stdout(io.StringIO()) as log:
            status = check.reconcile(args.bundle, identity(args.plan_sha256))
        packages = {row["package"] for row in check.rows(args.bundle / "plan.csv", check.PLAN)
                    if row["target"] == TARGET}
        require(packages == {args.sha256}, "plan references another Windows package")
        result.update(plan=args.plan_sha256, reconciliation=status, details=log.getvalue().splitlines())
    else:
        result["plan"] = "MISSING"
    return result


def research(args):
    evidence = {}
    if args.inventory:
        base, cases = inventory(args.inventory)
        evidence["inventory"] = base
    for key, reader in (("manifest", manifest), ("language", language), ("upstream", upstream),
                        ("wasm", wasm), ("library", library_probe)):
        value = getattr(args, key)
        if value:
            evidence[key] = reader(value)
    if args.il:
        evidence["il"] = opcodes(args.il, base)
    if args.audit:
        evidence["audit"] = audit(args.audit, base, cases)
    return evidence


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    for key in SAMPLES:
        parser.add_argument("--" + key, type=Path)
    parser.add_argument("--product", type=Path, help="directory containing product.json")
    parser.add_argument("--zip", type=Path)
    parser.add_argument("--sha256", help="independent digest of the product archive")
    parser.add_argument("--bundle", type=Path, help="review directory as defined by check.py")
    parser.add_argument("--plan-sha256")
    parser.add_argument("--out", type=Path, help="new UTF-8 JSON file")
    args = parser.parse_args(argv)
    is_product = any((args.product, args.zip, args.sha256, args.bundle, args.plan_sha256))
    if is_product and any(getattr(args, k) for k in SAMPLES):
        parser.error("separate research observations from the candidate review")
    if is_product and (not all((args.product, args.zip, args.sha256))
                       or bool(args.bundle) != bool(args.plan_sha256)):
        parser.error("provide --product --zip --sha256 and optionally both plan arguments")
    if (args.audit or args.il) and not args.inventory:
        parser.error("the IL and audit reports require --inventory")
    result = dict(schema=1, release=False, mode="candidate" if is_product else "research",
                  tests={f"TEST-{number:03}": "UNVERIFIED" for number in range(49, 55)})
    if is_product:
        result["candidate"] = candidate(args)
    else:
        samples = result["observations"] = research(args)
        result["missing"] = sorted(set(SAMPLES) - set(samples))
        result["blockers"] = ["research_only", "no_product_decision"]
        if "wasm" in samples:
            result["blockers"].append("wasm_sample_not_framework_acceptance")
    output = json.dumps(result, ensure_ascii=True, sort_keys=True, indent=2, allow_nan=False)
    if args.out:
        with args.out.open("x", encoding="utf-8", newline="\n") as stream:
            stream.write(output + "\n")
    else:
        print(output)
    # The current product review is partial. A structural match is not approval.
    return 3


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ImportError, csv.Error, ValueError, LookupError, TypeError, AttributeError, BadZipFile) as error:
        sys.exit(f"INVALID: {error}")
