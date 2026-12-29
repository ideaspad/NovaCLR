"""TASK-032,041,050 C# 14 TryWrite differential against actual CoreLib IL."""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

from decimal_cases import CORE, IMAGES, INPUTS, PROJECT, digest, invoke
from external_cases import build
from migration import require

DEPS = {**IMAGES, "System.Memory.dll": "5bbec55d9b01c664055180840b651b1b1f01c15f7f45ee84192b95a09f2c355b"}
NUMERIC = {"Unqualified", "Provider", "Region", "Disabled", "Small", "Padding", "Partial", "Mutable", "Sticky",
           "LargeGrowth", "ShortGrowth"}
TEXT = {"GenericText", "ObjectText", "EmptySpan", "Text", "TextSmall", "SpanText", "SpanSmall",
        "OverlapRight", "OverlapLeft", "OverlapCopy", "StickyCopy"}
CASES = NUMERIC | TEXT


def prepare(out):
    source = Path(__file__).with_suffix(".cs.in").read_text(encoding="utf-8")
    return build(out / "caller", "InterpolationSpanClient", source, "<OutputType>Exe</OutputType>" + PROJECT)


def oracle(out, caller):
    run = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller], capture_output=True,
                         check=True, timeout=90)
    require(digest(Path(run.stderr.decode().strip())) == CORE, "unexpected reference CoreLib")
    (out / "expected.tsv").write_bytes(run.stdout)
    rows = [line.split("\t") for line in run.stdout.decode().splitlines()]
    expected = {row[1]: list(map(int, row[2:])) for row in rows}
    require(all(r[0] == "Entry" and len(r) == 2 + len(INPUTS) for r in rows)
            and len(expected) == len(rows) and set(expected) == CASES | {"GrowthBudget"}, "oracle rows")
    return expected


def audit_growth(calls, services):
    n = len(INPUTS)
    for key, rentals in (("LargeGrowth", 5), ("ShortGrowth", 1)):
        require(calls[key, "0600A4EF", "06003A16"] == rentals * n and
                calls[key, "0600A4EF", "06003A17"] == (rentals - 1) * n and
                calls[key, "0600A4EE", "06003A17"] == n, key + " release on success or failed write")
    require(calls["LargeGrowth", "06000606", "06000615"] ==
            calls["LargeGrowth", "06000615", "060083B6"] ==
            services["LargeGrowth", "06000615", "060005CB"] == n, "large Char[] allocation boundary")


def audit(caller, dispatch, managed):
    app = digest(caller)
    calls = Counter()
    roots = Counter()
    services = Counter()
    stack = []
    for line in managed.read_text().splitlines():
        row = line.split("\t")
        require(len(row) == 9, line)
        entry, source, parent, offset, token, target, method, name, event = row
        key = entry.split("::")[-1]
        require(key in CASES and source in (app, CORE) and target == CORE, line)
        if event == "return":
            require(stack and stack.pop() == row[:-1], line)
            if stack:
                calls[key, parent, method] += 1
            else:
                roots[key, method] += 1
            continue
        if stack:
            require(stack[-1][0] == entry and stack[-1][5:7] == [source, parent], line)
        else:
            require(source == app and event == "enter", line)
        require(event in {"enter", "service"}, line)
        if event == "enter":
            stack.append(row[:-1])
        else:
            services[key, parent, method] += 1
    require(not stack, "missing return")
    require(not any(row[2] == "10099" for row in dispatch), "legacy TryWrite handler route")
    view = Counter((row[4].split("::")[-1], row[3]) for row in dispatch if row[2] == "20000")
    require(view == roots, "managed and dispatch roots")
    n = len(INPUTS)
    provider = {"Provider", "Region", "Small", "Partial", "Mutable", "TextSmall", "SpanText",
                "LargeGrowth", "ShortGrowth"}
    for key in CASES:
        ctor, finish = ("06001A96", "06001A18") if key in provider else ("06001A95", "06001A17")
        require(roots[key, ctor] == n and roots[key, finish] == n, key + " ctor and finish")
        if key in provider:
            require(calls[key, ctor, "060082C6"] == n and calls[key, finish, "06001A17"] == n,
                    key + " provider capture")
            if key in {"Provider", "Mutable", "Partial"}:
                require(calls[key, "060082C6", "060037DE"] == n, key + " NumberFormatInfo.GetFormat")
        if key in TEXT:
            continue
        if key == "Disabled":
            require(not any(owner == key and token.startswith("06001A9") and token != ctor
                            for owner, token in roots),
                    "disabled handler must skip all appends")
            continue
        literals = roots[key, "06001A97"]
        require(literals >= n and calls[key, "06001A97", "060009B9"] == literals, key + " literal copy")
        formatted = sum(roots[key, token] for token in ("06001A98", "06001A99", "06001A9A", "06001A9B"))
        require(formatted >= n and calls[key, "06001662", "06001AF2"] == formatted, key + " Int32.TryFormat")
    for key, token, count in (("ObjectText", "06001AA0", 2), ("EmptySpan", "06001A9C", 1),
                              ("EmptySpan", "06001A9D", 1), ("Text", "06001A9E", 1), ("Text", "06001A9F", 1),
                              ("Text", "06001A9A", 1), ("TextSmall", "06001A9A", 1),
                              ("SpanText", "06001A9C", 1),
                              ("SpanText", "06001A9D", 2), ("SpanSmall", "06001A9D", 1),
                              ("OverlapRight", "06001A9D", 1), ("OverlapLeft", "06001A9D", 1),
                              ("OverlapCopy", "06001A9C", 1), ("StickyCopy", "06001A9C", 1),
                              ("StickyCopy", "06001A9E", 1)):
        require(roots[key, token] == n * count, f"{key} root {token}")
    require(calls["Text", "06001A9F", "06001A9B"] == n and
            calls["Text", "06001A9A", "06001A98"] == n and
            calls["Text", "06001A99", "060009C5"] == calls["Text", "06001A98", "060009C5"] ==
            sum(x >= 0 for x in INPUTS),
            "AppendFormatted<String> constrained dispatch and null")
    require(calls["ObjectText", "06001AA0", "06001A9B"] == 2 * n and
            calls["ObjectText", "06001A99", "060009C5"] == 2 * sum(x != 0 for x in INPUTS),
            "AppendFormatted<Object> preserves String/null")
    for key in ("SpanText", "OverlapRight", "OverlapLeft", "EmptySpan"):
        require(calls[key, "06001A9D", "06001CE5"] == roots[key, "06001A9D"] and
                calls[key, "06001A9D", "06001E85"] == roots[key, "06001A9D"], key + " CopyTo and Fill")
    for key in ("SpanText", "OverlapCopy", "StickyCopy"):
        require(calls[key, "06001A9C", "06001CE6"] == n, key + " TryCopyTo")
    for key in ("SpanSmall", "StickyCopy", "TextSmall"):
        require(sum(count for (owner, _, target), count in calls.items()
                    if owner == key and target == "06001AA3") >= n, key + " failed append")
    for token in ("06001A98", "06001A99", "06001A9A", "06001A9B"):
        require(roots["Unqualified", token] == n, "missing Int32 overload " + token)
        require(roots["GenericText", token] == n, "missing String overload " + token)
    require(calls["GenericText", "06001A98", "060009C5"] ==
            calls["GenericText", "06001A99", "060009C5"] == 2 * sum(x != 0 for x in INPUTS),
            "generic String should reach String.ToString only for a non-null value")
    for key in ("Unqualified", "Provider", "Region", "Mutable"):
        require(calls[key, "06001A9B", "06001AA2"] == roots[key, "06001A9B"] > 0, key + " alignment")
    for key in ("Small", "Padding", "Partial", "Sticky", "ShortGrowth"):
        require(sum(count for (owner, _, target), count in calls.items()
                    if owner == key and target == "06001AA3") >= n, key + " failure state")
    audit_growth(calls, services)
    require(calls["Provider", "06001B74", "06001B5C"] == n, "original custom number formatting")
    require(calls["Region", "06001B5B", "06001B61"] == n, "original exponential format")


def verify_budget(hosts, out, images, caller, values):
    actual, _, managed = invoke(hosts, out, "budget", images, caller, {"GrowthBudget": values})
    require(all(code == 7 for _, code in actual.values()), "temporary ignored char array budget")
    lines = (out / "budget.priority_plain.log").read_text().splitlines()
    require(sum("0x06000606 IL_0021: char array storage limit" in line for line in lines) == len(INPUTS),
            "must fail in the original AllocateUninitializedArray newarr")
    events = [line.split("\t") for line in managed.read_text().splitlines()]
    require(sum(row[5:7] == [CORE, "06000606"] and row[-1] == "enter" for row in events) == len(INPUTS)
            and not any(row[6] == "06003A16" and row[-1] == "return" for row in events),
            "an exhausted pool may not publish an array")
    print(f"PASS {len(INPUTS)} char array storage rejections, both hosts")


def verify(hosts, runtime, out, caller):
    images = [runtime / name for name in DEPS]
    require(all(digest(image) == DEPS[image.name] for image in images), "unexpected .NET images")
    expected = oracle(out, caller)
    verify_budget(hosts, out, images, caller, expected.pop("GrowthBudget"))
    legacy = {"Unqualified", "Disabled", "Small", "Padding", "Sticky"} | (TEXT - {"OverlapRight"})
    for label, deps, supported in (("caller", [], legacy), ("pair", images[:2], legacy),
                                    ("linked", images, CASES), ("inverse", images[::-1], CASES)):
        actual, dispatch, managed = invoke(hosts, out, label, deps, caller, expected)
        for (name, x), (got, code) in actual.items():
            if name in supported:
                require((got, code) == (expected[name][INPUTS.index(x)], 0),
                        f"{label} {name} input={x} actual={got} status={code}")
            else:
                require(code == 5, f"{label} {name} requires explicitly loaded implementations")
        if supported == CASES:
            audit(caller, dispatch, managed)
        else:
            require((out / (label + ".priority_plain.log")).read_text().count(
                    "overlapping alignment requires the linked interpolation handler") == len(INPUTS),
                    label + " unsupported overlapping right alignment")
        print(f"PASS {label} {len(supported) * len(INPUTS)} TryWrite comparisons, "
              f"{len(CASES - supported) * len(INPUTS)} unsupported, both hosts")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("--hosts", "--runtime", "--out"):
        parser.add_argument(arg, type=Path, required=True)
    options = parser.parse_args()
    path = options.out.resolve()
    path.mkdir(parents=True)
    verify(options.hosts.resolve(), options.runtime.resolve(), path, prepare(path))
