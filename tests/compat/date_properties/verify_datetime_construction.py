"""TASK-042. Public DateTime constructors that need no leap-second platform probe.

python -B tests/compat/date_properties/verify_datetime_construction.py --hosts HOSTS --out NEW
Use the x64 SDK and 10.0.14 packs pinned by verify.py. Both hosts must pass.
An optional --baseline accepts the pre-migration audit host directory.
"""
import argparse
from collections import Counter
from pathlib import Path
import shutil

from verify import CORE, FACADE, PATCH, build, digest, require, run, separate_constructors

CTOR = "System.DateTime::.ctor"
OVERLOADS = {"060010AC", "060010AF", "060010B0", "060010B1", "060010B9"}


def check_dispatch(dll, sites, raw, legacy=False):
    requested, observed = Counter(), Counter()
    for name, method, offset, member, token, target, _, op in sites:
        requested[dll.stem + "::" + name, method, offset, member, op, token, target] += 5
    for index, call in enumerate(raw):
        if call[2] not in ("28", "73"):
            continue
        for key in requested:
            if (call[4], call[5], call[1], call[3], call[2]) != key[:5]:
                continue
            observed[key] += 1
            after = raw[index + 1]
            require(after[1] == call[1] and after[4:] == call[4:], "constructor dispatch site")
            if legacy:
                require(0x10000 <= int(after[2], 16) < 0x20000, "unexpected baseline dispatch")
                continue
            failed = "::Invalid" in key[0] or (key[0].endswith("::Recover") and key[5] == "060010B1")
            require(after[2] == ("20001" if failed else "20000") and (after[3], after[0]) == key[5:],
                    "wrong constructor result or target")
    require(observed == requested, "missing or duplicate constructor dispatch")


def check_frames(dll, sites, captured):
    check_dispatch(dll, sites, captured[0])
    (_, outside), groups = separate_constructors(dll, captured)
    require(all(row[-1] in ("enter", "return") for row in outside), "unexpected unrelated event")
    setup = [group for group in groups if group[0][7] != CTOR]
    require([group[0][6] for group in setup] == ["06001061", "060024C4"] * 5 and
            all(group[0][0].endswith("::FromComponents") and group[-1][-1] == "return" for group in setup),
            "DateOnly/TimeOnly preparation")
    roots = [group for group in groups if group[0][7] == CTOR]
    expected = Counter()
    for name, method, offset, member, token, target, _, _ in sites:
        expected[dll.stem + "::" + name, method, offset, member, token, target] += 5
    require(Counter((g[0][0], *g[0][2:5], *g[0][6:8]) for g in roots) == expected,
            "incorrect DateTime method, IL site or implementation")
    require(Counter(g[-1][-1] for g in roots) == {"return": 50, "unwind": 25}, "constructor outcomes")
    results = Counter(e[-1] for g in roots for e in g)
    require(results == {"enter": 235, "return": 180, "unwind": 55, "throw": 25, "service": 73},
            "unexpected constructor event counts")
    # DateTimeKind validation must run before touching a split value. The
    # signed tick constructor must check ticks before checking the enum.
    throws = {"InvalidSigned": "060010B3", "InvalidTicks": "060010B3", "InvalidKind": "060010B4",
              "InvalidCalendar": "0600245E", "Recover": "060010B4"}
    for group in roots:
        name = group[0][0].split("::")[1]
        success = group[-1][-1] == "return"
        origins = [row[6] for row in group if row[-1] == "throw"]
        require(origins == ([] if success else [throws[name]]), "validation order or exception origin")
        if group[0][6] in ("060010B0", "060010B1"):
            calls = [e[6] for e in group[1:] if e[-1] == "enter"]
            require(calls == (["06001069", "060024CD"] if success else ["060010B4", "060020A8"]),
                    "wrong DateOnly/TimeOnly access order")
    helpers = Counter(e[6] for g in roots for e in g[1:] if e[-1] == "enter")
    require(helpers == {"06001069": 30, "060024CD": 30, "060010DF": 10, "060010B3": 10, "060010B4": 10,
                        "06002141": 10, "060020A8": 10, "0600245E": 5, "06002139": 5, "06008133": 6,
                        "0600110A": 6, "060010A8": 3, "060010A9": 3, "060010E0": 5, "06001CD9": 17},
            "DateTime constructor managed dependencies")
    services = Counter(e[6] for g in roots for e in g if e[-1] == "service")
    require(services == {"06008364": 17, "0600812F": 6, "06001F56": 25, "06000CA0": 15, "06000C8A": 10},
            "unexpected exception, resource or span service")


def controls(hosts, dll, cases, sites, facade, core):
    # Replace one signature or one instruction at a time, only on private
    # copies supplied to the NovaCLR host. The oracle never sees altered IL.
    named = {s[0]: bytes.fromhex(s[6]) for s in sites}
    pair, tagged = named["Split"], named["TaggedTicks"]
    require(len(pair) == 7 and len(tagged) == 6 and pair[3] == pair[5] == tagged[4] == 0x11,
            "unexpected TypeRef widths")
    split = bytes.fromhex("020F0128691000066A2100C0692AC90000005A0F0228CD240006587DF50300042A")
    ticks = bytes.fromhex("0321FF3F37F47528CA2B360528B310000602037DF50300042A")
    for label, name, source, before, after, status in (
        ("bad-kind", "TaggedTicks", dll, tagged, tagged[:4] + pair[3:5], 5),
        ("swapped", "Split", dll, pair, pair[:3] + pair[5:] + pair[3:5], 5),
        ("borrow-this", "Split", core, split, split.replace(bytes([15, 1]), bytes([15, 0])), 5),
        ("wrong-arg", "Split", core, split, split.replace(bytes([15, 2]), bytes([15, 1])), 3),
        ("wrong-store", "SignedTicks", core, ticks,
         ticks.replace(bytes.fromhex("7DF5030004"), bytes.fromhex("7DCF060004")), 5),
    ):
        image = source.read_bytes()
        if source == dll:
            before = bytes([len(before)]) + before
            after = bytes([len(after)]) + after
        require(len(before) == len(after) and before != after and image.count(before) == 1,
                "ambiguous control " + label)
        clone = dll.parent / (label + ".dll")
        try:
            clone.write_bytes(image.replace(before, after))
            target = clone if source == dll else dll
            run(hosts, target, label, [cases[name]], [facade, clone if source == core else core], reject=status)
        finally:
            clone.unlink(missing_ok=True)


def verify(opts):
    dotnet, out, hosts = opts.dotnet.resolve(), opts.out.resolve(), opts.hosts.resolve()
    fx = dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH
    deps = [fx / "System.Runtime.dll", fx / "System.Private.CoreLib.dll"]
    require([digest(p) for p in deps] == [FACADE, CORE], "wrong Microsoft implementation")
    out.mkdir(parents=True)
    dll, cases, sites, _ = build(dotnet, out, fixture="DateTimeConstruction", methods=14,
                                 site_count=15, public={CTOR}, sweep=False)
    require({s[4] for s in sites} == OVERLOADS and {s[7] for s in sites} == {"28", "73"},
            "wrong constructor set or call shape")
    require(all(row.split("\t")[2:] == ["-1"] * 5 for name, row in cases.items() if name.startswith("Invalid")),
            "reference exception type, message or parameter mismatch")
    require(cases["Recover"].split("\t")[2:] == cases["TaggedTicks"].split("\t")[2:],
            "failed construction changed the prior value")
    keys = ("SignedTicks", "Split", "CalendarParts")
    subset = [cases[key] for key in keys]
    if opts.baseline:
        old = run(opts.baseline.resolve(), dll, "before", subset, deps)
        check_dispatch(dll, [site for site in sites if site[0] in keys], old[0], legacy=True)
        require(not separate_constructors(dll, old)[1], "unexpected baseline managed entry")
        print("PASS 15 baseline constructor dispatches, 0 managed constructor entries")
    run(hosts, dll, "plain", cases.values(), deps, plain=True)
    audit = run(hosts, dll, "audit", cases.values(), deps)
    check_frames(dll, sites, audit)
    print("PASS 70 inputs, 5 DateTime overloads, 75 direct entries, 50 returns and 25 unwinds")
    print("PASS DateTime graphs with 235 entries, 180 returns, 55 unwinds, 25 throws and 73 services")
    run(hosts, dll, "missing", subset, deps[:1], reject=5)
    run(hosts, dll, "duplicate", subset, [*deps, deps[1]], reject=5)
    controls(hosts, dll, cases, sites, *deps)
    require([digest(p) for p in deps] == [FACADE, CORE], "untouched input required")
    recovery = run(hosts, dll, "recovery", cases.values(), deps[::-1])
    check_frames(dll, sites, recovery)
    require(recovery == audit, "reverse loading changed dispatch or frame sequence")
    print("PASS 55 pre-dispatch rejections and reverse-order recovery")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dotnet", type=Path, default=Path(shutil.which("dotnet") or "dotnet"))
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--baseline", type=Path)
    verify(parser.parse_args())
