"""TASK-032/041. Linked integer ToString on concrete and constrained receivers.

python -B tests/compat/bcl_audit/integer_text_cases.py --hosts HOSTS --runtime FX --out NEW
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

# Parameter lists are (), (string), (IFormatProvider), (string, IFormatProvider).
I = ("0600165E", "0600165F", "06001660", "06001661")
U = ("060027E4", "060027E6", "060027E5", "060027E7")
L = ("060016F0", "060016F2", "060016F1", "060016F3")
W = ("06002875", "06002877", "06002876", "06002878")
DEFAULT = [I[0], U[0], L[0], W[0]]
FORMATTED = [I[3], U[3], L[3], W[3]]
SLOTS = {"060006EF": DEFAULT, "060015A7": FORMATTED}
CASES = {
    "Basic": [I[0]], "Direct": list(I), "Unsigned": list(U), "Long": list(L),
    "WideUnsigned": list(W), "Passed": [L[3]] * 4, "Constrained": DEFAULT,
    "Mixed": FORMATTED, "Mutable": [I[3], L[3]] * 2, "Nested": FORMATTED,
    "LaterSlot": FORMATTED, "DecimalPadding": [L[3]], "LargeFixed": [W[3]],
    "Custom": [L[3]], "Empty": [I[3]], "Cache": (DEFAULT + [I[0]]) * 4, "Combined": [I[3]],
}
REJECT = {"ProviderOutsideProfile"}


def prepare(runtime, out):
    root = runtime.parents[2]
    pack = root / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    tool = root / "dotnet.exe"
    caller = out / "Text.dll"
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
                ((method in SLOTS and prefix.startswith("1B")) or
                 (method in I + U + L + W and prefix == "-")), line)
        origins[site] = name, method, prefix
    require(Counter(row[0] for row in origins.values()) == Counter({
        "Basic": 1, "Direct": 4, "Unsigned": 4, "Long": 4, "WideUnsigned": 4, "Concrete": 1,
        "Default": 1, "Render": 1, "Print": 1, "Later": 1, "Identity": 2, "Cache": 4,
    }), "unexpected Roslyn ToString sites")
    return expected, origins


def audit(caller, dispatch, managed, origins):
    app = digest(caller)
    frames, seen, services = [], set(), Counter()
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
                if site in origins or method in I + U + L + W:
                    require(site in origins, line)
                    selected = origins[site][1]
                    require(method in SLOTS.get(selected, [selected]), line)
                    seen.add(site)
                    paths[key].append(method)
                    op = "6F" if selected in SLOTS else "28"
                    raw[entry, parent, offset, op, token] += 1
            require(event in ("enter", "service"), line)
            if event == "enter":
                frames.append(row[:-1])
            else:
                services[key, parent, method] += 1
    require(not frames and seen == set(origins), "incomplete ToString graph")
    require(returns == Counter((r[4], r[5], r[1], r[3]) for r in dispatch if r[2] == "20000"),
            "completed dispatch mismatch")
    require(raw == Counter((r[4], r[5], r[1], r[2], r[3]) for r in dispatch
                           if (r[5], r[1], r[3]) in origins), "physical ToString site mismatch")
    require(not any(r[2] in ("100E5", "10099") for r in dispatch), "legacy scalar or handler dispatch")
    n = len(INPUTS)
    for key, expected in CASES.items():
        require(paths[key] == expected * n, key + " wrong closed integer receiver order")
        bodies = Counter(expected)
        bodies[I[3]] += bodies[I[1]]
        for group, targets in (
                (I, ("06001AFE", I[3], "06001AF1", "06001AF1")),
                (U, ("06001B0D", "06001AF3", "06001B0D", "06001AF3")),
                (L, ("06001B14", "06001AF5", "06001AF5", "06001AF5")),
                (W, ("06001B20", "06001AF7", "06001B20", "06001AF7"))):
            for owner, target in zip(group, targets):
                require(calls[key, owner, target] == n * bodies[owner], key + " missing integer forwarding")
        require(calls[key, "06000966", "06008170"] == services[key, "06000966", "06000965"],
                key + " incorrect String allocation boundary")
    require(services["Basic", "06000966", "06000965"] == n, "missing String.FastAllocateString")
    require(calls["Cache", "06001B0E", "06001B7F"] == 2 * n + 1, "small integer cache identity lost")
    require(calls["Combined", "06001662", "06001AF2"] == 2 * n,
            "TryFormat and interpolation should reach the same integer implementation")
    require(services["LargeFixed", "06001CE8", "060009AE"] == n, "missing ReadOnlySpan<char> copy")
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
    check("reverse", {"Mixed", "Nested", "Combined", "Unsigned", "Cache", "LargeFixed"}, deps=images[::-1])
    check("provider", REJECT, status=5, message="unsupported interface format provider")
    omitted = {"Mixed", "LaterSlot", "Nested", "Constrained"}
    for name in ("System.Runtime.dll", "System.Private.CoreLib.dll"):
        check("without-" + name, omitted, deps=[p for p in images if p.name != name], status=5,
              message="missing constrained integer formatter")
    check("without-images", {"Constrained", "LaterSlot"}, deps=[], status=5,
          message="unsupported constrained builtin")
    check("provider-without-images", {"Direct", "Passed", "Mixed", "Nested"}, deps=[], status=3,
          message="operand type mismatch")
    raw, managed = check("unregistered", {"Basic"}, deps=[])
    require(sum(r[2] == "100E5" for r in raw) == len(INPUTS) and not managed.stat().st_size,
            "unregistered parameterless call changed")

    # Mutate the physical prefix or its member in a private image. The
    # first Later call closes two different generic variables over Int32.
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
            ("member", later, later[:-4] + site("Basic"), "invalid constrained builtin call")):
        require(original.count(marker) == 1 and len(marker) == len(replacement), label + " ambiguous marker")
        path = out / label / caller.name
        path.parent.mkdir()
        path.write_bytes(original.replace(marker, replacement))
        check(label, {"LaterSlot"}, path=path, status=3, message=reason)

    # Keep the numerical oracle small. Only NovaCLR receives a precision
    # exceeding the 16 MiB managed string budget, before any suffix write.
    marker, replacement = (item.encode("utf-16le") for item in ("D0000600", "D9000000"))
    require(original.count(marker) == 1 and len(marker) == len(replacement), "ambiguous decimal literal")
    path = out / "budget" / caller.name
    path.parent.mkdir()
    path.write_bytes(original.replace(marker, replacement))
    actual, raw, managed = invoke(hosts, out, "budget", images, path, {"DecimalPadding": expected["DecimalPadding"]})
    log = (out / "budget.priority_plain.log").read_text(encoding="utf-8")
    require(all(code == 7 for _, code in actual.values()) and
            log.count("typed string budget exhausted") == len(INPUTS), "missing string allocation bound")
    events = [line.split("\t") for line in managed.read_text(encoding="utf-8").splitlines()]
    require(sum(e[2] == "06000966" and e[6] == "06000965" and e[-1] == "service"
                for e in events) == len(INPUTS), "missing rejected allocation")
    require(not any(r[2] == "20000" and r[3] == L[3] for r in raw), "rejected allocation escaped")
    print(f"PASS budget {len(INPUTS)} rows per host, status 7")
    check("restored", {"Constrained", "LaterSlot", "Mixed", "DecimalPadding"})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for opt in ("--hosts", "--runtime", "--out"):
        parser.add_argument(opt, type=Path, required=True)
    options = parser.parse_args()
    work, fx = options.out.resolve(), options.runtime.resolve()
    work.mkdir(parents=True)
    test(options.hosts.resolve(), fx, work, prepare(fx, work))
