"""Run independent .NET 10 and NovaCLR integer query traces. See README.txt."""

import argparse
from collections import Counter
import hashlib
import json
import os
from pathlib import Path
import random
import shutil
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
SEED = 40017
TERMINAL_SEED = 4040
SET_SEED = 39040
TERMINALS = ("First", "FirstP", "FirstOrDefault", "FirstOr", "FirstOrP",
             "Single", "SingleP", "SingleOr", "SingleOrP", "Any", "AnyP",
             "All", "Count", "CountP", "Sum")


def cases():
    # source, fault, fault ordinal, consumer limit, passes, closure, stages, data
    fixed = """
        tracked none 1 0 0 -1 W,S,T1 1,2,3
        tracked none 1 0 1 -1 W,S,T1 _
        tracked none 1 0 1 -1 W,S,T1 1,2,3,4,5
        tracked none 1 0 1 -1 T1,W,S 1,2,3
        tracked none 1 0 1 -1 W,T1,P -4,2,3
        tracked none 1 0 1 -1 S,W,W,T2,S 1,2,3,4
        tracked none 1 0 1 -1 W,S,T3,T1 0,2,4
        tracked none 1 0 1 -1 T1,W,T9,S 2,4,6
        tracked none 1 0 1 -1 T2147483647,S 1,2
        tracked none 1 1 1 0 W,S 1,2,3
        tracked append 1 0 3 -1 S,W,T4 0,1,2
        list append 1 0 3 -1 W,S,T4 0,1,2
        tracked open 1 0 1 -1 S,T0 1,2
        tracked open 1 0 1 -1 T-2147483648,W 1,2
        tracked open 1 0 1 -1 W,S,T1 1,2
        tracked next 2 0 1 -1 W,S,T4 2,4,6
        tracked read 2 0 1 -1 W,S,T4 2,4,6
        tracked where 2 0 1 -1 W,S,T4 2,4,6
        tracked select 2 0 1 -1 W,S,T4 1,2,4,6
        tracked yield 2 0 1 -1 W,S,T4 2,4,6
        tracked dispose 1 1 1 -1 W,S,T4 2,4,6
        tracked dispose 1 0 1 -1 W 2,4
        tracked dispose 1 0 1 -1 T1 2,4
        tracked dispose 1 0 1 -1 W,S,T4 2,4
        tracked dispose 1 0 1 -1 S,T1,W 2,4
        tracked dispose 1 0 1 -1 W,T1 1,3
        tracked both 1 0 1 -1 W,S,T4 2,4,6
        tracked next 2 0 1 -1 T1,W 1,2
        tracked select 2 0 1 -1 S,T1 1,2
        tracked mutate 1 0 1 -1 W,S 2,4
        tracked mutate 1 0 1 -1 W,S,T1 2,4
        list mutate 1 0 1 -1 W,S 2,4
        list mutate 1 0 1 -1 T4,S 2,4
        list mutate 1 0 1 -1 S,T4 2,4
        list mutate 1 0 1 -1 S 2,4
        list mutate 1 0 1 -1 W,T4 2,4
        list mutate 1 0 1 -1 T4,W 2,4
        list mutate 1 0 1 -1 T2147483647 2,4
        list mutate 1 0 1 -1 S,A,T4,W 2,4
        list mutate 1 0 1 -1 S,W,T4 2,4
        list mutate 1 0 1 -1 T2,S,W,T8 2,4
        null none 1 0 1 0 W 1
        null none 1 0 1 0 S 1
        null none 1 0 1 0 T0 1
        tracked none 1 0 1 0 T0,NW 1
        tracked none 1 0 1 0 NS 1
    """
    for case in fixed.splitlines():
        if case.strip():
            yield case.strip()
    rng = random.Random(SEED)
    for _ in range(384):
        source = rng.choice(("list", "tracked"))
        fault = rng.choice(("none", "append", "none", "where", "select", "yield"))
        if source == "tracked" and rng.randrange(4) == 0:
            fault = rng.choice(("open", "next", "read", "mutate"))
        stages = [rng.choice(("W", "S", "A", "P", "T0", "T1", "T2", "T7"))
                  for _ in range(rng.randint(1, 7))]
        items = [str(rng.randrange(-16, 16)) for _ in range(rng.randint(0, 12))]
        yield " ".join((source, fault, str(rng.randint(1, 4)), str(rng.randint(0, 4)),
                        str(rng.randint(1, 3)), str(rng.randrange(-4, 4)),
                        ",".join(stages), ",".join(items) or "_"))
    for _ in range(96):
        stages = [rng.choice(("S", "A", "P", "W", "T3", "T8"))
                  for _ in range(rng.randint(1, 6))]
        yield f"list mutate 1 0 1 -1 {','.join(stages)} 2,4,6"
    yield from terminal_cases()
    yield from indexed_cases()
    yield from lookup_cases()
    yield from set_cases()
    yield from array_terminals()
    yield from skip_cases()


def skip_cases():
    for source in ("array", "tracked", "list", "indexed"):
        for stages in ("K-2", "K0", "K1", "K8", "K2147483647", "K1,T2", "T2,K1",
                       "T1,K1", "S,K1", "K1,S", "W,K1", "K1,W", "S,T2,K1"):
            for op in ("foreach", "First", "Any", "Count", "TryCount", "ToArray"):
                yield f"{source} none 1 0 1 -1 {stages} 2,4,6 {op}"
    for fault in ("next", "read", "yield", "select", "append"):
        for stages in ("K1", "K1,T1", "D,K2", "K2,D", "K1,S"):
            yield f"tracked {fault} 1 0 2 -1 {stages} 3,3,4,6"
    for source in ("tracked", "list", "array", "indexed"):
        for stages in ("K1", "K0", "K-1", "K1,K1", "T2,K1", "K1,T2,K1",
                       "K1,W", "K1,S", "S,K1", "W,K1"):
            for fault in ("none", "dispose"):
                for op in ("foreach", "Count", "LongCount", "TryCount", "ToArray", "First",
                           "Last", "Any", "Contains", "ElementAtOrDefault", "Average"):
                    yield f"{source} {fault} 1 0 1 -1 {stages} 2,4,6 {op}"


def array_terminals():
    values = ("_", "0", "-4", "1,2,2", "-4,0,3", "2147483647,2147483647,-1,0",
              "-2147483648,-2147483648,0", "2147483647,-2147483648,1")
    for kind in ("array", "list", "tracked", "indexed"):
        for terminal in ("LongCount", "Average", "TryCount", "ToArray"):
            for data in values:
                yield f"{kind} none 1 0 2 -1 _ {data} {terminal}"
            for stages in ("W", "S", "T0", "T2", "S,T2", "T2,S", "W,S,T2", "D", "I", "E", "U"):
                yield f"{kind} none 1 0 1 -1 {stages} 2,-1,2,4 {terminal} 0 4,6 {kind}"
            for fault in ("next", "read", "index", "dispose"):
                yield f"{kind} {fault} 1 0 1 -1 _ 1,2,3 {terminal}"
    pairs = (("_", "_"), ("_", "1"), ("1", "_"), ("0", "0"), ("1,2,3", "1,2,3"),
             ("1,2,3", "9,2,3"), ("1,1,2", "1,2,2"), ("1,2,3", "1,2,-1"),
             ("1,2,3", "1,2"), ("1,2", "1,2,3"),
             ("2147483647,-2147483648", "2147483647,-2147483648"))
    for a, b in (("array", "array"), ("list", "list"), ("indexed", "indexed"),
                 ("tracked", "tracked"), ("array", "list"), ("tracked", "array"),
                 ("array", "tracked")):
        for left, right in pairs:
            yield f"{a} none 1 0 1 -1 _ {left} SequenceEqual 0 {right} {b}"
    for fault in ("open", "next", "read", "dispose", "right.open", "right.next",
                  "right.read", "right.dispose"):
        for n in (1, 2):
            yield f"tracked {fault} {n} 0 1 -1 _ 1,2,3 SequenceEqual 0 1,2,3 tracked"
    for fault in ("index", "right.index"):
        for n in (1, 2, 3):
            yield f"indexed {fault} {n} 0 1 -1 _ 1,2,3 SequenceEqual 0 1,-1,3 indexed"


def set_cases():
    pairs = (("_", "_"), ("_", "7,7,4"), ("7,7,4", "_"),
             ("2,2,4,2,6", "4,4,7,2"), ("1,1,2,3", "3,2,2,1"),
             ("6,0,3,6,-3,9", "12,6,3,0,3"),
             ("-2147483648,2147483647,-2147483648,0", "0,-2147483648,-1"))
    for op in ("D", "U", "I", "E"):
        for left, right in pairs:
            for a, b in (("array", "array"), ("tracked", "tracked"), ("indexed", "indexed"),
                         ("list", "array"), ("array", "tracked"), ("tracked", "array")):
                yield f"{a} none 1 0 2 -1 {op} {left} foreach 0 {right} {b}"
        base = "2,2,4,6"
        other = "2,3,3,4"
        for terminal in ("foreach", "Count", "First", "Last", "Single", "Any", "Sum",
                         "Contains", "Min", "Max", "ElementAt"):
            yield f"tracked none 1 0 1 -1 {op} {base} {terminal} 3 {other} tracked"
        for fault in ("open", "next", "read", "dispose", "right.open", "right.next",
                      "right.read", "right.dispose", "yield", "both", "mutate", "append"):
            for nth in (1, 2):
                yield f"tracked {fault} {nth} 0 2 -1 {op} {base} foreach 0 {other} tracked"
        for stages in (op, f"{op},T0", f"{op},T1", f"T1,{op}", f"{op},W,S",
                       f"W,{op},T2", f"S,{op},D", f"{op},U,D", f"{op},E,I"):
            for stop in (0, 1):
                yield f"tracked none 1 {stop} 1 -1 {stages} {base} foreach 0 {other} tracked"
        yield f"tracked none 1 0 0 -1 {op} {base} foreach 0 {other} tracked"
        yield f"tracked where 1 0 1 -1 {op},W {base} foreach 0 {other} tracked"
        yield f"tracked select 1 0 1 -1 {op},S {base} foreach 0 {other} tracked"
    for stages in ("U,U", "U,U,U", "U,U,W,U", "D,U,U", "U,U,I", "U,U,E"):
        for fault in ("none", "right.open", "right.next", "right.dispose"):
            yield f"tracked {fault} 2 0 1 0 {stages} 1,2 foreach 0 2,3 tracked"
    for op in ("D", "U", "I", "E"):
        for fault in ("none", "next", "read", "dispose", "right.dispose"):
            for left in ("_", "1,2,3,3"):
                for terminal in ("Any", "Count", "First", "Last", "Single", "Sum",
                                 "Contains", "ElementAt", "Min", "Max"):
                    yield f"tracked {fault} 1 0 1 -1 {op} {left} {terminal} 2 2,3,4 tracked"
                for terminal in ("FirstOr", "ElementAt", "ElementAtOrDefault"):
                    yield f"tracked {fault} 1 0 1 -1 {op} {left} {terminal} 0 2,3,4 tracked"
    rng = random.Random(SET_SEED)
    for _ in range(340):
        kind = rng.choice(("array", "tracked", "indexed", "list"))
        stages = [rng.choice(("D", "U", "I", "E"))]
        stages.extend(rng.choices(("T1", "T4", "S", "A", "W", "D", "U", "I", "E"),
                                  k=rng.randint(0, 4)))
        left = ",".join(str(rng.randrange(-9, 10)) for _ in range(rng.randint(1, 32)))
        right = ",".join(str(rng.randrange(-9, 10)) for _ in range(rng.randint(1, 19)))
        yield f"{kind} none 1 0 2 -1 {','.join(stages)} {left} foreach 0 {right} {kind}"


def lookup_cases():
    for source in ("array", "list", "indexed", "tracked"):
        for values in ("_", "0", "-11", "2,0,2,7", "-2147483648,0,2147483647",
                       "2147483647,0,-2147483648"):
            for op in ("ElementAt", "ElementAtOrDefault", "Contains"):
                for arg in (-2147483648, -1, 0, 1, 2, 3, 4, 7, 2147483647):
                    yield f"{source} none 1 0 1 -1 _ {values} {op} {arg}"
            for op in ("FirstOr", "LastOr", "SingleOr"):
                for default in (-2147483648, -9, 0, 2147483647):
                    yield f"{source} none 1 0 1 -1 _ {values} {op} {default}"
            for op in ("Min", "Max"):
                yield f"{source} none 1 0 1 -1 _ {values} {op}"
        for stages in ("W", "S", "T0", "T2", "W,S", "S,W", "S,T2", "T2,S", "W,T2,S",
                       "W,S,T2", "S,T2,A", "T2,W,S", "T1,S,W,T2", "W,W,T3"):
            for op in ("Min", "Max", "Contains 4", "Contains 99", "ElementAt -1", "ElementAt 0",
                       "ElementAt 1", "ElementAt 2", "ElementAtOrDefault 3", "ElementAtOrDefault -1"):
                yield f"{source} none 1 0 1 -1 {stages} 2,4,-3,8 {op}"
    for op in ("Contains 4", "Contains -3", "ElementAt 2", "ElementAtOrDefault 1", "Min", "Max"):
        for nth in (1, 2, 3):
            yield f"indexed index {nth} 0 1 -1 _ 4,0,-3 {op}"
        for fault in ("dispose", "read", "where", "select", "next"):
            for stages in ("_", "S", "W", "W,S", "S,W", "S,T2", "T2,S", "W,T2,S"):
                yield f"tracked {fault} 1 0 1 -1 {stages} 2,4,6 {op}"


def indexed_cases():
    direct = ("First", "FirstOrDefault", "Last", "LastOrDefault", "Single",
              "SingleOrDefault", "Any", "Count", "Sum")
    for op in direct:
        for source in ("array", "indexed"):
            for values in ("_", "0", "7", "11,-7", "2147483647,1,-1",
                           "-2147483648,-1,1", "2147483647,-2147483648"):
                yield f"{source} none 1 0 1 0 _ {values} {op}"
        for ordinal in (1, 2, 3):
            yield f"indexed index {ordinal} 0 1 0 _ 7,4,-6 {op}"
    for op in ("Last", "LastOrDefault", "LastOr"):
        for source in ("list", "tracked", "array"):
            for stages in ("_", "S", "T0", "T2", "S,T2", "T2,S", "S,T2,A", "W", "W,S",
                           "W,T2", "S,W", "W,S,T2", "T2,W,S", "W,T2,S", "T2,S,T1"):
                for values in ("_", "1,3", "2,4,6,7"):
                    yield f"{source} none 1 0 1 -1 {stages} {values} {op}"


def terminal_cases():
    for op in TERMINALS:
        for source in ("tracked", "list"):
            for stages in ("_", "S", "W", "T0", "T1", "S,T2", "T2,S", "W,S",
                           "W,S,T2", "S,T2,A", "T2,W,S", "W,T2,S", "S,W,T2"):
                for values in ("_", "2", "-1,2,4,8"):
                    yield f"{source} none 1 0 1 -1 {stages} {values} {op}"
            yield f"{source} append 1 0 3 -1 S,T4 2,4 {op}"
            yield f"{source} select 1 0 1 -1 S 1,2 {op}"
        for fault in ("open", "next", "read", "where", "select", "test", "dispose"):
            yield f"tracked {fault} 1 0 1 -1 W,S 2,4,6 {op}"
        for fault in ("next", "read", "test"):
            yield f"tracked {fault} 2 0 1 -1 _ 2,-1,5 {op}"
        yield f"tracked dispose 1 0 1 -1 W 1,3 {op}"
        yield f"tracked dispose 1 0 1 -1 T2,S 1,3 {op}"
    for op in ("NullAll", "NullCount"):
        yield f"tracked none 1 0 1 -1 T0 1 {op}"
    for source in ("list", "tracked"):
        for values in ("2147483647,1,-1", "-2147483648,-1,1", "2147483647,-2147483648,1",
                       "0,-2147483648", "2147483647,0"):
            yield f"{source} none 1 0 1 -1 _ {values} Sum"
    yield "tracked next 3 0 1 -1 _ 2147483647,1,3 Sum"
    yield "tracked dispose 1 0 1 -1 _ 2147483647,1 Sum"
    yield "tracked read 1 0 1 -1 T2 2,4 Count"
    yield "tracked read 1 0 1 -1 T2 2,4 Any"
    for stages in ("S,T2", "T2,S", "T2,S,T1", "T2,W,T4", "T3,W,T2", "T3,W,T3",
                   "T1,W", "S,W,T1,S", "W,W,T1", "W,S,T1", "T4,W,S,T2", "S,T3,T1"):
        yield f"tracked dispose 1 0 1 -1 {stages} 2,4 Count"
    rng = random.Random(TERMINAL_SEED)
    choices = [op for op in TERMINALS if op != "FirstOr"]
    for _ in range(6000):
        source = rng.choice(("tracked", "tracked", "list"))
        stages = ",".join(rng.choices(("W", "P", "S", "A", "T1", "T2", "T4", "T7"),
                                      k=rng.randint(1, 7)))
        fault = rng.choice(("none", "where", "select", "test", "next", "read", "dispose", "dispose"))
        yield f"{source} {fault} {rng.randint(1, 3)} 0 1 -1 {stages} -2,4,-6,9,1 {rng.choice(choices)}"


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def revision():
    try:
        return subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True,
                                       stderr=subprocess.DEVNULL, timeout=30).strip()
    except (OSError, subprocess.SubprocessError):
        return None


def compare(inputs, reference, observations):
    counts = Counter()
    errors = Counter()
    for i, (case, expected, actual) in enumerate(zip(inputs, reference, observations, strict=True), 1):
        if expected != actual or not expected.startswith("build\t"):
            raise ValueError(f"case {i} {case}\n.NET {expected}\nNovaCLR {actual}")
        events = expected.split("\t")
        if events[1].startswith("error:"):
            if len(events) != 2:
                raise ValueError(f"Unexpected access after construction failure in {case}")
        elif events[1] != "built":
            raise ValueError(f"Eager query in {case}")
        if events[-1].startswith("error:"):
            errors[events[-1].split(":", 1)[1]] += 1
        counts.update(event.split(":", 1)[0] for event in events)
    if set(errors) != {"System.ArgumentNullException/" + p for p in ("source", "predicate", "selector")} | {
            "System.FormatException/", "System.ApplicationException/", "System.InvalidOperationException/",
            "System.OverflowException/", "System.ArgumentOutOfRangeException/index"}:
        raise ValueError(f"Missing or unexpected exception coverage {errors}")
    return counts, errors


def verify(native, work):
    print("TASK-040 output", work, flush=True)
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"PLATFORM", "LIB"}}
    env["DOTNET_NOLOGO"] = "1"
    native = Path(shutil.copy2(native, work / native.name))
    sdk = subprocess.check_output(["dotnet", "--version"], cwd=work, env=env,
                                  timeout=30, text=True).strip()
    if not sdk.startswith("10.0."):
        raise ValueError("Requires .NET 10 SDK")
    for name in ("Reference.cs", "Reference.csproj"):
        shutil.copyfile(HERE / name, work / name)
    subprocess.run(["dotnet", "build", "Reference.csproj", "-c", "Release", "-v:q",
                    "-p:NuGetAudit=false", "-maxcpucount:1"], env=env, cwd=work,
                   check=True, timeout=180)
    dll = work / "bin/Release/net10.0/Reference.dll"
    inputs = list(cases())
    trace = work / "cases.txt"
    trace.write_text("\n".join(inputs) + "\n", encoding="utf-8", newline="\n")
    outputs = []
    for name, cmd in (("reference", ["dotnet", dll]), ("native", [native])):
        result = work / f"{name}.tsv"
        with trace.open("rb") as source, result.open("xb") as dest, (work / f"{name}.log").open("xb") as log:
            subprocess.run(cmd, stdin=source, stdout=dest, stderr=log, env=env,
                           cwd=work, check=True, timeout=90)
        outputs.append(result.read_text(encoding="utf-8").splitlines())
    runtime = (work / "reference.log").read_text(encoding="utf-8").strip()
    if not runtime.startswith(".NET 10."):
        raise ValueError(runtime)
    counts, errors = compare(inputs, *outputs)
    files = [trace, dll, native, work / "reference.tsv", work / "native.tsv", HERE / "verify.py",
             HERE / "Reference.cs", HERE / "Reference.csproj", HERE / "linq_test.cpp"]
    files.extend(sorted((ROOT / "src/vm/linq").glob("query.*")))
    files.extend(sorted((ROOT / "src/vm/collections/runtime").glob("containers.*")))
    report = {
        "executor": "NovaCLR internal IntQuery", "reference": runtime, "sdk": sdk,
        "git_head": revision(), "seed": SEED, "terminal_seed": TERMINAL_SEED,
        "set_seed": SET_SEED, "set_cases": sum(1 for _ in set_cases()),
        "cases": len(inputs), "events": counts,
        "terminals": Counter(case.split()[8] for case in inputs if len(case.split()) >= 9),
        "exceptions": errors, "sha256": {p.name: digest(p) for p in files},
    }
    (work / "summary.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print("TASK-040 matched", len(inputs), "traces", dict(counts), dict(errors))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--out", type=Path)
    options = parser.parse_args()
    if options.out:
        folder = options.out.resolve()
        folder.mkdir(parents=True)
    else:
        folder = Path(tempfile.mkdtemp(prefix="novaclr-linq-"))
    verify(options.native.resolve(strict=True), folder)
