"""Original .NET 10 String comparison and char-search IL with both x64 hosts.

python -B tests/compat/bcl_audit/string_order_cases.py --hosts DIR --out NEW [--before OLD]
Build the isolated C# 14 caller with the pinned reference pack. The oracle supplies
answers and physical call sites. Hosts receive only the request DLL and answers.
"""
from collections import Counter
from pathlib import Path
import argparse
import json
import shutil
import subprocess

from decimal_cases import CORE, INPUTS, answers, digest, invoke
from migration import require
from scalar_leaf import RUNTIME, rows
from span_order_cases import SERVICES
from sum_il import PATCH, SDK, check_files

TARGETS = {
    "Same": "06000989", "Different": "0600098A", "Static": "06000987", "Instance": "06000985",
    "Repeated": "06000985", "Tail": "06000987", "Head": "06000987", "DifferentSize": "0600098A",
    "Contains": "06000A5E", "First": "06000A60", "Last": "06000A6E", "LongFirst": "06000A60",
    "LongLast": "06000A6E", "Empty": "06000A5E", "Missing": "06000A60",
}


def prepare(dotnet, source, out):
    compiler = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / PATCH / "ref/net10.0"
    cfg = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                              "framework": {"name": "Microsoft.NETCore.App", "version": PATCH}}}
    (out / "StringOrder.runtimeconfig.json").write_text(json.dumps(cfg), encoding="ascii")
    shutil.copyfile(source, out / "StringOrder.cs")
    subprocess.run([dotnet, compiler, "-nologo", "-nostdlib+", "-langversion:14", "-noconfig", "-optimize+",
                    "-warnaserror+", "-deterministic+", "-out:StringOrder.dll",
                    *["-r:" + str(p) for p in sorted(refs.glob("*.dll"))], "StringOrder.cs"],
                   cwd=out, check=True, timeout=120)
    with (out / "oracle.tsv").open("xb") as output:
        subprocess.run([dotnet, "StringOrder.dll"], cwd=out, stdout=output, check=True, timeout=60)
    tests = rows(out / "oracle.tsv")
    calls = rows(out / "sites.tsv")
    require([r[1] for r in tests] == list(TARGETS) and all(r[0] == "Entry" and len(r) == 7 for r in tests),
            "incomplete String oracle")
    require([r[0] for r in calls] == list(TARGETS) and
            all(len(r) == 7 and r[4].startswith("0A") and TARGETS[r[0]] == r[5] for r in calls),
            "unexpected String MemberRef")
    return out / "StringOrder.dll", {r[1]: [int(x) for x in r[2:]] for r in tests}, {r[0]: r[1:] for r in calls}


# Existing standalone services. These must disappear at the selected sites
# once the reference and its matching implementation are both registered.
LEGACY = {
    "06000989": "1000F", "0600098A": "10010", "06000987": "10014", "06000985": "1001C",
    "06000A5E": "10020", "06000A60": "10015", "06000A6E": "1002D",
}


def verify(dll, sites, trace, managed, original):
    caller = digest(dll)
    expected = Counter()
    for name, (body, il, op, raw, target, owner) in sites.items():
        entry = "Entry::" + name
        calls = [[entry, il, op, raw, entry, body]]
        if name != "Missing":
            if original:
                calls.append([owner, il, "20000", target, entry, body])
                expected[name] = len(INPUTS)
            else:
                calls.append([entry, il, LEGACY[target], "00000000", entry, body])
        physical = [r for r in trace if (r[1], r[4], r[5]) == (il, entry, body)]
        require(physical == calls * len(INPUTS), "incorrect String dispatch " + name)

    roots, children, services = Counter(), Counter(), Counter()
    stack = []
    for row in rows(managed):
        entry, image, body, il, raw, destination, target, owner, event = row
        name = entry.removeprefix("Entry::")
        frame = row[:-1]
        if not stack:
            method, position, _, member, token, called = sites[name]
            # A supporting call (e.g. construction or concatenation) is a distinct site.
            if (image, body, il) != (caller, method, position):
                continue
            require(event == "enter" and (raw, target, owner) == (member, token, called), row)
            roots[name] += 1
        elif event == "return":
            require(stack.pop() == frame, row)
            continue
        else:
            require((entry, image, body) == (stack[-1][0], CORE, stack[-1][6]), row)
            if event == "service":
                require(destination == CORE and target in SERVICES and owner == "System.Runtime." + SERVICES[target], row)
                services[target] += 1
                continue
            children[target] += 1
        require(destination == CORE and event == "enter", row)
        stack.append(frame)
    require(not stack and roots == expected, "unbalanced or missing String method bodies")
    if original:
        # SequenceEqual and the UInt8 view must run inside EqualsHelper. Each
        # char path descends to the non-vectorized CoreLib search bodies.
        comparisons = children["0600096D"]
        require(comparisons and children["06001E9E"] == comparisons and
                children["060009C0"] == 2 * comparisons, "missing String comparison bodies")
        for token in ("06001ED2", "06001ED3", "06001ED4", "06001ED6", "06001ED9", "06001EE9", "06001EEB"):
            require(children[token] == 2 * len(INPUTS), "missing String search body " + token)
        require(children["06001609"] and services["06008379"], "missing scalar comparison or unaligned load")
    return sum(roots.values()), sum(children.values()), sum(services.values())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--before", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("StringOrder.cs.in"))
    options = parser.parse_args()
    dotnet = Path(shutil.which("dotnet")).resolve(strict=True)
    runtime = dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH
    check_files(runtime, RUNTIME)
    images = [runtime / "System.Runtime.dll", runtime / "System.Private.CoreLib.dll"]
    out = options.out.resolve()
    out.mkdir(parents=True)
    dll, tests, sites = prepare(dotnet, options.source, out)

    def check(hosts, label, loaded, route):
        observed, trace, managed = invoke(hosts.resolve(), out, label, loaded, dll, tests)
        for name, values in tests.items():
            expected = answers(name, values, "reject" if route == "reject" else "managed")
            require([observed[name, x] for x in INPUTS] == expected, label + " " + name)
        if route == "reject":
            require(not trace and not rows(managed), "partial registration executed String IL")
            print(label, len(observed), "rows rejected before dispatch")
        else:
            roots, nested, services = verify(dll, sites, trace, managed, route == "managed")
            print(label, len(observed), "rows,", roots, "String entries,", nested, "nested entries,", services, "services")

    if options.before:
        check(options.before, "before", images, "legacy")
    check(options.hosts, "registered", images, "managed")
    check(options.hosts, "facade", images[:1], "reject")
    check(options.hosts, "standalone", [], "legacy")


if __name__ == "__main__":
    main()
