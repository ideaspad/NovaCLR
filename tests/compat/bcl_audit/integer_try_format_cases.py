"""TASK-032/041. Linked integer TryFormat on concrete and constrained receivers.

python -B tests/compat/bcl_audit/integer_try_format_cases.py --hosts HOSTS --runtime FX --out NEW
Reference output and physical call sites come from Roslyn on .NET 10.0.14.
Only the two NovaCLR hosts receive the altered caller images.
"""
import argparse
from collections import Counter, defaultdict
from pathlib import Path
import subprocess

from decimal_cases import CORE, INPUTS, digest, invoke
from interpolation_span_cases import DEPS
from migration import require

I4, U4, I8, U8 = "06001662", "060027E8", "060016F4", "06002879"
INTERFACE = "060018D5"
CASES = {
    "Plain": [I4], "Direct": [I4], "DirectWide": [I8], "Passed": [I8],
    "Signed": [I4], "Wide": [I8], "Mixed": [I4, U4, I8, U8, I4],
    "Short": [I4, I8], "Empty": [I4], "Overlap": [I8], "Nested": [I4, I8],
    "SecondSlot": [I4, I8], "Big": [I8], "Combined": [I4], "Unsigned": [U4, U8],
    "Output": [I8, I8], "SameWidth": [I4, U4], "GenericOutput": [I4, I8],
}
REJECT = {"UnsupportedFloat", "UnsupportedShort", "UnsupportedProvider"}


def prepare(runtime, out):
    root = runtime.parents[2]
    pack = root / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    tool = root / "dotnet.exe"
    caller = out / "TryFormat.dll"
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
    require(set(expected) == set(CASES) | REJECT and len(rows) == len(expected) and
            all(row[0] == "Entry" and len(row) == 2 + len(INPUTS) for row in rows), "bad reference rows")
    origins = {}
    for line in sites:
        parent, offset, token, method, name, prefix = line.split("\t")
        site = parent, offset, token
        require(token.startswith("0A") and site not in origins and
                ((method == INTERFACE and prefix.startswith("1B")) or
                 (method in (I4, U4, I8, U8) and prefix == "-")), line)
        origins[site] = name, method, prefix
    require(Counter(row[0] for row in origins.values()) == Counter([
        "Plain", "Direct", "DirectWide", "Concrete", "Render", "Print", "Later",
        "Unsigned", "Unsigned", "Fill", "Write"]), "unexpected Roslyn TryFormat sites")
    return expected, origins


def audit(caller, dispatch, managed, origins):
    app = digest(caller)
    frames, seen = [], set()
    paths, calls, raw, returns = defaultdict(list), Counter(), Counter(), Counter()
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
                    returns[entry, parent, offset, method] += 1
                continue
            if frames:
                require(frames[-1][0] == entry and frames[-1][5:7] == [source, parent], line)
            else:
                require(source == app and event == "enter", line)
                site = parent, offset, token
                if site in origins or method in (I4, U4, I8, U8):
                    require(site in origins and origins[site][1] in (method, INTERFACE), line)
                    seen.add(site)
                    paths[key].append(method)
                    op = "6F" if origins[site][1] == INTERFACE else "28"
                    raw[entry, parent, offset, op, token] += 1
            require(event in ("enter", "service"), line)
            if event == "enter":
                frames.append(row[:-1])
    require(not frames and seen == set(origins), "incomplete TryFormat graph")
    require(returns == Counter((r[4], r[5], r[1], r[3]) for r in dispatch if r[2] == "20000"),
            "completed dispatch mismatch")
    require(raw == Counter((r[4], r[5], r[1], r[2], r[3]) for r in dispatch
                           if (r[5], r[1], r[3]) in origins), "physical TryFormat site mismatch")
    require(not any(r[2] in ("100E5", "10099") for r in dispatch), "legacy scalar or handler dispatch")
    n = len(INPUTS)
    for key, expected in CASES.items():
        require(paths[key] == expected * n, key + " wrong closed integer receiver order")
        for owner, target in ((I4, "06001AF2"), (U4, "06001AF4"), (I8, "06001AF6"), (U8, "06001AF8")):
            nested = int(key == "Combined" and owner in (I4, I8))
            require(calls[key, owner, target] == n * (expected.count(owner) + nested),
                    key + " missing System.Number TryFormat body")
    require(calls["Combined", "06001A99", I4] == calls["Combined", "06001A99", I8] == n,
            "TryWrite handler did not use the same integer implementations")
    print(f"PASS {len(seen)} physical sites, {sum(raw.values())} linked integer calls, no legacy dispatch")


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
    check("reverse", {"Mixed", "Nested", "Combined", "Unsigned", "Output", "GenericOutput"}, deps=images[::-1])
    check("unsupported", REJECT - {"UnsupportedProvider"}, status=5, message="unsupported constrained builtin")
    # DateTimeFormatInfo implements IFormatProvider but its representation is not
    # accepted by the numeric graph. Reject before entering either formatter.
    check("provider", {"UnsupportedProvider"}, status=5, message="unsupported interface format provider")
    for name in ("System.Runtime.dll", "System.Private.CoreLib.dll"):
        check("without-" + name, {"Signed", "Wide", "Nested", "SameWidth"},
              deps=[p for p in images if p.name != name], status=5)
    check("without-images", {"Signed", "SameWidth", "Nested"}, deps=[], status=5,
          message="missing constrained integer formatter")
    check("provider-without-images", {"Direct", "Passed", "Output"}, deps=[], status=3,
          message="operand type mismatch")
    raw, managed = check("unregistered", {"Plain"}, deps=[])
    require(sum(r[2] == "100E5" for r in raw) == len(INPUTS) and not managed.stat().st_size,
            "unregistered null-provider call changed")

    # Rebind only Later's physical prefix in the private caller. The two type
    # variables in SameWidth occupy identical stack slots after normalization.
    original = caller.read_bytes()

    def token(value):
        return int(value, 16).to_bytes(4, "little")

    def site(name):
        ((_, _, member), (_, _, prefix)), = [x for x in origins.items() if x[1][0] == name]
        return token(member) if prefix == "-" else b"\xfe\x16" + token(prefix) + b"\x6f" + token(member)

    later = site("Later")
    for label, marker, replacement, reason in (
            ("slot", later, site("Render"), "invalid integer formatting receiver"),
            ("owner", later, site("Print"), "generic variable outside caller scope"),
            ("arity", b"\x02\x1e\x01", b"\x02\x1e\x02", "generic variable outside caller scope"),
            ("member", later, later[:-4] + site("Direct"), "invalid constrained builtin call")):
        require(original.count(marker) == 1 and len(marker) == len(replacement), label + " ambiguous marker")
        path = out / label / caller.name
        path.parent.mkdir()
        path.write_bytes(original.replace(marker, replacement))
        check(label, {"SameWidth"}, path=path, status=3, message=reason)
    check("restored", {"SecondSlot", "SameWidth", "Mixed"})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for opt in ("--hosts", "--runtime", "--out"):
        parser.add_argument(opt, type=Path, required=True)
    options = parser.parse_args()
    work, fx = options.out.resolve(), options.runtime.resolve()
    work.mkdir(parents=True)
    test(options.hosts.resolve(), fx, work, prepare(fx, work))
