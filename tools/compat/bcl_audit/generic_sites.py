"""Recover generic operands at traced Priority IL sites for a reviewed migration.csv.

Run with --scan scan.jsonl --shapes instances.jsonl --migration migration.csv
--caller Priority.dll --out NEW.json. Keep trace.tsv alongside Priority.dll.
The metadata readers require SDK 10.0.403 and .NET 10.0.14. This offline join
does not establish dispatch, constraint validation or original IL execution.
"""
import argparse
from collections import defaultdict
import json
from pathlib import Path
import subprocess
import sys
import tempfile

from frozen import reviewed_snapshot
from instances import GENERIC, Instances, PARAMETER, arguments, close
from paths import digest, require
from report import ARCHIVE, baseline, priority, rows


PRIORITY = "2a49cff32c72e6f42a571a9b1208ae3419b479232165d565320250e4b53b5ead"
OPS = {"28": "call", "6F": "callvirt", "73": "newobj"}


def local_calls(work, trace):
    # The external-site index deliberately discards local MethodSpec arguments.
    # Reuse Scan.cs to recover them from the very same temporary Priority.dll.
    project = priority.HERE.parent / "bcl_audit/Scan.csproj"
    priority.invoke(work, "build", project, "--artifacts-path", work / "scan", "-m:1",
                    "-c", "Release", "-p:NuGetAudit=false", "--configfile", "NuGet.Config")
    output = work / "local.jsonl"
    priority.invoke(work, "exec", "--fx-version", priority.PACK_VERSION,
                    work / "scan/bin/Scan/release/Scan.dll", work / "priority", output)
    with output.open(encoding="utf-8") as stream:
        return local_contexts(map(json.loads, stream), trace)


def local_contexts(raw, trace):
    sites = {}
    for row in raw:
        if row[0] == "method":
            caller = row[4]
        elif row[0] == "edge" and len(row) == 6 and row[2] == "call" and row[3].startswith("2B"):
            _, pos, _, token, spec, target = row
            site = caller, f"IL_{pos:04X}", token
            require(site not in sites and target.startswith("06"), "invalid local MethodSpec")
            sites[site] = target, spec
    contexts = defaultdict(list)
    for row in trace:
        site = row["method"], row["site"], row["token"]
        if site not in sites or row["opcode"] != "28":
            continue
        target, spec = sites[site]
        contexts[target, row["entry"]].append((*site, spec))
    return contexts


def read_sites(caller):
    summary = baseline.read_json(ARCHIVE / "priority-summary.json", PRIORITY)
    require(caller.name == "Priority.dll" and digest(caller) == summary["dll_sha256"], "wrong caller")
    sites = ARCHIVE / "priority-sites.csv"
    require(digest(sites) == summary["sites_sha256"], "wrong priority sites")
    path = caller.with_name("trace.tsv")
    require(digest(path) == summary["trace_sha256"], "wrong priority trace")
    trace = priority.read_trace(path)
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp) / "reader"
        calls = priority.inspect(caller, work)
        selected, stamps = priority.join(calls, trace, set(summary["entries"]))
        require(stamps == sorted([r[k] for k in (*priority.TRACE, "binding")] for r in rows(sites)),
                "external site or signature drift")
        contexts = local_calls(work, trace)
    entries = defaultdict(set)
    for _, offset, _, _, entry, method, _ in stamps:
        entries[method, offset].add(entry)
    return summary, selected, entries, contexts


def decode(audit, key, call):
    """Resolve a reference definition and retain both generic scopes separately."""
    scope = call["identity"].split(",")[0]
    owner = f"[{scope}]{call['type']}"
    text = call["instantiation"]
    start = text.find("method<")
    parent = text if start < 0 else text[:start].rstrip()
    spec = "" if start < 0 else text[start:]
    require(start <= 0 or text[start - 1] == " ", "invalid instance separator")
    if parent:
        match = GENERIC.fullmatch(parent)
        require(match and match[1] == owner, "wrong generic owner")
    require(not spec or (spec.endswith(">") and len(spec) > 8), "invalid MethodSpec")
    require(call["token"][:2] == ("2B" if spec else "0A"), "wrong method token kind")
    op = OPS[call["op"]]
    status, node = audit.resolve(("Priority", call["method"]), op, spec[7:-1],
                                 [parent or owner, call["name"], call["signature"]])
    require(node and node[:2] == key, f"wrong definition or arity: {key} {status}")
    _, _, types, methods = node
    closed = not any(PARAMETER.search(arg) for arg in types + methods)
    return dict(caller=call["caller"], method=call["method"], offset=call["site"],
                operand=call["token"], opcode=op, instantiation=text, type_arguments=types,
                method_arguments=methods, closed=closed, resolution=status)


def project(audit, site, contexts):
    # The trace is a set of visited sites, not a sequence of frames. Only
    # report potential one-hop substitutions from the same traced entry.
    for entry in site["entries"]:
        for method, offset, token, spec in contexts.get((site["method"], entry), ()):
            args = arguments(audit.graph.normalize(spec))
            if not args or any(PARAMETER.search(arg) for arg in args):
                continue
            types = close(site["type_arguments"], (), args)
            methods = close(site["method_arguments"], (), args)
            if types is not None and methods is not None:
                yield dict(entry=entry, caller_method=method, offset=offset, operand=token,
                           caller_arguments=args, type_arguments=types, method_arguments=methods)


def collect(audit, candidates, calls, entries, contexts):
    by_signature = defaultdict(list)
    for call in calls:
        if call["op"] in OPS:
            by_signature[call["identity"], call["type"], call["name"], call["signature"]].append(call)
    results = []
    direct, closed, potential = set(), set(), set()
    for row in candidates:
        key = row["module"], row["tokens"]
        nt, nm, interface, virtual = audit.shapes[key]
        if not (nt or nm):
            continue
        identity = tuple(row[k] for k in ("assembly_identity", "type", "name", "signature"))
        require(row["candidate"] == "review_managed_body" and row["static"] == "IL" and
                "NATIVE" in row["observed"].split("+"), "not a managed migration candidate")
        sites = []
        witnessed = False
        for call in by_signature[identity]:
            site = decode(audit, key, call)
            roots = entries[call["method"], call["site"]]
            require(roots, "no traced entry")
            caller, offset, _, binding = priority.site(call)
            site["entries"] = sorted(roots)
            site["witness"] = any(f"{entry} -> {caller}@{offset}/{binding}" == row["witness"]
                                  for entry in roots)
            witnessed |= site["witness"]
            if site["closed"]:
                instance = (*key, site["type_arguments"], site["method_arguments"])
                closed.add(instance)
                if site["resolution"] == "direct":
                    direct.add(instance)
            else:
                site["potential_contexts"] = list(project(audit, site, contexts))
                for context in site["potential_contexts"]:
                    potential.add((*key, context["type_arguments"], context["method_arguments"]))
            sites.append(site)
        require(witnessed, f"migration witness missing: {key}")
        results.append(dict(task=row["task"], assembly=identity[0], owner=identity[1], name=identity[2],
                            signature=identity[3], module=key[0], mvid=audit.graph.modules[key[0]],
                            definition=key[1], interface=interface, virtual=virtual, sites=sites))
    require(results, "empty generic candidate set")
    resolved = sum(any(s["closed"] for s in r["sites"]) for r in results)
    projected = sum(any(s["closed"] or s["potential_contexts"] for s in r["sites"]) for r in results)
    expandable = sum(any(s["closed"] and s["resolution"] == "direct" for s in r["sites"]) for r in results)
    counts = dict(generic_declarations=len(results), closed_declarations=resolved,
                  open_only_declarations=len(results) - resolved, direct_closed_declarations=expandable,
                  closed_reference_instances=len(closed), direct_closed_instances=len(direct),
                  additional_potential_declarations=projected - resolved,
                  additional_potential_instances=len(potential - closed),
                  traced_sites=sum(len(r["sites"]) for r in results))
    return counts, results


def run(scan, shapes, migration, caller, out):
    require(not out.exists(), "output already exists")
    require(migration.name == "migration.csv", "expected migration.csv")
    phase, snapshot = reviewed_snapshot(migration)
    require((snapshot["target"], snapshot["patch"]) == ("win-x64", "10.0.14"), "wrong platform")
    summary, calls, entries, contexts = read_sites(caller)
    audit = Instances(scan, shapes)
    counts, declarations = collect(audit, rows(migration), calls, entries, contexts)
    inputs = {name: digest(path) for name, path in (("scan.jsonl", scan), ("instances.jsonl", shapes),
                                                   ("migration.csv", migration))}
    inputs.update({"Priority.dll": summary["dll_sha256"], "priority-sites.csv": summary["sites_sha256"],
                   "trace.tsv": summary["trace_sha256"]})
    result = dict(status="TRACED_REFERENCE_ONLY", batch=phase.name, target=snapshot["target"],
                  patch=snapshot["patch"], inputs=inputs, counts=counts, declarations=declarations)
    with out.open("x", encoding="utf-8", newline="\n") as stream:
        json.dump(result, stream, ensure_ascii=False, indent=2)
        stream.write("\n")
    print(phase.name, result["status"], json.dumps(counts, sort_keys=True))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("scan", "shapes", "migration", "caller", "out"):
        parser.add_argument("--" + option, required=True, type=Path)
    try:
        run(**vars(parser.parse_args()))
    except (OSError, ValueError, KeyError, RuntimeError, subprocess.SubprocessError) as exc:
        sys.exit(f"generic sites rejected: {exc}")
