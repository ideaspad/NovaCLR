"""C# 14 / CoreLib 10.0.14 String.Contains(string) and CompareOrdinal(string,string).

python -B tests/compat/bcl_audit/string_search_cases.py --hosts DIR --out NEW [--before OLD]
Run fresh reference methods and check physical MemberRefs and matched IL transitions.
Link string_search_recovery.c with the same library. --before checks the original native
control and --preferred the IL-first hosts before the two old bindings were removed.
"""
import argparse
from collections import Counter
import json
from pathlib import Path
import shutil
import subprocess

from decimal_cases import CORE, INPUTS, answers, digest, invoke
from migration import require
from scalar_leaf import RUNTIME, rows
from span_order_cases import SERVICES
from string_char_edges import patch
from sum_il import PATCH, SDK, check_files

CONTAINS = ("Match", "Single", "Empty", "Miss", "Longer", "Same", "Absent", "Suffix", "Prefix", "Long",
            "NullValue", "NullThis")
ORDINAL = ("Nulls", "Reverse", "Same", "First", "Second", "End", "Equal", "Pad", "Nul", "Shorter", "Longer",
           "LaneA", "LaneB", "LaneC")
CASES = {
    "StringContains": (CONTAINS, "06000A5C", "System.String::Contains", "6F", "1001F"),
    "StringOrdinal": (ORDINAL, "0600097B", "System.String::CompareOrdinal", "28", "1002A"),
}


def prepare(dotnet, name, folder, cases):
    names, token, *_ = CASES[name]
    source = cases / (name + ".cs") if cases else Path(__file__).with_name(name + ".cs.in")
    folder.mkdir()
    compiler = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / PATCH / "ref/net10.0"
    cfg = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                              "framework": {"name": "Microsoft.NETCore.App", "version": PATCH}}}
    (folder / (name + ".runtimeconfig.json")).write_text(json.dumps(cfg), encoding="ascii")
    shutil.copyfile(source, folder / (name + ".cs"))
    subprocess.run([dotnet, compiler, "-nologo", "-nostdlib+", "-langversion:14", "-noconfig", "-optimize+",
                    "-warnaserror+", "-deterministic+", "-out:" + name + ".dll",
                    *["-r:" + str(p) for p in sorted(refs.glob("*.dll"))], name + ".cs"],
                   cwd=folder, check=True, timeout=150)
    dll = folder / (name + ".dll")
    with (folder / "oracle.tsv").open("xb") as output:
        subprocess.run([dotnet, dll], cwd=folder, stdout=output, check=True, timeout=90)
    tests = rows(folder / "oracle.tsv")
    calls = rows(folder / "sites.tsv")
    require(tuple(r[1] for r in tests) == names and all(r[0] == "Entry" and len(r) == 7 for r in tests),
            name + " incomplete oracle")
    require(tuple(r[0] for r in calls) == names and
            all(len(r) == 5 and r[3].startswith("0A") and r[4] == token for r in calls), name + " call sites")
    return dll, {r[1]: [int(x) for x in r[2:]] for r in tests}, {r[0]: r[1:4] for r in calls}


def verify(dll, sites, trace, managed, original):
    names, token, owner, op, old = CASES[dll.stem]
    app = digest(dll)
    wanted, roots, bodies, finishes = Counter(), Counter(), Counter(), Counter()
    for name in names:
        method, position, member = sites[name]
        entry = "Entry::" + name
        calls = [[entry, position, op, member, entry, method]]
        if name != "NullThis":
            if original:
                code = "20001" if name == "NullValue" else "20000"
                calls.append([owner, position, code, token, entry, method])
                wanted[name] = len(INPUTS)
            else:
                calls.append([entry, position, old, "00000000", entry, method])
        physical = [r for r in trace if (r[1], r[4], r[5]) == (position, entry, method)]
        require(physical == calls * len(INPUTS), "changed dispatch " + name)

    stack = []
    for row in rows(managed):
        entry, image, caller, il, raw, target_image, target, member, event = row
        frame = row[:-1]
        name = entry.removeprefix("Entry::")
        method, position, ref = sites[name]
        if not stack:
            # Construction, Concat and the caught exception's ParamName.Length
            # belong to different callers or IL positions.
            if (image, caller, il) != (app, method, position):
                continue
            require((raw, target, member, event) == (ref, token, owner, "enter"), row)
            roots[name] += 1
        elif event in ("return", "unwind"):
            require(stack.pop() == frame, row)
            require((event == "unwind") == (name == "NullValue" and target in (token, "06002473")), row)
            finishes[target, event] += 1
            continue
        else:
            require((entry, image, caller) == (stack[-1][0], CORE, stack[-1][6]) and target_image == CORE, row)
            if event == "service":
                if target == "06000C95":
                    require(name == "NullValue" and caller == "06002473" and raw == target and
                            member == "System.ArgumentNullException::.ctor", row)
                else:
                    require(target in SERVICES and member == "System.Runtime." + SERVICES[target], row)
                finishes[target, event] += 1
                continue
            if event == "throw":
                require((name, caller, il, raw, target) == ("NullValue", "06002473", "IL_000B", "00000000", caller),
                        row)
                finishes[target, event] += 1
                continue
            bodies[target] += 1
        require(target_image == CORE and event == "enter", row)
        stack.append(frame)
    require(not stack and roots == wanted, "unbalanced or missing original IL calls")
    if original and names == CONTAINS:
        count = len(INPUTS)
        require(bodies["06008131"] == bodies["06001EAE"] == (len(names) - 2) * count, "missing substring IL")
        for child in ("06001ED4", "06001ED5", "06001ED9", "06001609", "06001E9E"):
            require(bodies[child], "missing scalar search helper " + child)
        require(bodies["06002473"] == bodies["060024BD"] == finishes["06000C95", "service"] ==
                finishes["06002473", "throw"] == finishes[token, "unwind"] == count, "bad null throw path")
    if original and names == ORDINAL:
        require(bodies["06000970"] == bodies["06000675"] > 0, "missing CompareOrdinalHelper / Math.Min")
    return sum(roots.values()), sum(bodies.values())


def check_rejection(folder, label, dll, tests, sites, actual, trace, managed):
    for entry, values in tests.items():
        require([actual[entry, x] for x in INPUTS] == answers(entry, values, "reject"), label + " " + entry)
    require(not trace and not rows(managed), dll.stem + " failed to reject before dispatch")
    expected = []
    for entry, (method, position, _) in sites.items():
        # At a tied IL offset the host retains its scalar verification
        # diagnostic. Other entries progressed further in typed planning.
        tied = dll.stem == "StringContains" and entry in ("Match", "Single", "Same")
        reason = "unsupported IL opcode" if tied else {
            "facade": "assembly: missing identity", "wrong": "invalid String comparison definition",
            "core": "unbound string signature", "absent": "unbound string signature",
        }[label]
        diagnostic = f"  invoke: 0x{method} {position}: {reason} [{dll.name}!Entry.{entry}]"
        expected.extend([diagnostic] * len(INPUTS))
    logs = (folder / (label + ".priority_plain.log")).read_text(encoding="utf8").splitlines()
    require([line for line in logs if line.startswith("  invoke:")] == expected,
            dll.stem + " rejected at a different declaration")


def check_recovery(folder, executable, images, dll, tests, sites):
    entry = "Suffix" if dll.stem == "StringContains" else "Nul"
    method, position, _ = sites[entry]
    expected = list(map(str, tests[entry]))
    if dll.stem == "StringContains":
        expected = ["".join(expected)]
    result = subprocess.run([executable, dll, *images, dll.name, entry, method, position, *expected],
                            capture_output=True, timeout=180)
    (folder / "recovery.log").write_bytes(result.stdout + result.stderr)
    require(result.returncode == 0 and not result.stderr and
            result.stdout.splitlines()[-1:] == [b"PASS accepted=12 rejected=36 stale=1"], dll.stem + " recovery")
    print(dll.stem, "same handles recovered in both orders, duplicate and stale handles rejected", flush=True)


def run(dotnet, options, name, folder, images):
    dll, tests, sites = prepare(dotnet, name, folder, options.cases)
    # Keep valid metadata and all public signatures intact, but alter one
    # constant in the selected implementation. Never execute this with CLR.
    edits = {
        "StringContains": ("032D061D28732400060328318100062C17", 3, 0x1C),
        "StringOrdinal": ("02033302162A022D02152A032D02172A027B83030004", 9, 0x16),
    }
    wrong = patch(folder, "changed", images[1], *edits[name])
    modes = [("registered", options.hosts, images), ("reverse", options.hosts, images[::-1]),
             ("absent", options.hosts, []), ("facade", options.hosts, images[:1]),
             ("core", options.hosts, images[1:]), ("wrong", options.hosts, [images[0], wrong])]
    if options.before:
        modes.append(("before", options.before, images))
    if options.preferred:
        modes.append(("preferred", options.preferred, images))
    for label, hosts, deps in modes:
        actual, trace, managed = invoke(hosts.resolve(), folder, label, deps, dll, tests)
        if label in ("absent", "facade", "core", "wrong"):
            check_rejection(folder, label, dll, tests, sites, actual, trace, managed)
            print(name, label, len(actual), "rows rejected before dispatch", flush=True)
            continue
        roots, children = verify(dll, sites, trace, managed, label != "before")
        differences = {(entry, x): actual[entry, x] for entry, values in tests.items()
                       for x, expected in zip(INPUTS, values) if actual[entry, x] != (expected, 0)}
        if label == "before":
            legacy = ({("NullValue", x): (0, 0) for x in INPUTS} if name == "StringContains" else
                      {("Nul", INPUTS[-2]): (-2, 0), ("Nul", INPUTS[-1]): (-3, 0)})
            require(differences == legacy, name + " unexpected legacy result")
        else:
            require(not differences, str(differences))
            for ext in ("results.tsv", "managed.tsv", "dispatch.tsv"):
                require((folder / (label + "." + ext)).read_bytes() == (folder / ("registered." + ext)).read_bytes(),
                        name + " " + label + " changed " + ext)
        print(name, label, len(actual), "rows,", roots, "IL roots,", children, "IL children,",
              len(differences), "differences", flush=True)
    check_recovery(folder, options.recovery or options.hosts / "string_search_recovery.exe", images, dll, tests, sites)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--before", type=Path)
    parser.add_argument("--preferred", type=Path)
    parser.add_argument("--recovery", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--cases", type=Path)
    options = parser.parse_args()
    dotnet = Path(shutil.which("dotnet")).resolve(strict=True)
    runtime = dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH
    check_files(runtime, RUNTIME)
    images = [runtime / "System.Runtime.dll", runtime / "System.Private.CoreLib.dll"]
    out = options.out.resolve()
    out.mkdir(parents=True)
    for name in CASES:
        run(dotnet, options, name, out / name, images)


if __name__ == "__main__":
    main()
