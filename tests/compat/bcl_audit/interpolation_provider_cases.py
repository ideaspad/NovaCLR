"""TASK-032/041. Pass Span<char>, IFormatProvider and borrowed handlers through local methods.

python -B tests/compat/bcl_audit/interpolation_provider_cases.py --hosts HOSTS --runtime FX --out NEW
Compare the .NET 10.0.14 answers and actual Roslyn sites to both NovaCLR hosts.
Only those two hosts receive deliberately modified metadata.
"""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

from decimal_cases import CORE, INPUTS, digest, invoke
from interpolation_span_cases import DEPS
from migration import require

CASES = {"Direct", "Mutable", "Chosen", "Partial", "GenericCall", "GenericWrite", "Wrapper", "WriteWrapper",
         "Borrow", "BorrowWrite", "SingleArgument", "Overlap", "Shared"}
REJECT = {"UnsupportedIn", "UnsupportedOut", "UnsupportedReset", "UnsupportedProvider"}


def prepare(runtime, out):
    root = runtime.parents[2]
    pack = root / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    tool = root / "dotnet.exe"
    caller = out / "Provider.dll"
    command = [tool, root / "sdk/10.0.403/Roslyn/bincore/csc.dll", "/nologo", "/target:exe",
               "/optimize+", "/langversion:14", "/deterministic+", "/out:" + str(caller)]
    command += ["/r:" + str(pack / name) for name in ("System.Runtime.dll", "System.Console.dll", "System.Memory.dll")]
    subprocess.run([*command, Path(__file__).resolve().with_suffix(".cs.in")], cwd=out, check=True, timeout=120)
    caller.with_suffix(".runtimeconfig.json").write_text(
        '{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable",'
        '"framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}', encoding="ascii")
    return caller


def reference(runtime, out, caller):
    proc = subprocess.run([runtime.parents[2] / "dotnet.exe", caller], check=True, cwd=out,
                          capture_output=True, timeout=120)
    (out / "expected.tsv").write_bytes(proc.stdout)
    (out / "sites.tsv").write_bytes(proc.stderr)
    location, *sites = proc.stderr.decode().splitlines()
    require(digest(Path(location)) == CORE, "unexpected reference CoreLib")
    rows = [line.split("\t") for line in proc.stdout.decode().splitlines()]
    expected = {row[1]: list(map(int, row[2:])) for row in rows}
    require(set(expected) == CASES | REJECT and len(rows) == len(expected) and
            all(row[0] == "Entry" and len(row) == 2 + len(INPUTS) for row in rows), "bad reference rows")
    # The unsupported out-helper contains a constructor, but its contract
    # must fail before that site becomes executable.
    origins = {}
    for line in sites:
        parent, offset, token, method, name = line.split("\t")
        if name == "Initialize":
            require(method == "060082B3", line)
            continue
        key = parent, offset, token, method
        require(token[:2] in ("0A", "2B") and key not in origins, line)
        origins[key] = name
    require(len(origins) == 78 and {"Make", "Try", "Generic", "GenericTry", "Flush", "Commit", "Both",
                                   "Add", "AddWrite", "Write", "Create"} <= set(origins.values()),
            "unexpected Roslyn handler sites")
    return expected, origins


def audit(caller, dispatch, managed, origins):
    app = digest(caller)
    frames, seen = [], set()
    calls, roots, raw, returns = Counter(), Counter(), Counter(), Counter()
    with managed.open(encoding="utf-8") as events:
        for line in events:
            row = line.rstrip().split("\t")
            require(len(row) == 9, line)
            entry, source, parent, offset, token, target, method, name, event = row
            key = entry.split("::")[-1]
            require(key in CASES and source in (app, CORE) and target == CORE, line)
            if event == "return":
                require(frames and frames.pop() == row[:-1], line)
                if frames:
                    calls[key, parent, method] += 1
                else:
                    roots[key, method] += 1
                    returns[entry, parent, offset, method] += 1
                continue
            if frames:
                require(frames[-1][0] == entry and frames[-1][5:7] == [source, parent], line)
            else:
                require(source == app and event == "enter", line)
                # A constrained Object.ToString site resolves to the snapshot
                # override. All other handler calls carry their actual overload.
                if method != "060082B7" and ("InterpolatedStringHandler::" in name or
                                              name.endswith(("::Create", "::TryWrite"))):
                    site = parent, offset, token, method
                    require(site in origins, "wrong handler member or overload " + line)
                    raw[entry, parent, offset, token] += 1
                    seen.add(site)
            require(event in ("enter", "service"), line)
            if event == "enter":
                frames.append(row[:-1])
    require(not frames and seen == set(origins), "incomplete interpolation graph")
    require(not any(row[2] == "10099" for row in dispatch), "legacy interpolation dispatch")
    require(returns == Counter((r[4], r[5], r[1], r[3]) for r in dispatch if r[2] == "20000"),
            "completed dispatch mismatch")
    sites = {site[:3] for site in origins}
    require(raw == Counter((r[4], r[5], r[1], r[3]) for r in dispatch
                           if r[2] in ("28", "73") and (r[5], r[1], r[3]) in sites), "physical call site mismatch")

    n = len(INPUTS)
    for key, repeats in (("Direct", 1), ("Mutable", 2), ("Chosen", 1), ("GenericCall", 3), ("Wrapper", 1)):
        require(roots[key, "060082B5"] == roots[key, "060009B2"] ==
                calls[key, "060009B2", "060082B8"] == calls[key, "060082B8", "060082B9"] == n * repeats,
                key + " constructor, String.Create and clear")
    for key, repeats in (("Partial", 1), ("GenericWrite", 2), ("WriteWrapper", 1), ("BorrowWrite", 1), ("Overlap", 1)):
        require(roots[key, "06001A96"] == roots[key, "06001A18"] ==
                calls[key, "06001A18", "06001A17"] == n * repeats, key + " TryWrite and finish")
    for key in ("Mutable", "Borrow"):
        require(roots[key, "060082C1"] == calls[key, "060082C1", "06001E8C"] ==
                calls[key, "060082BF", "060082BD"] == 2 * n, key + " span and integer alignment")
    for key in ("Partial", "BorrowWrite", "Overlap"):
        require(roots[key, "06001A9D"] == calls[key, "06001A9D", "06001E8C"] == n,
                key + " aligned ReadOnlySpan")
    for key, count in (("Chosen", sum(x > 0 for x in INPUTS)), ("Mutable", 2 * n), ("GenericCall", n),
                       ("Wrapper", n), ("Partial", n), ("WriteWrapper", n), ("GenericWrite", n)):
        require(calls[key, "060082C6", "060037DE"] == count, key + " NumberFormatInfo.GetFormat")
    require(calls["Chosen", "060082B5", "060082C6"] == sum(x != 0 for x in INPUTS),
            "null provider must skip HasCustomFormatter")
    require(roots["SingleArgument", "060082B4"] == calls["SingleArgument", "060009B1", "060082B8"] ==
            roots["SingleArgument", "06001A95"] == roots["SingleArgument", "06001A17"] == n,
            "one-argument handler attributes")
    require(roots["Borrow", "060082B7"] == roots["Borrow", "060082B8"] ==
            roots["Shared", "060082B8"] == calls["Shared", "060082B8", "060082B9"] == n, "shared descriptor")
    require(calls["GenericCall", "060082BD", "06001662"] == calls["GenericCall", "060082BD", "060016F4"] ==
            calls["GenericWrite", "06001A99", "06001662"] == calls["GenericWrite", "06001A99", "060027E8"] ==
            2 * n and calls["GenericCall", "060082BD", "060027E8"] == 3 * n,
            "generic formatter and retry after growth")
    require(roots["WriteWrapper", "06001A99"] == sum(x >= 0 for x in INPUTS),
            "short destinations must stop appending after failure")
    print(f"PASS {len(seen)} physical sites, {sum(raw.values())} managed handler calls, no legacy dispatch")


def test(hosts, runtime, out, caller):
    expected, origins = reference(runtime, out, caller)
    images = [runtime / name for name in DEPS]
    require(all(digest(path) == DEPS[path.name] for path in images), "unexpected framework images")

    def check(label, names, *, path=caller, deps=images, status=0, message=None):
        selected = {key: expected[key] for key in sorted(names)}
        actual, raw, managed = invoke(hosts, out, label, deps, path, selected)
        for (key, x), (value, code) in actual.items():
            require(code == status and (status != 0 or value == expected[key][INPUTS.index(x)]),
                    f"{label} {key}({x}) returned {value}, status {code}")
        if status:
            require(not raw and managed.stat().st_size == 0, label + " must reject before execution")
            if message:
                log = (out / (label + ".priority_plain.log")).read_text(encoding="utf-8")
                require(log.count(message) == len(actual), label + " wrong failure origin")
        print(f"PASS {label} {len(actual)} rows per host, status {status}")
        return raw, managed

    raw, managed = check("linked", CASES)
    audit(caller, raw, managed, origins)
    check("reverse", {"Chosen", "GenericCall", "GenericWrite", "Wrapper", "WriteWrapper"}, deps=images[::-1])
    check("directions", {"UnsupportedIn", "UnsupportedOut"}, status=5,
          message="unsupported managed reference parameter contract")
    check("reset", {"UnsupportedReset"}, status=3, message="expected a writable value slot")
    check("provider", {"UnsupportedProvider"}, status=3, message="operand type mismatch")
    for name in DEPS:
        subset = ({"WriteWrapper", "BorrowWrite", "GenericWrite"} if name == "System.Memory.dll" else
                  {"Wrapper", "Mutable", "WriteWrapper", "Borrow"})
        check("without-" + name, subset, deps=[p for p in images if p.name != name], status=5)
    check("without-images", {"SingleArgument", "Chosen", "Overlap", "Shared"}, deps=[], status=5,
          message="interpolation transfer requires linked methods")

    # These serialized strings, method signatures and TypeRefs belong to
    # the deterministic Roslyn caller above. Only private copies are changed.
    original = caller.read_bytes()
    contract = "unsupported managed reference parameter contract"
    for label, key, marker, replacement, status, reason in (
            ("array-count", "Wrapper", "19 01 00 02 00 00 00 08 70 72",
             "19 01 00 FF FF FF FF 08 70 72", 5, contract),
            ("attribute-size", "Wrapper", "19 01 00 02 00 00 00 08 70 72",
             "19 01 00 02 00 00 00 80 07 72", 5, contract),
            ("attribute-name", "SingleArgument", "0D 01 00 08 70 72 6F 76 69 64 65 72 00 00",
             "0D 01 00 FF 70 72 6F 76 69 64 65 72 00 00", 5, contract),
            ("ref-kind", "Borrow", "0C 00 03 01 10 11 21 15 11 31 01 03 08",
             "0C 00 03 01 10 11 29 15 11 31 01 03 08", 3, "operand type mismatch"),
            ("ref-class", "Borrow", "0C 00 03 01 10 11 21 15 11 31 01 03 08",
             "0C 00 03 01 10 12 21 15 11 31 01 03 08", 3, "class/value type mismatch"),
            ("readonly-span", "Wrapper", "00 03 0E 12 2D 15 11 1D 01 03 10 11 21",
             "00 03 0E 12 2D 15 11 31 01 03 10 11 21", 5, "unbound string signature")):
        before, after = bytes.fromhex(marker), bytes.fromhex(replacement)
        require(original.count(before) == 1 and len(before) == len(after), label + " ambiguous blob")
        path = out / label / caller.name
        path.parent.mkdir()
        path.write_bytes(original.replace(before, after))
        check(label, {key}, path=path, status=status, message=reason)
    check("restored", {"Wrapper", "WriteWrapper", "Borrow"})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for opt in ("--hosts", "--runtime", "--out"):
        parser.add_argument(opt, type=Path, required=True)
    options = parser.parse_args()
    work, fx = options.out.resolve(), options.runtime.resolve()
    work.mkdir(parents=True)
    test(options.hosts.resolve(), fx, work, prepare(fx, work))
