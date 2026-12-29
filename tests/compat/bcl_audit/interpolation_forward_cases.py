"""TASK-032/041. Closed interpolation calls through caller type and method parameters.

python -B tests/compat/bcl_audit/interpolation_forward_cases.py --hosts HOSTS --runtime FX --out NEW
Use the .NET 10.0.14 reference only for answers and actual MethodSpec locations.
Only the NovaCLR hosts run the isolated negative variants.
"""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

from decimal_cases import CORE, INPUTS, digest, invoke
from interpolation_span_cases import DEPS
from migration import require

FORWARD = {"Text": 1, "Signed": 1, "Unsigned": 1, "Wide": 1, "WideUnsigned": 1,
           "Mixed": 5, "Narrow": 2, "Symbol": 2}
CASES = set(FORWARD) | {"Direct", "Seeded", "Explicit", "Nested", "LaterSlot", "Write"}
REJECT = {"UnsupportedObject", "UnsupportedFloat"}


def prepare(runtime, out):
    root = runtime.parents[2]
    pack = root / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    tool = root / "dotnet.exe"
    caller = out / "Forward.dll"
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
    # Join by physical MethodDef, IL offset, MethodSpec and target MethodDef.
    origins = {}
    for line in sites:
        parent, offset, token, method, name, arg = line.split("\t")
        key = parent, offset, token, method
        require(token.startswith("2B") and key not in origins, line)
        origins[key] = name, arg
    require(Counter(origins.values()) == Counter(
        [(name, arg) for name in ("Direct", "Seeded") for arg in
         ("System.Int32", "System.UInt32", "System.Int64", "System.String")] +
        [("Forward", "!!0")] * 4 + [("Manual", "!!0"), ("Try", "!!0")] * 2 +
        [("Second", "!!0"), ("Second", "!!1"), ("Emit", "!0"), ("Emit", "!!0")]),
        "unexpected Roslyn specialization sites")
    return expected, origins


def audit(caller, dispatch, managed, origins):
    app = digest(caller)
    frames, seen, mixed = [], set(), []
    calls, roots, raw, returns = Counter(), Counter(), Counter(), Counter()
    for line in managed.read_text().splitlines():
        row = line.split("\t")
        require(len(row) == 9, line)
        entry, source, parent, offset, token, target, method, name, event = row
        key = entry.split("::")[-1]
        require(key in CASES and source in (app, CORE) and target == CORE, line)
        if event == "return":
            require(frames and frames.pop() == row[:-1], line)
            if frames:
                calls[key, parent, method] += 1
                if key == "Mixed" and parent in {"060082BC", "060082BD"} and method in {
                        "06001662", "060027E8", "060016F4", "060009C5"}:
                    mixed.append(method)
            else:
                roots[key, method] += 1
                returns[entry, parent, offset, method] += 1
            continue
        if frames:
            require(frames[-1][0] == entry and frames[-1][5:7] == [source, parent], line)
        else:
            require(source == app and event == "enter", line)
            if name.endswith("::AppendFormatted"):
                site = parent, offset, token, method
                require(site in origins, "wrong MethodSpec or overload " + line)
                raw[entry, parent, offset, token] += 1
                seen.add(site)
        require(event == "enter" or event == "service", line)
        if event == "enter":
            frames.append(row[:-1])
    require(not frames and seen == set(origins), "incomplete interpolation graph")
    require(not any(row[2] == "10099" for row in dispatch), "native interpolation dispatch")
    require(returns == Counter((r[4], r[5], r[1], r[3]) for r in dispatch if r[2] == "20000"),
            "completed dispatch mismatch")
    sites = {site[:3] for site in origins}
    require(raw == Counter((r[4], r[5], r[1], r[3]) for r in dispatch
                           if r[2] == "28" and (r[5], r[1], r[3]) in sites), "physical MethodSpec mismatch")

    n = len(INPUTS)
    for key, repeats in FORWARD.items():
        total = repeats * n
        for variant in "CDEF":
            require(roots[key, "060082B" + variant] == total, key + " overload " + variant)
        require(roots[key, "060009B1"] == calls[key, "060009B1", "060082B8"] ==
                calls[key, "060082B8", "060082B9"] == total, key + " String.Create and clear")
        require(calls[key, "060082BE", "060082BC"] == calls[key, "060082BF", "060082BD"] ==
                calls[key, "060082BE", "060082C8"] == calls[key, "060082BF", "060082C8"] == total,
                key + " format and alignment forwarding")
    for key, target, formatter, repeats in (
            ("Signed", "06001662", "06001AF2", 1), ("Unsigned", "060027E8", "06001AF4", 1),
            ("Wide", "060016F4", "06001AF6", 1), ("WideUnsigned", "06002879", "06001AF8", 1),
            ("Mixed", "06001662", "06001AF2", 1), ("Mixed", "060027E8", "06001AF4", 2),
            ("Mixed", "060016F4", "06001AF6", 1)):
        require(calls[key, "060082BC", target] == calls[key, "060082BD", target] == 2 * n * repeats and
                calls[key, target, formatter] == 4 * n * repeats, key + " wrong closed formatter " + target)
    for key in ("Text", "Mixed"):
        require(calls[key, "060082BC", "060009C5"] == calls[key, "060082BD", "060009C5"] ==
                2 * sum(x != 0 for x in INPUTS), key + " nullable String.ToString")
    require(roots["Seeded", "060009B2"] == calls["Seeded", "060009B2", "060082B8"] == n,
            "caller-buffer String.Create")
    # Render UInt32, Int32, String and Int64 in the same Forward<T> body.
    # The final Relay call returns to the original UInt32 specialization.
    sequence = []
    for x in INPUTS:
        order = ["060027E8", "06001662"] + (["060009C5"] if x else []) + ["060016F4", "060027E8"]
        sequence.extend(method for method in order for _ in range(4))
    require(mixed == sequence, "wrong specialization order for a shared MethodSpec")
    for key, targets in (("Narrow", ("06001D04", "06002757")), ("Symbol", ("06000D57", "06000E23"))):
        for target in targets:
            require(calls[key, "060082BC", target] == calls[key, "060082BD", target] == 2 * n,
                    key + " normalized scalar lost its original type")
    require(calls["Nested", "060082BD", "060009C5"] == sum(x >= 0 for x in INPUTS) and
            calls["Nested", "060082BD", "06001662"] == calls["Nested", "060082BD", "060027E8"] ==
            calls["Nested", "060082BD", "060016F4"] == n, "type and method variables alias")
    require(calls["LaterSlot", "060082BC", "060009C5"] ==
            calls["LaterSlot", "060082BD", "060016F4"] == n, "second method argument scope")
    signed, unsigned = n + sum(x != 0 for x in INPUTS), n + sum(x >= 0 for x in INPUTS)
    require(roots["Write", "06001A18"] == 2 * n and
            calls["Write", "06001A9B", "06001A99"] == signed + unsigned and
            calls["Write", "06001A99", "06001662"] == signed and
            calls["Write", "06001A99", "060027E8"] == unsigned, "short writes must stop at the first failure")
    print(f"PASS {len(seen)} MethodSpec sites, {sum(raw.values())} managed appends, no legacy dispatch")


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
    check("reverse", {"Mixed", "Signed", "Text", "Write"}, deps=list(reversed(images)))
    check("unsupported", REJECT, status=5, message="unresolved generic dependency")
    for name in ("System.Private.CoreLib.dll", "System.Runtime.dll", "System.Memory.dll"):
        subset = {"Write"} if name == "System.Memory.dll" else {"Mixed", "Text", "Write"}
        check("without-" + name, subset, deps=[p for p in images if p.name != name], status=5)

    # Change only the test caller. A valid but different scope selects !!0
    # instead of !0 in Pair<T>.Emit<U>, so its actual String fails verification.
    original = caller.read_bytes()
    for label, key, marker, replacement, status, reason in (
            ("method-range", "Signed", "04 0A 01 1E 00", "04 0A 01 1E 02", 3, "generic variable outside caller scope"),
            ("type-range", "Nested", "04 0A 01 13 00", "04 0A 01 13 01", 3, "generic variable outside caller scope"),
            ("scope", "Nested", "04 0A 01 13 00", "04 0A 01 1E 00", 3, "operand type mismatch"),
            ("signature", "Signed", "08 30 01 03 01 1E 00 08 0E", "08 30 01 03 01 1E 00 08 08",
             5, "unresolved generic dependency")):
        before, after = bytes.fromhex(marker), bytes.fromhex(replacement)
        require(original.count(before) == 1 and len(before) == len(after), label + " ambiguous blob")
        path = out / label / caller.name
        path.parent.mkdir()
        path.write_bytes(original.replace(before, after))
        check(label, {key}, path=path, status=status, message=reason)
    check("restored", {"Signed", "Nested"})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for opt in ("--hosts", "--runtime", "--out"):
        parser.add_argument(opt, type=Path, required=True)
    options = parser.parse_args()
    work, fx = options.out.resolve(), options.runtime.resolve()
    work.mkdir(parents=True)
    test(options.hosts.resolve(), fx, work, prepare(fx, work))
