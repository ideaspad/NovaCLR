"""Verify the exact failing instruction for two nested, pre-execution rejections.

Python 3.11+, dotnet SDK 10.0.403, Windows x64 Microsoft.NETCore.App 10.0.14.
Run from the repository with a fresh output directory. See README.txt.
"""
import argparse
from collections import defaultdict
import hashlib
from pathlib import Path
import subprocess
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))

import graph_limits
import minmax_cases
from decimal_cases import INPUTS, answers, digest
from external_cases import build
from migration import ROOT, require, run
from scalar_cases import args, framework

HOSTS = ("priority_plain", "bcl_audit_host")
R8 = ROOT / "docs/evidence/bcl-signed/inputs.sha256"
R8_SHA = "d3b4d1ce0aba74eb5a40de49a9e99e2ad2b7797805c13a4af18f2364db8def0c"
R8_GRAPH = (
    "580ed799198feee61ac27c1c6f79f58075c2c2efb0b9f06fcf1c9d4f23188854",
    "a24de262d63c4e8b56f1cfae77e0d49632e0e5d15396a5cd51cf6b6668ac2055",
)
LIMIT = "typed dependency graph limit"


def frozen():
    require(digest(R8) == R8_SHA, "R8 manifest drift")
    records = {key: sha for sha, key in (line.split("  ", 1) for line in R8.read_text("utf8").splitlines())}
    for name in ("minmax_cases.py", "graph_limits.py", "external_cases.py", "decimal_cases.py", "migration.py"):
        require(digest(HERE.parent / name) == records["tests/compat/bcl_audit/" + name], name + " changed")
    return records


def pins(records, directory):
    prefix = "probes/" + directory + "/"
    return {key[len(prefix):]: value for key, value in records.items() if key.startswith(prefix)}


def windows_log(lines):
    return ("\r\n".join(lines) + "\r\n").encode("ascii")


def check_hosts(directory, reference, prefix, previous, current):
    # Build both transcripts independently. Do not strip, replace or skip a diagnostic.
    old, new = windows_log(previous), windows_log(current)
    require(old != new, "no origin delta")
    for host in HOSTS:
        name = prefix + host + ".log"
        require(hashlib.sha256(old).hexdigest() == reference[name], name + " R8 reconstruction failed")
        require((directory / name).read_bytes() == new, name + " wrong result, status, order or origin")


def check_leaf(directory, reference):
    exceptions = {"inputs.sha256", *("no-leaf." + host + ".log" for host in HOSTS)}
    for name, sha in reference.items():
        if name not in exceptions:
            require(digest(directory / name) == sha, name + " differs from R8")
    sites = defaultdict(list)
    for line in (directory / "sites.tsv").read_text("utf8").splitlines()[1:]:
        source, *fields = line.split("\t")
        sites[source].append(fields)

    header = "NovaCLR priority methods=56 rows=280 exceptions=0"
    previous, current = [header], [header]
    for line in (directory / "no-leaf.tsv").read_text("ascii").splitlines():
        owner, name, *values = line.split("\t")
        entry = owner + "::" + name
        outer, = [call for call in sites[entry] if call[4].startswith("Bridge::")]
        inner, = sites[outer[4]]
        require(outer[3] == inner[0] and outer[5] == inner[5] and inner[4].startswith("Leaf::"),
                "inconsistent bridge " + entry)
        for x, value, (sentinel, status) in zip(INPUTS, values, answers(name, list(map(int, values)), "reject"),
                                                strict=True):
            row = f"{entry} input={x} expected={value} actual={sentinel} status={status}"
            previous.extend([row, f"  invoke: 0x{outer[0]} {outer[1]}: assembly: missing identity "
                                  f"[MinMax.dll!Entry.{name}]"])
            current.extend([row, f"  invoke: 0x{inner[0]} {inner[1]}: assembly: missing identity "
                                 f"[Bridge.dll!{outer[4].replace('::', '.')}]"])
    check_hosts(directory, reference, "no-leaf.", previous, current)


def check_graph(directory, reference, caller, library, origin):
    for name in ("oracle.tsv", "cases.tsv", "dispatch.tsv"):
        require(digest(directory / name) == reference[name], name + " graph drift")
    graph_limits.check_trace(directory, caller, library)
    # C# embeds the build location. Only the two verified image IDs vary across runs.
    events = (directory / "managed.tsv").read_bytes()
    for image, expected in zip((caller, library), R8_GRAPH, strict=True):
        actual = digest(image).encode("ascii")
        require(actual in events, "missing image " + image.name)
        events = events.replace(actual, expected.encode("ascii"))
    require(hashlib.sha256(events).hexdigest() == reference["managed.tsv"], "unexpected graph events")

    order, rejected = graph_limits.ORDER, graph_limits.REJECTED
    previous = [f"PASS Entry::{name} 5" for name in order if name not in rejected]
    previous.append("NovaCLR priority methods=12 rows=60 exceptions=0")
    current = previous.copy()
    rows = (directory / "cases.tsv").read_text("ascii").splitlines()
    for line in rows:
        _, name, *values = line.split("\t")
        if name not in rejected:
            continue
        calls = list(graph_limits.sites(name))
        reason = "external call limit" if len(calls) > 1 else LIMIT
        token = list(dict.fromkeys(order)).index(name) + 1
        old = f"  invoke: 0x{0x06000000 + token:08X} {calls[-1][1]}: {reason} [GraphClient.dll!Entry.{name}]"
        new = old
        if name == "Count129":
            new = f"  invoke: 0x{origin[0]} {origin[1]}: {LIMIT} [GraphLibrary.dll!Boundary.Count129]"
        for x, value in zip(INPUTS, values, strict=True):
            sentinel = 2147483647 if int(value) == -2147483648 else -2147483648
            row = f"Entry::{name} input={x} expected={value} actual={sentinel} status=7"
            previous.extend([row, old])
            current.extend([row, new])
    check_hosts(directory, reference, "", previous, current)


def inspect_il(out, minmax, graph_caller):
    reader = build(out / "reader", "Sites", (HERE / "Sites.cs").read_text("utf8"),
                   "<OutputType>Exe</OutputType><LangVersion>14.0</LangVersion></PropertyGroup>")
    caller = minmax / "caller/bin/Release/net10.0/MinMax.dll"
    data = subprocess.check_output(["dotnet", "exec", "--fx-version", "10.0.14", reader,
                                    caller, minmax / "sites.tsv", graph_caller], timeout=60)
    (out / "origin.tsv").write_bytes(data)
    origin = data.decode("ascii").strip().split("\t")
    require(origin == ["06000083", "IL_0379", "06000080", "Leaf127"], "unexpected graph IL " + repr(origin))
    return origin


def verify(hosts, runtime, out):
    records = frozen()
    fx = framework(runtime)
    require(subprocess.check_output(["dotnet", "--version"], text=True, timeout=30).strip() == "10.0.403",
            "dotnet SDK 10.0.403 required")
    images = [hosts / (host + ".exe") for host in HOSTS]
    inputs = {p: digest(p) for p in [*fx, *images, HERE / "Sites.cs", Path(__file__)]}
    out.mkdir(parents=True)
    (out / "inputs.sha256").write_text("".join(f"{sha}  {p}\n" for p, sha in inputs.items()), "utf8")
    minmax, graph = out / "minmax", out / "graph"
    minmax_cases.verify(hosts, runtime, minmax, "removed")
    caller, library = graph_limits.prepare(graph)
    origin = inspect_il(out, minmax, caller)
    check_leaf(minmax, pins(records, "mixed/minmax"))
    print("PASS no-leaf: 56 entries, 10 Bridge methods, 280 exact status-5 diagnostics per host")
    for host, image in zip(HOSTS, images, strict=True):
        trace = [] if host == "priority_plain" else [graph / "dispatch.tsv", graph / "managed.tsv"]
        log = run(image, *args([library, *fx]), caller, graph / "cases.tsv", *trace, status=1)
        (graph / (host + ".log")).write_bytes(log.encode("utf8"))
    check_graph(graph, pins(records, "suite/graph_limits"), caller, library, origin)
    require(all(digest(p) == sha for p, sha in inputs.items()), "inputs changed during execution")
    print("PASS Count129: 5 exact nested origins, 15 unchanged refusals and 40 successes per host")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("hosts", "runtime", "out"):
        parser.add_argument("--" + option, type=Path, required=True)
    options = parser.parse_args()
    verify(options.hosts.resolve(), options.runtime.resolve(), options.out.resolve())
