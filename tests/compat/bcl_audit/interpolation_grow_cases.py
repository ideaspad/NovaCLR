"""TASK-032,041,050 differential for C# 14 initial buffer growth on Windows x64.

python -B tests/compat/bcl_audit/interpolation_grow_cases.py --hosts HOSTS --runtime FX --out NEW
The .NET 10.0.14 reference produces expectations only. Both NovaCLR hosts must
execute each row. Check the actual dispatch and nested implementation identities.
"""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

from decimal_cases import CORE, IMAGES, INPUTS, PROJECT, digest, invoke
from external_cases import build
from migration import require

CASES = {"Early", "Twice", "Recycle", "Literal", "Mixed"}
LIMITS = {"NoRoom", "LateLimit"}


def prepare(out):
    source = Path(__file__).with_suffix(".cs.in").read_text(encoding="utf-8")
    return build(out / "caller", "InterpolationGrowClient", source, "<OutputType>Exe</OutputType>" + PROJECT)


def oracle(out, caller):
    run = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller], capture_output=True,
                         check=True, timeout=90)
    require(digest(Path(run.stderr.decode().strip())) == CORE, "unexpected reference CoreLib")
    (out / "expected.tsv").write_bytes(run.stdout)
    rows = [line.split("\t") for line in run.stdout.decode().splitlines()]
    expected = {row[1]: list(map(int, row[2:])) for row in rows}
    require(all(r[0] == "Entry" and len(r) == 2 + len(INPUTS) for r in rows)
            and len(expected) == len(rows) and set(expected) == CASES | LIMITS, "oracle rows")
    return expected


def audit(caller, dispatch, managed):
    app = digest(caller)
    counts, services = Counter(), Counter()
    roots = Counter()
    stack = []
    for line in managed.read_text().splitlines():
        row = line.split("\t")
        require(len(row) == 9, line)
        entry, source, parent, offset, operand, target, method, name, event = row
        key = entry.split("::")[-1]
        require(key in CASES and source in (app, CORE) and target == CORE, line)
        if event == "return":
            require(stack and stack.pop() == row[:-1], line)
            if stack:
                counts[key, parent[4:], method[4:]] += 1
            else:
                roots[key, method] += 1
            continue
        if stack:
            require(stack[-1][0] == entry and stack[-1][5:7] == [source, parent], line)
        else:
            require(source == app and event == "enter" and not operand.startswith("FD"), line)
        require(event in {"enter", "service"}, line)
        if event == "enter":
            stack.append(row[:-1])
        else:
            services[key, parent[4:], method[4:]] += 1
    require(not stack, "unbalanced growth graph")
    seen = Counter((row[4].split("::")[-1], row[3]) for row in dispatch if row[2] == "20000")
    require(seen == roots, "growth dispatch and original method entries")
    n = len(INPUTS)
    for key in CASES:
        # A fresh execution runs both static and thread initialization once.
        # A second rent in the same invocation must not register another key.
        for parent, method in (("39D8", "39DF"), ("39DF", "3A1A"), ("3A1A", "822F"),
                               ("3A17", "3A19"), ("3A19", "8231"), ("8231", "3E36"),
                               ("8231", "823F"), ("8231", "3E3B"), ("3A19", "3E16"),
                               ("3A19", "3A1B"), ("3A19", "137C")):
            require(counts[key, parent, method] == n, f"{key} {parent} -> {method}")
        for parent, method in (("4D0F", "4D1B"), ("3E16", "3E0E"), ("7AA2", "7AA3")):
            require(services[key, parent, method] == n, f"{key} native {parent} -> {method}")
        rentals = 2 if key in {"Twice", "Recycle"} else 1
        require(counts[key, "82CE", "3A16"] == counts[key, "82CE", "1E86"] == rentals * n, key + " GrowCore")
        require(counts[key, "82CE", "3A17"] == (n if key == "Twice" else 0), key + " replacement")
        require(counts[key, "82B9", "3A17"] == (2 * n if key == "Recycle" else n), key + " Clear")
        require(counts[key, "3A16", "0606"] == (2 * n if key == "Twice" else n), key + " allocation")
    require(roots["Early", "060082B7"] == n and counts["Early", "82BD", "82CD"] == n,
            "constrained snapshot and initial retry")
    require(counts["Twice", "82CD", "82CE"] == counts["Twice", "82CC", "82CE"] == n,
            "both growth overloads")
    require(counts["Literal", "82CA", "82CC"] == counts["Mixed", "82CB", "82CC"] == n,
            "large string and span copies")


def verify(hosts, runtime, out, caller):
    images = [runtime / name for name in IMAGES]
    require(all(digest(image) == IMAGES[image.name] for image in images), "unexpected runtime image")
    expected = oracle(out, caller)
    linked = {key: expected[key] for key in sorted(CASES)}
    actual, dispatch, managed = invoke(hosts, out, "linked", images, caller, linked)
    for (name, x), row in actual.items():
        require(row == (expected[name][INPUTS.index(x)], 0), f"{name} {x} = {row}")
    audit(caller, dispatch, managed)
    print(f"PASS {len(actual)} growth comparisons, cold registration and reuse, both hosts")
    limits = {key: expected[key] for key in sorted(LIMITS)}
    actual, _, managed = invoke(hosts, out, "budget", images, caller, limits)
    require(all(code == 7 for _, code in actual.values()), "exhausted Char[] storage")
    log = (out / "budget.priority_plain.log").read_text()
    require(log.count("0x06000606 IL_0021: char array storage limit") == len(actual), "allocation failure origin")
    events = Counter()
    for line in managed.read_text().splitlines():
        entry, source, parent, _, _, target, method, _, event = line.split("\t")
        if parent == "060082CE" and method == "06003A16":
            require(source == target == CORE, line)
            events[entry.split("::")[-1], event] += 1
        require(method != "06003A17", "failed allocation returned a live buffer")
    for key in LIMITS:
        done = len(INPUTS) if key == "LateLimit" else 0
        require(events[key, "enter"] == done + len(INPUTS) and events[key, "return"] == done,
                key + " published a failed rent")
    print(f"PASS {len(actual)} allocation limit rejections, both hosts")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("--hosts", "--runtime", "--out"):
        parser.add_argument(arg, type=Path, required=True)
    options = parser.parse_args()
    path = options.out.resolve()
    path.mkdir(parents=True)
    verify(options.hosts.resolve(), options.runtime.resolve(), path, prepare(path))
