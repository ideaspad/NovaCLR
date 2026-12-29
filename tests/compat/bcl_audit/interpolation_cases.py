"""TASK-032,041,050 differential for C# 14 interpolation on Windows x64.

python -B tests/compat/bcl_audit/interpolation_cases.py --hosts HOSTS --runtime FX --out NEW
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

CASES = {"Control", "Invariant", "InvariantNumber", "Builder", "SpanBuffer",
         "Buffered", "Reuse", "CultureDefault", "BinaryHex"}
PROVIDER = {"Provider", "Culture", "Handler", "Mutable"}
STANDARD = {"Fixed", "Growing", "ReusedGrowth", "Group", "Region", "RegionalBuffer", "Changes"}
EXTRA = {"Exponent", "Custom", "General", "Currency", "Percentage",
         "Sections", "DenseGroups", "SignedExponent", "Units"}


def prepare(out):
    source = Path(__file__).with_suffix(".cs.in").read_text(encoding="utf-8")
    return build(out / "caller", "InterpolationClient", source, "<OutputType>Exe</OutputType>" + PROJECT)


def oracle(out, caller):
    run = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller], capture_output=True,
                         check=True, timeout=90)
    require(digest(Path(run.stderr.decode().strip())) == CORE, "unexpected reference CoreLib")
    (out / "expected.tsv").write_bytes(run.stdout)
    rows = [line.split("\t") for line in run.stdout.decode().splitlines()]
    expected = {row[1]: list(map(int, row[2:])) for row in rows}
    require(all(r[0] == "Entry" and len(r) == 2 + len(INPUTS) for r in rows)
            and len(expected) == len(rows) and set(expected) == CASES | PROVIDER | STANDARD | EXTRA, "oracle rows")
    return expected


def audit_growth(calls):
    for key, rentals, allocations, disposals in (("Growing", 1, 1, 1), ("ReusedGrowth", 4, 2, 2)):
        name = "Entry::" + key
        for source, target in (("0600A4E5", "0600A4EB"), ("0600A4EB", "0600A4EF"),
                               ("0600A4EF", "06003A16"), ("0600A4EF", "06001E86")):
            require(calls[name, source, target] == rentals * len(INPUTS), f"{key} {source} -> {target}")
        # Besides the temporary number buffers the handler itself owns one
        # initial rental, which survives until ToStringAndClear.
        require(calls[name, "060082B4", "06003A16"] == calls[name, "060082B9", "06003A17"] == len(INPUTS),
                key + " handler lifetime")
        require(calls[name, "06003A16", "06003A2B"] == calls[name, "06003A17", "06003A1E"] ==
                (rentals + 1) * len(INPUTS), key + " pool operations")
        require(calls[name, "06003A16", "06000606"] == (allocations + 1) * len(INPUTS), key + " thread reuse")
        require(calls[name, "0600A4EF", "06003A17"] == (rentals - disposals) * len(INPUTS) and
                calls[name, "0600A4EE", "06003A17"] == disposals * len(INPUTS), key + " returns")


def audit(caller, dispatch, managed):
    app = digest(caller)
    stack = []
    calls = Counter()
    text_calls = Counter()
    for line in managed.read_text().splitlines():
        row = line.split("\t")
        require(len(row) == 9, line)
        caller_name, source, parent, offset, token, target, method, name, event = row
        require(target == CORE and source in (app, CORE), line)
        if event == "enter":
            if stack:
                require(stack[-1][0] == caller_name and stack[-1][5:7] == [source, parent], line)
            else:
                require(source == app, line)
            stack.append(row[:-1])
        elif event == "return":
            require(stack and stack.pop() == row[:-1], line)
            calls[caller_name, parent, method] += 1
            if any(frame[6] == "060082BA" for frame in stack):
                text_calls[caller_name, parent, method] += 1
        else:
            require(event == "service", line)
    require(not stack, "missing return")
    roots = Counter((r[4], r[3]) for r in dispatch if r[2] == "20000")
    for key in (CASES | PROVIDER | STANDARD | EXTRA) - {"Builder", "SpanBuffer"}:
        name = "Entry::" + key
        count = len(INPUTS)
        if key in {"Reuse", "Mutable", "Handler", "Changes"}:
            count *= {"Reuse": 3, "Mutable": 2, "Handler": 1, "Changes": 1}[key]
            require(roots[name, "060082B8"] == count, key)
        else:
            create = "060009B2" if key in {"Buffered", "RegionalBuffer"} else "060009B1"
            require(roots[name, create] == count and calls[name, create, "060082B8"] == count, key)
        for source, target in (("060082B8", "060082BA"), ("060082B8", "060082B9"),
                               ("060082BA", "06001E8C"), ("060082BA", "06001E89"),
                               ("06001E8C", "06001E78"), ("06001E89", "06001CD8")):
            nested = calls if source == "060082B8" else text_calls
            require(nested[name, source, target] == count, f"{key} {source} -> {target}")


    # AppendFormatted<T>, <T>(value,format), <T>(value,width), <T>(value,width,format).
    overloads = {
        "Control": "FF", "Invariant": "FF", "InvariantNumber": "D",
        "Provider": "FFD", "Culture": "DD", "Handler": "FF",
        "Buffered": "F", "Reuse": "FF", "CultureDefault": "CEF", "Mutable": "CED",
        "BinaryHex": "FFF", "Region": "FFD", "RegionalBuffer": "F", "Changes": "DD",
        "Growing": "D", "ReusedGrowth": "DD",
        "Fixed": "F", "Group": "D", "Exponent": "D", "Custom": "D", "General": "DD",
        "Currency": "F", "Percentage": "F", "Sections": "D", "DenseGroups": "D",
        "SignedExponent": "D", "Units": "DD",
    }
    for key, sites in overloads.items():
        name = "Entry::" + key
        for op in "CDEF":
            require(roots[name, "060082B" + op] == len(INPUTS) * sites.count(op), key + " overload " + op)
        # Mutable clears the handler before its second unformatted value.
        # The first TryFormat sees the empty span. Only the original Grow
        # retries, using the previously returned array.
        retries = len(INPUTS) if key == "Mutable" else 0
        require(calls[name, "060082BC", "060082CD"] == retries, key + " empty destination")
        if retries:
            require(calls[name, "060082CD", "060082CE"] == calls[name, "060082CE", "06003A16"] ==
                    calls[name, "06003A16", "06000606"] == retries, key + " reuse after Clear")
            require(calls[name, "060082B9", "06003A17"] == 2 * retries, key + " two returned rentals")
        n = len(sites) * len(INPUTS) + retries
        require(calls[name, "060082BC", "06001662"] + calls[name, "060082BD", "06001662"] == n, key)
        require(calls[name, "06001662", "06001AF2"] == n, key + " TryFormatInt32")
        require(calls[name, "06001B74", "06001B5A"] == sum(c in "DF" for c in sites) * len(INPUTS),
                key + " ParseFormatSpecifier")
        require(calls[name, "060082BE", "060082C8"] + calls[name, "060082BF", "060082C8"] ==
                sum(c in "EF" for c in sites) * len(INPUTS), key + " alignment")
    for key in STANDARD:
        n = len(overloads[key]) * len(INPUTS)
        name = "Entry::" + key
        for source, target in (("06001B74", "06001AFD"), ("06001B74", "06001B5B"),
                               ("06001B74", "0600A4ED"), ("06001B74", "0600A4EE")):
            require(calls[name, source, target] == n, f"{key} {source} -> {target}")
        if key not in {"Fixed", "Growing", "ReusedGrowth"}:
            require(calls[name, "06001B5B", "06001B60"] > 0 and
                    calls[name, "06001B60", "06001B5E"] > 0 and
                    calls[name, "06001B60", "06001B72"] > 0, key + " number patterns")
    audit_growth(calls)
    require(calls["Entry::Fixed", "06001B5B", "06001B5E"] == len(INPUTS), "fixed")
    for key, target in (("Currency", "06001B5D"), ("Percentage", "06001B64"),
                        ("Exponent", "06001B61"), ("General", "06001B63")):
        require(calls["Entry::" + key, "06001B5B", target] > 0, key + " standard formatter")
    for key in ("Custom", "Sections", "DenseGroups", "SignedExponent", "Units"):
        n = len(overloads[key]) * len(INPUTS)
        require(calls["Entry::" + key, "06001B74", "06001B5C"] == n, key + " custom formatter")
    for key in PROVIDER:
        name = "Entry::" + key
        require(calls[name, "06003795", "060037E3"] > 0 and
                calls[name, "060037BB", "0600194D"] > 0, key + " provider")
    require(not any(r[2:4] == ["10099", "00000028"] and r[4].split("::")[-1] in overloads
                    for r in dispatch), "legacy handler formatting in linked profile")


def verify_loading(hosts, out, caller, images, expected):
    core = next(p for p in images if p.name == "System.Private.CoreLib.dll")
    runtime = next(p for p in images if p.name == "System.Runtime.dll")
    subset = {name: expected[name] for name in ("Control", "Units")}
    for label, dependencies, ok in (("inverse", [core, runtime], set(subset)),
                                    ("core", [core], {"Control"}), ("runtime", [runtime], set())):
        actual, _, managed = invoke(hosts, out, label, dependencies, caller, subset)
        for (name, x), (got, status) in actual.items():
            if name in ok:
                require((got, status) == (subset[name][INPUTS.index(x)], 0), f"{label} {name} {x}")
            else:
                require(status == 5, f"{label} {name} {x} incomplete dependency set")
        if label == "inverse":
            events = [line.split("\t") for line in managed.read_text().splitlines()]
            require(sum(row[0] == "Entry::Units" and row[5:7] == [CORE, "06001B5C"] and
                        row[-1] == "enter" for row in events) == 2 * len(INPUTS), "reversed image binding")
        else:
            message = "assembly: missing identity" if label == "runtime" else "unsupported interpolation format"
            require(message in (out / (label + ".priority_plain.log")).read_text(), label + " failure reason")

    # Alter only a private copy of our Roslyn caller. Trusted dependencies must
    # never change which terminal flags the caller's own #US reader accepts.
    data = caller.read_bytes()
    literal = "0' kg'".encode("utf-16-le")
    marker = bytes([len(literal) + 1]) + literal + b"\x01"
    require(data.count(marker) == 1, "unique Roslyn #US token")
    for flag in (0, 2):
        label = f"caller-flag-{flag}"
        path = out / label / caller.name
        path.parent.mkdir()
        path.write_bytes(data.replace(marker, marker[:-1] + bytes([flag])))
        actual, _, _ = invoke(hosts, out, label, images, path, {"Units": expected["Units"]})
        require(all(code == 3 for _, code in actual.values()), label + " invalid caller string")
        require((out / (label + ".priority_plain.log")).read_text().count("invalid #US terminal flag") ==
                len(INPUTS), label + " wrong failure reason")
    print("PASS reversed and incomplete loads, caller #US flags 0 and 2 rejected, both hosts")


def verify(hosts, runtime, out, caller):
    images = [runtime / name for name in IMAGES]
    require(all(digest(image) == IMAGES[image.name] for image in images), "runtime image mismatch")
    expected = oracle(out, caller)
    for label, dependencies in (("caller", []), ("linked", images)):
        success = CASES | ((PROVIDER | STANDARD | EXTRA) if dependencies else set())
        actual, dispatch, managed = invoke(hosts, out, label, dependencies, caller, expected)
        for name, values in expected.items():
            for x, value in zip(INPUTS, values):
                got, status = actual[name, x]
                if name in success:
                    require((got, status) == (value, 0), f"{label} {name} {x} = {got}, status {status}")
                else:
                    require(status == 5, f"{label} {name} {x} must reject unsupported formatting")
        if dependencies:
            audit(caller, dispatch, managed)
        print(f"PASS {label} {len(success) * len(INPUTS)} comparisons, "
              f"{len(set(expected) - success) * len(INPUTS)} unsupported, both hosts")
    verify_loading(hosts, out, caller, images, expected)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("--hosts", "--runtime", "--out"):
        parser.add_argument(arg, type=Path, required=True)
    options = parser.parse_args()
    path = options.out.resolve()
    path.mkdir(parents=True)
    verify(options.hosts.resolve(), options.runtime.resolve(), path, prepare(path))
