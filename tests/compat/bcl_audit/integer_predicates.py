"""Check the fixed-width integer predicate migration on Windows x64 .NET 10.0.14.

python -B tests/compat/bcl_audit/integer_predicates.py --hosts HOSTS --runtime FX --out NEW
Add --pow2 for the eight IsPow2 wrappers and their four BitOperations implementations.
Use --phase baseline or prefer with the corresponding build before removing the bindings.
"""
import argparse
from collections import defaultdict
from pathlib import Path
import subprocess

from decimal_cases import CORE, INPUTS, PROJECT, answers, digest, invoke
from external_cases import build
from float_cases import ORACLE
from migration import require
from scalar_cases import framework


# CoreLib MethodDefs by ECMA-335 argument tag. Unsigned types expose the parity pair.
OPS = ("IsEvenInteger", "IsOddInteger", "IsNegative", "IsPositive")
TYPES = {
    "SByte":  ("06001D57", "06001D60", "06001D5D", "06001D61"),
    "Byte":   ("06000DD9", "06000DE2"),
    "Int16":  ("06001623", "0600162C", "06001629", "0600162D"),
    "UInt16": ("060027AA", "060027B3"),
    "Int32":  ("060016B5", "060016BE", "060016BB", "060016BF"),
    "UInt32": ("0600283B", "06002844"),
    "Int64":  ("06001747", "06001750", "0600174D", "06001751"),
    "UInt64": ("060028CC", "060028D5"),
}


# Wrapper MethodDef and the exact nested BitOperations overload in the locked CoreLib.
POWER = {
    "SByte":  ("06001D30", "06002CEC"),
    "Byte":   ("06000DB2", "06002CED"),
    "Int16":  ("060015FC", "06002CEC"),
    "UInt16": ("06002783", "06002CED"),
    "Int32":  ("0600168E", "06002CEC"),
    "UInt32": ("06002814", "06002CED"),
    "Int64":  ("06001720", "06002CEE"),
    "UInt64": ("060028A5", "06002CEF"),
}


def prepare(out, pow2=False):
    methods, checks, targets = [], [], {}
    for tag, (kind, tokens) in enumerate(TYPES.items(), 4):
        width = 8 << ((tag - 4) // 2)
        if pow2:
            tokens = (POWER[kind][0],)
        for index, token in enumerate(tokens):
            op = "IsPow2" if pow2 else OPS[index]
            legacy = 0x2F if pow2 else 59 + index
            name = f"{kind}_{op}"
            call = f"{kind}.{op}"
            arg = f"unchecked(({kind})x)"
            # Toggle the sign bit to reach the high end even for 64-bit parameters.
            high = f"unchecked(({kind})((ulong)x ^ (1UL << {width - 1})))"
            body = f"({call}({arg}) ? 1 : 0) | ({call}({high}) ? 2 : 0)"
            if pow2:
                # Exercise a representable high power and its immediate neighbours.
                near = f"unchecked(({kind})((ulong)x + (1UL << {width - 2})))"
                body += f" | ({call}({near}) ? 4 : 0)"
            methods.append(f"public static int {name}(int x) => {body};")
            checks.append(f"Row(nameof({name}), {name});")
            targets[name] = (token, f"System.{kind}::{op}", f"000102{tag:02X}", f"0000{legacy:02X}{tag:02X}")

    code = "\n".join(["using System;", "public static class Entry {", *methods, ORACLE, *checks, "}}"])
    caller = build(out / "caller", "IntegerPredicates", code, "<OutputType>Exe</OutputType>" + PROJECT)
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                          cwd=out, capture_output=True, check=True, timeout=90)
    (out / "oracle.tsv").write_bytes(proc.stdout)
    path, *metadata = proc.stderr.decode("utf8").splitlines()
    require(digest(Path(path)) == CORE, "oracle CoreLib drift")
    (out / "sites.tsv").write_text("\n".join(metadata) + "\n", encoding="ascii")
    sites = defaultdict(list)
    for line in metadata:
        key, *fields = line.split("\t")
        sites[key].append(fields)
    data = [line.split("\t") for line in proc.stdout.decode("ascii").splitlines()]
    require([row[:2] for row in data] == [["Entry", n] for n in targets] and len(data) == (8 if pow2 else 24), "inventory")
    rows = {row[1]: list(map(int, row[2:])) for row in data}
    require(set(sites) == set(targets), "callers")
    for name, target in targets.items():
        require(len(rows[name]) == len(INPUTS), name + " input count")
        count = 3 if pow2 else 2
        require(len(sites[name]) == len({s[1] for s in sites[name]}) == count and
                all(tuple(site[3:]) == target[:3] for site in sites[name]),
                name + " wrong owner, token, signature or repeated call site")
    return caller, rows, sites, targets


def witness(name, sites, caller, legacy, route):
    entry = "Entry::" + name
    dispatch, events = [], []
    if route == "reject":
        return dispatch, events
    for method, il, raw, token, owner, _ in sites:
        dispatch.append([entry, il, "28", raw, entry, method])
        if route == "legacy":
            # The Int32 wrapper had a second, higher-priority IR intrinsic.
            if name == "Int32_IsPow2":
                dispatch.append([entry, il, "10003", "0000000D", entry, method])
            else:
                dispatch.append([entry, il, "100E5", legacy, entry, method])
        else:
            dispatch.append([owner, il, "20000", token, entry, method])
            frame = [entry, caller, method, il, raw, CORE, token, owner]
            events.append(frame + ["enter"])
            if name.endswith("_IsPow2"):
                child = POWER[name.split("_")[0]][1]
                nested = [entry, CORE, token, "IL_0001", child, CORE, child, "System.Numerics.BitOperations::IsPow2"]
                events.extend([nested + ["enter"], nested + ["return"]])
            events.append(frame + ["return"])
    return dispatch * len(INPUTS), events * len(INPUTS)


def verify(hosts, runtime, out, phase, pow2=False):
    fx = framework(runtime)
    out.mkdir(parents=True)
    caller, rows, sites, targets = prepare(out, pow2)
    paths = [hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe", *fx, caller,
             out / "oracle.tsv", out / "sites.tsv", Path(__file__)]
    hashes = {p: digest(p) for p in paths}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p}\n" for p, h in hashes.items()), encoding="utf8")
    route = "legacy" if phase == "baseline" else "managed"
    missing = "reject" if phase == "removed" else "legacy"
    summary = ["phase\tgroup\troute\trows\tdispatch\tmanaged"]
    for label, images, mode in [("full", fx, route), ("empty", [], missing), ("core", fx[1:], missing),
                                ("facade", fx[:1], "legacy" if phase == "baseline" else "reject")]:
        actual, dispatch, managed = invoke(hosts, out, label, images, caller, rows)
        events = [line.split("\t") for line in managed.read_text(encoding="ascii").splitlines()]
        expected_dispatch, expected_events = [], []
        for name, values in rows.items():
            require([actual[name, x] for x in INPUTS] == answers(name, values, mode),
                    f"{label}/{name} wrong status, output or sentinel")
            calls, frames = witness(name, sites[name], hashes[caller], targets[name][3], mode)
            expected_dispatch.extend(calls)
            expected_events.extend(frames)
        require(dispatch == expected_dispatch, label + " incorrect dispatch")
        require(events == expected_events, label + " incorrect enter/return or extra event")
        summary.append("\t".join(map(str, (phase, label, mode, len(actual), len(dispatch), len(events)))))
        print("PASS", summary[-1], flush=True)
    require(all(digest(p) == h for p, h in hashes.items()), "input drift")
    (out / "summary.tsv").write_text("\n".join(summary) + "\n", encoding="ascii")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("hosts", "runtime", "out"):
        parser.add_argument("--" + arg, type=Path, required=True)
    parser.add_argument("--phase", choices=("baseline", "prefer", "removed"), default="removed")
    parser.add_argument("--pow2", action="store_true", help="verify the IsPow2 migration independently")
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(), args.phase, args.pow2)
