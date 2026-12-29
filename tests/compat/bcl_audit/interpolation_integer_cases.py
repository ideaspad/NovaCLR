"""TASK-032,041,050. C# 14 integer interpolation and TryWrite, explicit .NET 10 implementation images."""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

from decimal_cases import CORE, INPUTS, PROJECT, digest, invoke
from external_cases import build
from interpolation_span_cases import DEPS
from migration import require


def prepare(out):
    code = Path(__file__).with_suffix(".cs.in").read_text(encoding="utf-8")
    return build(out / "caller", "IntegerHoles", code, "<OutputType>Exe</OutputType>" + PROJECT)


def run(hosts, runtime, out, caller):
    images = [runtime / name for name in DEPS]
    require(all(digest(image) == DEPS[image.name] for image in images), "implementation images")
    reference = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                               capture_output=True, check=True, timeout=90)
    require(digest(Path(reference.stderr.decode().strip())) == CORE, "reference image")
    (out / "expected.tsv").write_bytes(reference.stdout)
    rows = [line.split("\t") for line in reference.stdout.decode().splitlines()]
    expected = {row[1]: list(map(int, row[2:])) for row in rows}
    require(len(expected) == len(rows) == 6 and all(len(v) == len(INPUTS) for v in expected.values()), "fixture")
    actual, dispatch, managed = invoke(hosts, out, "linked", images, caller, expected)
    return expected, actual, dispatch, managed


def audit(caller, expected, actual, dispatch, managed):
    for name, values in expected.items():
        for x, value in zip(INPUTS, values):
            require(actual[name, x] == (value, 0), f"{name}({x}) = {actual[name, x]}, expected {value}")
    require(not any(row[2] == "10099" and 0x24 <= int(row[3], 16) <= 0x29 for row in dispatch),
            "integer holes must not use scalar projection")
    # Exact primitive TryFormat MethodDefs in the locked CoreLib. The same
    # stack I4 can mean five different integer types in a single expression.
    signed = ("06001D04", "060015D0")
    unsigned = ("06000D90", "06002757", "060027E8")
    holes = {"NarrowSigned": signed * 2, "Unsigned": unsigned + unsigned[-1:],
             "WriteSigned": signed * 2, "WriteUnsigned": unsigned + unsigned[-1:],
             "ShortBuffer": unsigned[1:], "Boundaries": signed + unsigned}
    require(set(holes) == set(expected), "method set")
    app = digest(caller)
    actual_edges = Counter()
    stack = []
    for line in managed.read_text().splitlines():
        row = line.split("\t")
        require(len(row) == 9 and row[1] in (app, CORE) and row[5] == CORE, line)
        event = row.pop()
        if event == "return":
            require(stack and stack.pop() == row, line)
            parent, target = row[2], row[6]
            if row[4] == "060018D5":
                require(parent in {"060082BC", "060082BD", "06001A98", "06001A99"}, line)
                actual_edges[row[0], "interface", target] += 1
            elif parent in signed + unsigned:
                actual_edges[row[0], parent, target] += 1
            continue
        if stack:
            require(stack[-1][0] == row[0] and stack[-1][5:7] == row[1:3], line)
        else:
            require(row[1] == app and event == "enter", line)
        if event == "enter":
            stack.append(row)
        else:
            require(event == "service", line)
    required = Counter()
    for name, targets in holes.items():
        for target in targets:
            number = "06001AF2" if target in signed else "06001AF4"
            required["Entry::" + name, "interface", target] += len(INPUTS)
            required["Entry::" + name, target, number] += len(INPUTS)
    require(not stack and actual_edges == required, f"primitive dispatch {actual_edges - required} / "
            f"{required - actual_edges}")
    print(f"PASS {len(actual)} results, {sum(required.values()) // 2} typed integer holes, both hosts")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("--hosts", "--runtime", "--out"):
        parser.add_argument(arg, type=Path, required=True)
    options = parser.parse_args()
    out = options.out.resolve()
    out.mkdir(parents=True)
    path = prepare(out)
    audit(path, *run(options.hosts.resolve(), options.runtime.resolve(), out, path))
