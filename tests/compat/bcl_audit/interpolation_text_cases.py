"""TASK-032,041,050 differential for C# 14 default handler constructors and text on Windows x64.

python -B tests/compat/bcl_audit/interpolation_text_cases.py --hosts HOSTS --runtime FX --out NEW
The .NET 10.0.14 reference produces expectations only. Both NovaCLR hosts must
execute each row. Check the actual dispatch and nested implementation identities.
"""
import argparse
from collections import Counter
from pathlib import Path
import os
import subprocess
from unittest.mock import patch

from decimal_cases import CORE, INPUTS, PROJECT, digest, invoke
from interpolation_span_cases import DEPS
from external_cases import build
from migration import require

CASES = {"Text", "Aligned", "Seeded", "Flags", "Reused", "Pair", "Nested",
         "WideSigned", "WideUnsigned", "WriteWide", "WriteFlags"}
POOL_COUNT = "DOTNET_SYSTEM_BUFFERS_SHAREDARRAYPOOL_MAXPARTITIONCOUNT"
POOL_LENGTH = "DOTNET_SYSTEM_BUFFERS_SHAREDARRAYPOOL_MAXARRAYSPERPARTITION"
LIMITS = {"Limit"}


def prepare(out):
    source = Path(__file__).with_suffix(".cs.in").read_text(encoding="utf-8")
    return build(out / "caller", "InterpolationTextClient", source, "<OutputType>Exe</OutputType>" + PROJECT)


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
    stack, calls, roots, services = [], Counter(), Counter(), Counter()
    for line in managed.read_text().splitlines():
        row = line.split("\t")
        require(len(row) == 9, line)
        entry, source, parent, offset, operand, target, method, name, event = row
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
    require(not stack, "missing handler return")
    require(not any(row[2] == "10099" for row in dispatch), "legacy interpolation dispatch")
    observed = Counter((row[4].split("::")[-1], row[3]) for row in dispatch if row[2] == "20000")
    require(observed == roots, "dispatch root mismatch")

    # Exact default constructor, provider constructor and initial Span constructor.
    n = len(INPUTS)
    constructors = {"Text": "3", "Aligned": "4", "Seeded": "5", "Flags": "4", "Reused": "34",
                    "Pair": "3333", "Nested": "4"}
    for key, sites in constructors.items():
        for slot in "345":
            token = "060082B" + slot
            count = n * sites.count(slot)
            require(roots[key, token] == count, key + " constructor " + slot)
            rents = 0 if slot == "5" else count
            require(calls[key, token, "060082B6"] == calls[key, token, "06003A16"] == rents,
                    key + " initial rental")
            require(calls[key, token, "060082C6"] == (0 if slot == "3" else count), key + " provider")
        require(calls[key, "060082B9", "06003A17"] == len(sites) * n, key + " Clear")
        allocations = {"Aligned": 2, "Pair": 2, "Nested": 4}.get(key, 1)
        require(calls[key, "06003A16", "06000606"] == allocations * n, key + " physical allocations")
    for key, pushes in (("Pair", 2), ("Nested", 1)):
        require(calls[key, "06003A17", "06003A14"] == calls[key, "06003A14", "06003A1F"] == n,
                key + " lazy partition setup")
        require(calls[key, "06003A2A", "06003A27"] == calls[key, "06003A2A", "06003A28"] == n,
                key + " managed pool settings")
        require(calls[key, "06003A17", "06003A20"] == calls[key, "06003A20", "06003A23"] == pushes * n,
                key + " evicted local buffer")
        require(calls[key, "06000555", "0600058F"] == services[key, "0600058F", "06000553"] == n,
                key + " processor count must be initialized through the QCall")
        require(services[key, "060000E5", "0600014A"] == calls[key, "0600058B", "06001E8A"] ==
                calls[key, "06003A29", "06001A5B"] == 2 * n, key + " pool setting reads and parsing")
        require(calls[key, "06003A1F", "06003A26"] == n, key + " explicitly configured single partition")
        require(services[key, "060000DE", "06000144"] > 0 and services[key, "060099F2", "060000BE"] == n and
                services[key, "060099F3", "060000BD"] > 0, key + " processor and counter services")
    require(calls["Pair", "06003A16", "06003A21"] == calls["Pair", "06003A21", "06003A24"] == n,
            "the second pair must use the managed partition")
    require(calls["Aligned", "060082CE", "06003A17"] == n, "replace the old rental during alignment")
    require(calls["Seeded", "060082C2", "060082C3"] == calls["Seeded", "060082CE", "06003A16"] == n,
            "string slow path on a caller-owned slice")
    require(calls["Text", "060082C4", "060082BF"] == calls["Text", "060082C5", "060082BF"] == n,
            "both the String and Object overloads")
    require(calls["Aligned", "060082BC", "060009C5"] == sum(x != 0 for x in INPUTS),
            "null strings skip constrained ToString")
    require(calls["Text", "060082BD", "060009C5"] == 2 * n, "generic String formatting")
    require(calls["Flags", "060082BD", "06000D57"] == n, "Boolean.ToString")
    require(calls["Flags", "060082BD", "06000E23"] == calls["Flags", "060082BC", "06000E23"] == n,
            "Char.TryFormat ignores format and writes one UTF-16 unit")

    for key, sites, primitive, formatter, parse in (
            ("WideSigned", "FFFD", "060016F4", "06001AF6", "06001B78"),
            ("WideUnsigned", "CEFFD", "06002879", "06001AF8", "06001B7A")):
        require(roots[key, "060082B4"] == calls[key, "060082B4", "06003A16"] ==
                calls[key, "060082B9", "06003A17"] == n, key + " handler lifetime")
        for suffix in "CDEF":
            require(roots[key, "060082B" + suffix] == sites.count(suffix) * n, key + " overload " + suffix)
        aligned = sum(c in "EF" for c in sites) * n
        formats = sum(c in "DF" for c in sites) * n
        require(calls[key, "060082BF", "060082C8"] + calls[key, "060082BE", "060082C8"] == aligned,
                key + " managed padding")
        require(calls[key, "060082BC", primitive] + calls[key, "060082BD", primitive] ==
                calls[key, primitive, formatter] == len(sites) * n, key + " ISpanFormattable dispatch")
        require(calls[key, formatter, parse] == calls[key, parse, "06001B5A"] == formats,
                key + " managed format parsing")
        require(calls[key, "06003D10", "0600812F"] == services[key, "060007DC", "060007F3"] > 0,
                key + " checked UInt64 digit table")
        require(calls[key, "06001B1F", "0600064E"] > 0 and calls[key, "06001B1B", "06002899"] == n,
                key + " managed decimal and binary digits")
    require(calls["WideSigned", "06001B78", "06001B5B"] == n and
            calls["WideUnsigned", "06001B7A", "06001B5C"] == n, "standard and custom wide formats")

    for key in ("WriteFlags", "WriteWide"):
        require(roots[key, "06001A96"] == roots[key, "06001A18"] == n and
                roots[key, "06001A9B"] == calls[key, "06001A9B", "06001A99"] == 2 * n,
                key + " TryWrite alignment with format")
    require(calls["WriteFlags", "06001A99", "06000D57"] == calls["WriteFlags", "06001A99", "06000E23"] == n,
            "TryWrite Boolean.ToString and Char.TryFormat")
    completed = sum(x >= 0 for x in INPUTS)
    require(calls["WriteWide", "06001A99", "060016F4"] == calls["WriteWide", "06001A99", "06002879"] ==
            calls["WriteWide", "06001A9B", "06001AA2"] == n + completed, "short writes skip padding on failure")
    require(roots["WriteWide", "06001A99"] == 2 * completed, "no writes after TryWrite failure")


def verify(hosts, runtime, out, caller):
    images = [runtime / name for name in DEPS]
    require(all(digest(image) == DEPS[image.name] for image in images), "unexpected runtime image")
    expected = oracle(out, caller)
    # The linked run uses a single partition so CPU migration cannot change
    # the number of probes. Only the two child hosts inherit these settings.
    with patch.dict(os.environ, {POOL_COUNT: " 1 ", POOL_LENGTH: "3"}):
        actual, dispatch, managed = invoke(hosts, out, "linked", images, caller,
                                           {key: expected[key] for key in sorted(CASES)})
    for (key, x), row in actual.items():
        require(row == (expected[key][INPUTS.index(x)], 0), f"{key} {x} = {row}")
    audit(caller, dispatch, managed)
    print(f"PASS {len(actual)} text, wide numeric and constructor comparisons, both hosts")
    with patch.dict(os.environ):
        os.environ.pop(POOL_COUNT, None)
        os.environ.pop(POOL_LENGTH, None)
        actual, _, managed = invoke(hosts, out, "defaults", images, caller, {"Pair": expected["Pair"]})
    for (name, x), row in actual.items():
        require(row == (expected[name][INPUTS.index(x)], 0), f"{name} {x} = {row}")
    events = [line.split("\t") for line in managed.read_text().splitlines()]
    require(sum(row[2] == "060000E5" and row[6] == "0600014A" and row[-1] == "service"
                for row in events) == 2 * len(INPUTS), "default pool settings")
    require(not any(row[2] == "06003A29" and row[6] == "06001A5B" for row in events),
            "absent settings must skip Trim")
    require(sum(row[2] == "06003A16" and row[6] == "06000606" and row[-1] == "return"
                for row in events) == 2 * len(INPUTS), "default partitions must reuse both arrays")
    print(f"PASS {len(actual)} default pool comparisons, both hosts")
    with patch.dict(os.environ, {POOL_COUNT: "1", POOL_LENGTH: "524288"}):
        actual, _, _ = invoke(hosts, out, "references", images, caller, {"Pair": expected["Pair"]})
    require(all(status == 7 for _, status in actual.values()), "pool reference allocation must be bounded")
    require((out / "references.priority_plain.log").read_text().count(
                "interpolation pool reference limit") == len(INPUTS), "pool reference failure origin")
    print(f"PASS {len(actual)} pool allocation rejections, both hosts")
    actual, _, managed = invoke(hosts, out, "budget", images, caller, {"Limit": expected["Limit"]})
    require(all(status == 7 for _, status in actual.values()), "constructor must respect the Char[] budget")
    require((out / "budget.priority_plain.log").read_text().count(
                "0x06000606 IL_0021: char array storage limit") == len(INPUTS), "allocation origin")
    events = [line.split("\t") for line in managed.read_text().splitlines()]
    require(sum(row[2] == "060082B3" and row[5:7] == [CORE, "06003A16"] and row[-1] == "enter"
                for row in events) == len(INPUTS), "Rent under constructor")
    require(not any(row[6] in ("06003A16", "060082B3") and row[-1] == "return" for row in events),
            "failed allocation cannot publish a buffer or a handler")
    print(f"PASS {len(actual)} constructor allocation rejections, both hosts")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("--hosts", "--runtime", "--out"):
        parser.add_argument(arg, type=Path, required=True)
    options = parser.parse_args()
    path = options.out.resolve()
    path.mkdir(parents=True)
    verify(options.hosts.resolve(), options.runtime.resolve(), path, prepare(path))
