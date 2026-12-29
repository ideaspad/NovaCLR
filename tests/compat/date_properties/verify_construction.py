"""Short x64 construction differential for DateOnly and TimeOnly.

python -B tests/compat/date_properties/verify_construction.py --hosts AUDIT --out NEW [--baseline Z249]
Use the SDK and packs in verify.py. The Calendar overload has a separate object receiver contract.
"""
import argparse
from collections import Counter
from pathlib import Path
import shutil

from verify import CORE, FACADE, PATCH, build, digest, require, run, separate_constructors

PUBLIC = {"System.DateOnly::.ctor", "System.TimeOnly::.ctor"}
OVERLOADS = {"06001061", "060024C1", "060024C2", "060024C3", "060024C4", "060024C5"}


def verify_sites(dll, sites, raw, legacy=False):
    requested, actual = Counter(), Counter()
    for name, method, offset, member, token, target, _, op in sites:
        requested[dll.stem + "::" + name, method, offset, member, op, token, target] += 5
    for index, row in enumerate(raw):
        if row[2] not in ("28", "73"):
            continue
        for key in requested:
            if (row[4], row[5], row[1], row[3], row[2]) != key[:5]:
                continue
            after = raw[index + 1]
            require(after[1] == row[1] and after[4:] == row[4:], "constructor dispatch site")
            if legacy:
                require(0x10000 <= int(after[2], 16) < 0x20000, "wrong prior dispatch")
            else:
                fault = key[0].split("::")[1].startswith("Invalid") or (
                    key[0].endswith("::Recover") and key[5] == "060024C5")
                require(after[2] == ("20001" if fault else "20000") and (after[3], after[0]) == key[5:],
                        "wrong public constructor or outcome")
            actual[key] += 1
    require(actual == requested, "missing constructor dispatch")


def verify_frames(dll, sites, captured):
    verify_sites(dll, sites, captured[0])
    (_, other), groups = separate_constructors(dll, captured)
    require(all(row[-1] in ("enter", "return") for row in other), "unexpected event outside constructor")
    calls = Counter((g[0][0], *g[0][2:5], *g[0][6:8]) for g in groups)
    expected = Counter()
    for name, method, offset, member, token, target, _, _ in sites:
        expected[dll.stem + "::" + name, method, offset, member, token, target] += 5
    require(calls == expected, "wrong caller, IL offset or constructor definition")
    require(Counter(g[-1][-1] for g in groups) == {"return": 45, "unwind": 20}, "wrong root outcomes")
    counts = Counter(row[-1] for g in groups for row in g)
    require(counts == {"enter": 355, "return": 293, "unwind": 62, "throw": 20, "service": 91},
            "unexpected construction events")
    helpers = Counter(row[6] for g in groups for row in g if row[-1] == "enter")
    wanted = {
        "060010B9": 15, "060010DF": 15, "06008133": 12, "0600110A": 12,
        "060010A8": 7, "060010A9": 5, "06001CD9": 34, "060010E0": 10,
        "0600105C": 10, "06001105": 10, "060024C6": 30, "060010E1": 40,
        "060010E2": 40, "060010E3": 15, "060010B5": 2, "060010B6": 3,
        "0600245E": 5, "0600245F": 5, "06002139": 5, "06002138": 5,
        "0600216B": 5, "06002142": 5,
    }
    require({token: n for token, n in helpers.items() if token not in OVERLOADS} == wanted,
            "missing managed constructor dependencies")
    services = Counter(row[6] for g in groups for row in g if row[-1] == "service")
    require(services == {"06008364": 34, "0600812F": 12, "06001F56": 20, "06000CA0": 20, "06001F58": 5},
            "wrong span or exception services")


def reject_wrong_target(hosts, dll, cases, facade, core):
    # Replace the nested DateTime constructor or the private unsigned tick
    # constructor in an isolated copy. Never pass these copies to dotnet.
    original = core.read_bytes()
    clone = dll.parent / "wrong-constructor.dll"
    try:
        for key, body, old, new in (
            ("Date", "0203040573B9100006285C1000067DEE0300042A", "73B9100006", "73AC100006"),
            ("Clock2", "020304161628E210000628C62400062A", "28C6240006", "28C5240006"),
        ):
            before = bytes.fromhex(body)
            after = before.replace(bytes.fromhex(old), bytes.fromhex(new))
            require(original.count(before) == 1 and before != after, "ambiguous constructor control")
            clone.write_bytes(original.replace(before, after))
            run(hosts, dll, "wrong-" + key, [cases[key]], [facade, clone], reject=5)
    finally:
        clone.unlink(missing_ok=True)


def verify(opts):
    dotnet, out, hosts = opts.dotnet.resolve(), opts.out.resolve(), opts.hosts.resolve()
    fx = dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH
    deps = [fx / "System.Runtime.dll", fx / "System.Private.CoreLib.dll"]
    require([digest(dep) for dep in deps] == [FACADE, CORE], "wrong Microsoft implementation")
    out.mkdir(parents=True)
    dll, cases, sites, _ = build(dotnet, out, fixture="DateConstruction", methods=12, site_count=13,
                                 public=PUBLIC, sweep=False)
    require({s[4] for s in sites} == OVERLOADS and {s[-1] for s in sites} == {"28", "73"}, "wrong constructor sites")
    require(cases["Date"].split("\t")[2:] == ["0", "3652058", "730178", "693653", "738944"], "date bounds")
    require(cases["Recover"].split("\t")[2:] == ["0", "23", "12", "1", "15"], "receiver recovery")
    require(all(int(v) < 0 for k, r in cases.items() if k.startswith("Invalid") for v in r.split("\t")[2:]),
            "reference exception data")
    if opts.baseline:
        keys = [k for k in cases if not k.startswith("Invalid") and k != "Recover"]
        old = run(opts.baseline.resolve(), dll, "old", [cases[k] for k in keys], deps)
        verify_sites(dll, [s for s in sites if s[0] in keys], old[0], legacy=True)
        require(not separate_constructors(dll, old)[1], "unexpected prior managed constructors")
        print("Z249 0 direct constructor entries for 40 normal inputs")
    verify_frames(dll, sites, run(hosts, dll, "audit", cases.values(), deps))
    reject_wrong_target(hosts, dll, cases, *deps)
    print("PASS 60 inputs, 6 constructor overloads, 65 direct entries, 45 returns, 20 unwinds")
    print("PASS constructor graphs: 355 entries, 293 returns, 62 unwinds, 20 throws, 91 services")
    print("PASS 10 wrong nested constructor targets rejected before dispatch")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dotnet", type=Path, default=Path(shutil.which("dotnet") or "dotnet"))
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--baseline", type=Path)
    verify(parser.parse_args())
