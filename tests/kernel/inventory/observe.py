"""TEST-054. Compare a public client and same-library private observer, then join real hits."""
import argparse
from collections import Counter, defaultdict
import csv
import hashlib
import io
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys

HERE = Path(__file__).resolve().parent
FX = ("System.Private.CoreLib", "System.Runtime", "System.Collections")
INPUTS = {
    "KernelCases": ("Nova.Tests.KernelCases",
                    "8d3b4d87a0b0453bf96a4be896d2e06485eb28954aee5f1538c9aaebd1c148d3",
                    "234b551d0ce7989fe0faa1bd5f6f8bfd08fb0dd420a480e43eb0e2032e0be201",
                    ("Interior", "Unwind", "Fill")),
    "Transfer": ("Unrelated.Transfer",
                 "21220fae2038d0e7549ee3ad6e1d2bd4a2c42af403f925eeba9c1d400051bab4",
                 "4901dfff1cd99fd37f5d9050227a289c14f3aa02bb2cdf68be302fcddee14262",
                 ("CopyReference", "CopyData", "Grow")),
}
CALL = (0x28, 0x6F, 0x73)
METRICS = ("result", "token", "steps", "icount", "ccount", "filters", "collections", "polls")
NAMES = """Managed ArrayData AddInt32 AddNativeInt AddNativeUInt ReinterpretByRef
AddBytesNativeInt AddBytesNativeUInt SameAddress ByteDistance ContainsReferences
VectorAcceleration ContainsGcPointers BorrowSlot PollGc Collect AllocateClone TypeFromHandle
TypeIsValue ArrayTypeView ArraySameType ArrayIsVector ArrayContainsReferences ArrayComponentSize
ArrayRawView ArrayLength ArrayPayload ArrayMultiDimensionalRank ReadUnaligned WriteUnaligned
MoveBytes MoveReferences AddressAlignment""".split()
R7_EXTRA = "MonitorEnter MonitorExit ObjectGetType TypeInequality ArrayTypeMismatch RunClassConstructor".split()


def check(ok, reason):
    if not ok:
        raise ValueError(reason)


def invoke(directory, name, *cmd, allow=False):
    command = list(map(str, cmd))
    result = subprocess.run(command, cwd=directory, capture_output=True, timeout=180, check=False)
    for suffix, payload in (("stdout", result.stdout), ("stderr", result.stderr)):
        (directory / f"{name}.{suffix}").write_bytes(payload)
    (directory / f"{name}.json").write_text(json.dumps([result.returncode, command]), encoding="utf8")
    check(allow or not result.returncode, f"{name} failed, see {directory}")
    return result.returncode, result.stdout.decode("utf8", "replace"), result.stderr.decode("utf8", "replace")


def resolve(root, work, runtime, inventory, tools, gaps):
    from paths import Graph
    members, summary = gaps.inventory(inventory, [])
    check(len(members) == 54602, "declaration denominator drift")
    tools.verify_runtime(runtime)
    (work / "global.json").write_text(json.dumps(
        {"sdk": {"version": tools.public.SDK, "rollForward": "disable"}}), encoding="utf8")
    scan = work / "physical.jsonl"
    tools.invoke_reader(work / "reader", (root / "tools/compat/bcl_audit/Scan.cs",
                                         root / "tools/compat/surface/Signatures.cs"), runtime, scan)
    graph = Graph(scan)
    index = defaultdict(list)
    for row in gaps.rows(inventory / "members.csv", gaps.MEMBERS):
        key = tuple(row[field] for field in tools.KEY)
        check(tools.case_key(key) == row["case_id"], "member hash mismatch")
        assembly = key[0].split(",")[0]
        # Graph.find requires a unique forwarded owner + kind + name + normalized
        # full signature. Property and event rows expand to their accessor tokens.
        for node in graph.find(assembly, *key[1:]):
            index[node].append(row["case_id"])
    physical = {}
    for row in tools.records(scan):
        if row[0] == "module":
            assembly = row[1]
        elif row[0] in ("field", "method") and assembly in FX:
            physical[assembly, row[4]] = dict(kind=row[0], type=row[1], name=row[2], signature=row[3],
                                               boundary=row[5] if row[0] == "method" else "Field",
                                               bytes=row[8] if row[0] == "method" else 0)
    services = {(r["assembly"], r["token"]): r for r in tools.records(inventory / "services.jsonl")}
    return summary, index, physical, services


def parse_trace(stdout, stderr):
    metrics = dict(zip(METRICS, map(int, stderr.strip().split(",")), strict=True))
    trace = []
    prior = Counter()
    for row in csv.DictReader(io.StringIO(stdout), strict=True):
        e = {k: v if k in ("closed", "target_closed", "backend", "op") else int(v) for k, v in row.items()}
        check(e["step"] == len(trace) + 1 and e["entry"] in (0, 1), "non-contiguous events")
        check(e["backend"] in ("interp", "aot"), "bad backend")
        if e["entry"]:
            prior["icount" if e["backend"] == "interp" else "ccount"] += 1
        check(all(e[key] == prior[key] for key in ("icount", "ccount")), "frame counter mismatch")
        check(0 <= e["service"] < len(NAMES), "unknown service id")
        trace.append(e)
    check(len(trace) == metrics["steps"] and trace, "truncated trace")
    check(trace[0]["image"] == 0 and trace[0]["token"] == metrics["token"] and trace[0]["entry"],
          "wrong root")
    check(all(trace[-1][name] == metrics[name] for name in METRICS[3:]), "wrong final ledger")
    return trace, metrics


def linked(caller, callee):
    return (caller["cil"] in CALL and not caller["service"] and callee["entry"] and
            caller["target_image"] == callee["image"] and caller["target_token"] == callee["token"] and
            caller["symbol"] == callee["id"] and caller["target_closed"] == callee["closed"])


def continued(e, after):
    return after and after["id"] == e["id"] and not after["entry"] and after["pc"] == e["next"]


def observations(trace):
    # A charge is not a call. Require a counter-confirmed callee or a resumed
    # caller at the next PC. A loop backedge to PC zero cannot add an entry.
    for i, e in enumerate(trace):
        prev = trace[i - 1] if i else None
        after = trace[i + 1] if i + 1 < len(trace) else None
        if e["entry"]:
            if not i:
                yield e, e, "root", None
            elif linked(prev, e) and not e["pc"] and not e["il"]:
                yield prev, e, "body", "original_il"
            else:
                yield e, e, "unlinked_entry", None
        if e["service"]:
            service = NAMES[e["service"]]
            valid = (e["op"] == "managed" and e["target_token"] and continued(e, after))
            if service in ("Collect", "PollGc") and valid:
                counter = "collections" if service == "Collect" else "polls"
                valid = after[counter] == e[counter] + 1
            projection = 17 <= e["service"] <= 27 or service == "AddressAlignment"
            source = "optimization" if projection else "vm_service"
            yield e, None, service, source if valid else None
        elif e["cil"] in CALL and e["op"] in ("nop", "const"):
            # Only a complete ldtoken / call / call[virt] chain that executed
            # as nop / nop / const can claim the verified type-query projection.
            start = i - (1 if e["op"] == "nop" else 2)
            seq = trace[start:start + 4] if start >= 0 else []
            valid = (len(seq) == 4 and seq[0]["cil"] == 0xD0 and seq[1]["cil"] == 0x28 and
                     seq[2]["cil"] in (0x28, 0x6F) and
                     [x["op"] for x in seq[:3]] == ["nop", "nop", "const"] and
                     all(continued(x, y) for x, y in zip(seq, seq[1:])))
            yield e, None, "type_query_" + e["op"], "optimization" if valid else None
        elif e["cil"] in CALL and not (after and linked(e, after)):
            yield e, None, "unconfirmed_call", None


def join(run, raw, trace, assemblies, hashes, index, physical, services, library):
    for caller, body, category, source in observations(trace):
        image = body["image"] if body else caller["target_image"]
        token = body["token"] if body else caller["target_token"]
        check(0 <= image < len(assemblies), "invalid image")
        node = assemblies[image], f"{token:08X}"
        site = (f"{hashes[caller['image']]}:{caller['token']:08X}:IL_{caller['il']:04X}"
                f":step{caller['step']}:{category}")
        # Rebuilding a diagnostic executable changes its content hash. Keep
        # the event identity stable for a replay of the same input and route.
        route = (body or caller)["backend"]
        key = hashlib.sha256(json.dumps([library, hashes, run, route, site, node]).encode()).hexdigest()
        item = dict(run=run, event_id=key, raw=raw, call_site=site, category=category,
                    backend=route, source=source, image=hashes[image],
                    assembly=node[0], token=node[1], step=(body or caller)["step"],
                    closed=body["closed"] if body else caller["target_closed"], case_id=None)
        if not image:
            item["state"] = "application" if token else "unclassified"
        else:
            desc = physical.get(node)
            check(desc is not None, f"unresolved physical definition {node}")
            item.update(desc)
            if source == "original_il":
                check(desc["boundary"] == "IL" and desc["bytes"] > 0, "not an IL body")
            if node in services:
                service = services[node]
                check(all(desc[k] == service[k] for k in ("name", "signature", "type")), "service mismatch")
                item["service_boundary"] = {k: service[k] for k in ("internalCall", "code", "library", "entry")}
            keys = index.get(node, [])
            if not source:
                item["state"] = "unclassified"
            elif len(keys) != 1:
                item["state"] = "ambiguous" if keys else "outside_declarations"
            else:
                item.update(case_id=keys[0], state="REVIEW_REQUIRED")
        yield item


def compile_clients(args, work, app, owner, tools):
    lib = args.install / "lib/novaclr.lib"
    plain = args.root / "tests/kernel/novel/novel.c"
    cpp = ["cl.exe", "/nologo", "/std:c++17", "/EHsc", "/W4", "/WX", "/utf-8", args.crt]
    objects, defines, binaries = [], [], {}
    if args.mixed:
        tool = args.install / "bin/ncr_aot.exe"
        command = (tool, "linked.cpp", "1", "managed", args.mixed, owner, args.method, "i32(i32)",
                   app, "--framework", *(work / (x + ".dll") for x in FX))
        invoke(work, "generate", *command)
        invoke(work, "package", *cpp, "/c", "/I" + str(args.install / "share/novaclr"), "linked.cpp")
        objects.append("linked.obj")
        defines.append("/DNCR_TEST_STATIC")
        # The public consumer differs only in version negotiation and selection
        # of the static package. Preserve the exact staged source for review.
        code = plain.read_text(encoding="utf8")
        for before, after in (("sizeof(NCR_ApiR3)", "sizeof(NCR_ApiR6)"),
                              ("api->base.seal(context)", "((const NCR_ApiR6 *)base)->seal_static(context, 1)")):
            check(before in code, "consumer template changed")
            code = code.replace(before, after)
        plain = work / "mixed.c"
        plain.write_text(code, encoding="utf8")
        for file in (tool, work / "linked.cpp", work / "linked.obj", plain):
            binaries[file.name] = tools.digest(file)
    invoke(work, "observer", *cpp, *defines, "/I" + str(args.source_root / "src"),
           HERE / "observe.cpp", *objects, "/Fe:observe.exe", "/link", lib, "bcrypt.lib")
    invoke(work, "compile", "cl.exe", "/nologo", "/W4", "/WX", "/TC", "/std:c11", args.crt,
           "/utf-8", "/I" + str(args.install / "include"), f'/DNOVA_FIXTURE_DLL="{app.name}"',
           f'/DNOVA_FIXTURE_TYPE="{owner}"', plain, "/Fe:plain.exe", "/link", *objects, lib, "bcrypt.lib")
    return binaries | {"plain": tools.digest(work / "plain.exe"), "observer": tools.digest(work / "observe.exe")}


def exercise(args, name, path, index, physical, services, summary, tools, gaps):
    owner, app_hash, oracle_hash, methods = INPUTS[name]
    work = args.out / name
    work.mkdir()
    oracle = work / "microsoft"
    oracle.mkdir()
    app = work / (name + ".dll")
    for file, expected in ((app.name, app_hash), ("Reference.dll", oracle_hash)):
        shutil.copyfile(path / file, oracle / file)
        check(tools.digest(oracle / file) == expected, f"unrecognized input {file}")
    shutil.copyfile(oracle / app.name, app)
    tools.write(oracle / "Reference.runtimeconfig.json", {"runtimeOptions": {
        "tfm": "net10.0", "rollForward": "Disable",
        "framework": {"name": "Microsoft.NETCore.App", "version": "10.0.14"}}})
    _, expected, _ = invoke(oracle, "reference", args.runtime.parents[2] / "dotnet.exe", "Reference.dll")
    cases = [row for row in csv.DictReader(io.StringIO(expected)) if row["method"] in methods]
    check(len(cases) == (4 if name == "KernelCases" else 6) and {r["method"] for r in cases} == set(methods),
          "incomplete reference")
    if args.mixed:
        cases = [row for row in cases if row["method"] == args.method]
        check(cases, "mixed selection empty")
    hashes = [app_hash]
    for assembly in FX:
        file = assembly + ".dll"
        shutil.copyfile(args.runtime / file, work / file)
        hashes.append(tools.digest(work / file))
    lib = args.install / "lib/novaclr.lib"
    identity = dict(runner="NovaCLR", target="win-x64", library=tools.digest(lib),
                    header=tools.digest(args.install / "include/novaclr/api.h"), application=app_hash,
                    corpus=summary["implementation_sha256"])
    binaries = compile_clients(args, work, app, owner, tools)
    (work / "blobs").mkdir()
    outcomes, hits, events = [], [], []
    for case in cases:
        method, value, want = (case[k] for k in ("method", "input", "result"))
        run = f"{name}.{method}.{value}"
        plain = invoke(work, run + ".plain", work / "plain.exe", method, value, allow=True)
        audit = invoke(work, run + ".audit", work / "observe.exe", app, work, owner, method, value, allow=True)
        outcome = dict(run=run, reference=int(want), public_exit=plain[0], trace_exit=audit[0])
        outcomes.append(outcome)
        if plain[0] or audit[0]:
            outcome.update(status="REJECTED", reason=audit[2].strip(), plain=plain[2].strip())
            check(plain[0] and audit[0] == 3 and audit[2].startswith("rejected,"), "inconsistent rejection")
            _, _, _, token, offset, steps, reason = audit[2].strip().split(",", 6)
            check(f"token={int(token):08x} il={int(offset):08x}" in plain[2] and
                  f"steps={steps}" in plain[2] and reason in plain[2], "different rejection site")
            continue
        trace, metrics = parse_trace(audit[1], audit[2])
        for event in trace:
            root = event["id"] == trace[0]["id"]
            compiled = args.mixed == "all" or args.mixed == ("root" if root else "callees")
            check(event["backend"] == ("aot" if compiled else "interp"), "unexpected backend or fallback")
        outcome.update(metrics)
        check(plain[1].splitlines() == ["method,input,result", f"{method},{value},{want}"]
              and metrics["result"] == int(want), "public/observer/reference divergence")
        outcome.update(status="MATCH")
        payload = json.dumps(dict(identity=identity, binaries=binaries, run=run, outcome=outcome,
                                  images=hashes, trace=trace), sort_keys=True, separators=(",", ":")).encode()
        raw = hashlib.sha256(payload).hexdigest()
        (work / "blobs" / raw).write_bytes(payload)
        for hit in join(run, raw, trace, (name, *FX), hashes, index, physical, services, identity["library"]):
            hits.append(hit)
            if hit["case_id"]:
                row = identity | hit
                events.append(tuple(row[k] for k in gaps.EVENTS))
    check(len({h["event_id"] for h in hits}) == len(hits), "duplicate dynamic event")
    tools.write(work / "runs.json", outcomes)
    tools.write(work / "hits.json", hits)
    tools.write_csv(work / "events.csv", gaps.EVENTS, events)
    result = invoke(work, "gaps", sys.executable, "-B", gaps.__file__, "--inventory", args.inventory,
                    "--events", work / "events.csv", "--application", app, "--install", args.install,
                    "--out", work / "gaps", allow=True)
    check(result[0] == 3, "expected open declaration gate")
    return outcomes, hits


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for field in ("root", "source-root", "install", "runtime", "inventory", "kernel", "transfer", "out"):
        parser.add_argument("--" + field, required=True, type=lambda p: Path(p).resolve())
    parser.add_argument("--config", choices=("Debug", "Release"), default="Release")
    parser.add_argument("--mixed", choices=("root", "callees", "all"))
    parser.add_argument("--method", choices=INPUTS["KernelCases"][3], default="Interior")
    args = parser.parse_args()
    args.crt = "/MDd" if args.config == "Debug" else "/MD"
    sys.path.insert(0, str(args.root / "tests/kernel/inventory"))
    import collect as tools
    import gaps
    args.out.mkdir()
    summary, index, physical, services = resolve(args.root, args.out, args.runtime, args.inventory, tools, gaps)
    src = args.source_root / "src"
    check((args.source_root / "include/novaclr/api.h").read_bytes() ==
          (args.install / "include/novaclr/api.h").read_bytes(), "wrong headers")
    header = (src / "bcl/net10/service_catalog.h").read_text(encoding="utf8")
    body = re.search(r"enum class Service[^{}]+\{([^{}]+)\}", header).group(1)
    catalog = re.sub(r"//[^\n]*", "", body).replace(",", " ").split()
    check(catalog in (NAMES, NAMES + R7_EXTRA), "service enum drift")
    all_hits, all_runs = [], []
    for name, path in (("KernelCases", args.kernel), ("Transfer", args.transfer)):
        if args.mixed and name != "KernelCases":
            continue
        outcomes, hits = exercise(args, name, path, index, physical, services, summary, tools, gaps)
        all_hits.extend(hits)
        all_runs.extend(outcomes)
    by_key = defaultdict(set)
    for hit in all_hits:
        if hit["case_id"]:
            by_key[hit["case_id"]].add(hit["backend"] + "/" + hit["source"])
    rows = []
    for row in gaps.rows(args.inventory / "members.csv", gaps.MEMBERS):
        key = row["case_id"]
        sources = sorted(by_key.get(key, ()))
        rows.append((key, "REVIEW_REQUIRED" if sources else "NOT_RUN", "|".join(sources)))
    tools.write_csv(args.out / "declarations.csv", ("case_id", "state", "sources"), rows)
    result = dict(inventory=gaps.PIN, declarations=len(rows), review=len(by_key), not_run=len(rows)-len(by_key),
                  states=Counter(h["state"] for h in all_hits), runs=Counter(r["status"] for r in all_runs),
                  observed=Counter(h["category"] for h in all_hits), mapped=Counter(h["source"] for h in all_hits
                                                                                   if h["case_id"]),
                  source_files={p.name: tools.digest(p) for p in (HERE / "observe.cpp", Path(__file__),
                                src / "bcl/net10/service_catalog.h", src / "runtime/call_driver.h",
                                src / "interp/slot_machine.h", args.out / "physical.jsonl")})
    tools.write(args.out / "summary.json", result)
    print(json.dumps(result, sort_keys=True))
    return 3  # Always an incomplete audit. This observer never authorizes release.


if __name__ == "__main__":
    sys.exit(main())
