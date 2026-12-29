"""Replay signed_aliases.py and reject altered copies of real records.

python -B tests/compat/bcl_audit/test_signed_aliases.py --evidence OUT
"""
import argparse
from collections import defaultdict
from copy import deepcopy
from pathlib import Path
import csv

import signed_aliases as aliases
from migration import require


def rejects(label, callback):
    try:
        callback()
    except ValueError as error:
        print("PASS", label, str(error))
        return
    raise ValueError("accepted change: " + label)


def lines(path):
    with path.open(encoding="utf-8", newline="") as stream:
        return list(csv.reader(stream, delimiter="\t"))


def replay_results(mode, rows, cases, table, plain, audit):
    require(cases == [["Entry", name, *map(str, values)] for name, values in rows.items()],
            mode + " case inventory")
    require(table and table[0] == ["entry", "input", "expected", "actual_or_sentinel", "abi_status"],
            mode + " result columns")
    keys = [[name, str(x), str(value)] for name, values in rows.items()
            for x, value in zip(aliases.INPUTS, values, strict=True)]
    # Check order and multiplicity before building the mapping. A duplicate must not mask a failure.
    require(all(len(row) == 5 for row in table[1:]) and [row[:3] for row in table[1:]] == keys,
            mode + " result order or expected values")
    require(plain == audit, mode + " host disagreement")
    actual = {(name, int(x)): (int(value), int(status)) for name, x, _, value, status in table[1:]}
    passed = [f"PASS Entry::{name} 5" for name in rows if all(actual[name, x][1] == 0 for x in aliases.INPUTS)]
    passed.append(f"NovaCLR priority methods={len(rows)} rows={len(keys)} exceptions=0")
    failures = [f"Entry::{name} input={x} expected={want} actual={value} status={status}"
                for name, x, want, value, status in table[1:] if status != "0"]
    # aliases.check independently verifies the exact first-error text and invocation location.
    log = plain.decode("utf-8").splitlines()
    require(log[:len(passed)] == passed and log[len(passed)::2] == failures and
            len(log) == len(passed) + 2 * len(failures), mode + " result log")
    return actual


def run(folder):
    sites = defaultdict(list)
    for name, *row in lines(folder / "sites.tsv"):
        sites[name].append(row)
    order, rows = {}, {}
    for i, (key, calls, _, values) in enumerate(aliases.entries()):
        name = f"{key}_{i // 12}"
        rows[name], order[name] = values, calls
    caller = folder / "caller/bin/Release/net10.0/AliasClient.dll"
    digest = aliases.digest(caller)
    manifest = (folder / "inputs.sha256").read_text(encoding="ascii").splitlines()
    hashes = {line.split("  ")[1]: line.split("  ")[0] for line in manifest}
    require(len(hashes) == len(manifest) == 8, "input inventory")
    for path in (caller, folder / "oracle.tsv", folder / "sites.tsv", Path(aliases.__file__)):
        require(aliases.digest(path) == hashes[path.name], "input drift " + path.name)
    aliases.check_sites(order, sites)
    for label, name, index, column, value in [
        ("other constrained interface", "Sign", 0, 3, "06001D97"),
        ("generic prefix used as call", "Sign", 0, 1, "IL_0001"),
        ("wrong generic argument", "GenericS_0", 1, 5, "System.Double"),
        ("two MethodSpecs collapse", "GenericD_0", 1, 2, sites["GenericS_0"][1][2]),
        ("MemberRef instead of MethodSpec", "GenericD_0", 1, 2, "0A000002"),
        ("misresolved bridge", "BothS_0", 1, 3, "06000001"),
        ("unsigned reverse", "GenericS_0", 0, 5, "00010C09"),
        ("unsigned forward", "Extend_0", 1, 5, "0001090C"),
        ("Half targets float", "HalfSign_0", 1, 3, "06001D97"),
        ("NFloat signature", "Native_0", 2, 5, "0001020D"),
    ]:
        copy = deepcopy(sites)
        copy[name][index][column] = value
        rejects(label, lambda: aliases.check_sites(order, copy))

    oracle = lines(folder / "oracle.tsv")
    summary = [["mode", "passed", "status5", "dispatch_rows", "managed_events"]]
    for mode in ("loaded", "absent"):
        table = lines(folder / f"{mode}.results.tsv")
        cases = lines(folder / f"{mode}.tsv")
        plain = (folder / f"{mode}.priority_plain.log").read_bytes()
        audit = (folder / f"{mode}.bcl_audit_host.log").read_bytes()
        require(cases == oracle, mode + " reference input")

        def replay(inputs=cases, results=table, first=plain, second=audit):
            return replay_results(mode, rows, inputs, results, first, second)

        actual = replay()
        label = f"replay {mode} "
        bad = [*table[1][:3], "-99", "5"]
        wrong = [*table[1][:2], "9988", *table[1][3:]]
        rejects(label + "duplicate row", lambda: replay(results=[table[0], bad, *table[1:]]))
        rejects(label + "wrong expected", lambda: replay(results=[table[0], wrong, *table[2:]]))
        rejects(label + "wrong header", lambda: replay(results=table[1:]))
        rejects(label + "reordered results", lambda: replay(results=[table[0], *reversed(table[1:])]))
        rejects(label + "missing case", lambda: replay(inputs=cases[:-1]))
        rejects(label + "audit log missing", lambda: replay(second=b""))
        rejects(label + "both logs truncated", lambda: replay(first=plain[1:], second=audit[1:]))
        raw = lines(folder / f"{mode}.dispatch.tsv")
        events = lines(folder / f"{mode}.managed.tsv")
        log = plain.decode("utf-8")

        def check(results=actual, dispatch=raw, managed=events, diagnostics=log):
            return aliases.check(mode, order, rows, sites, digest, results, dispatch, managed, diagnostics)

        expected = (180, 0, 810, 285) if mode == "loaded" else (105, 75, 420, 0)
        require(check() == expected, mode)
        for label, value, column, new in [
            ("other generic width", "0C000036", 3, "0D000036"),
            ("constrained prefix lost", "0D000036", 1, "IL_0007"),
            ("wrong generic owner", "0C000036", 0, "Entry::GenericS_0"),
            ("NFloat as Double", "00003D84", 3, "00003D0D"),
            ("Half as Single", "00003D81", 3, "00003D0C"),
            ("reverse operation width", "0000003C", 3, "0000003D"),
            ("integer as floating", "00003D08", 3, "00003D0C"),
        ]:
            copy = deepcopy(raw)
            row = next(r for r in copy if r[3] == value and r[2].startswith("1"))
            row[column] = new
            rejects(mode + " " + label, lambda: check(dispatch=copy))
        rejects(mode + " extra result", lambda: check(results={**actual, ("not-an-entry", 123): (0, 0)}))
        rejects(mode + " missing row", lambda: check(dispatch=raw[:-1]))
        rejects(mode + " wrong negative zero", lambda: check(results={**actual, ("GenericS_0", 1): (0, 0)}))
        if mode == "loaded":
            copy = deepcopy(raw)
            row = next(r for r in copy if r[2] == "20000")
            row[2:4] = ["100E5", "00003D0C"]
            rejects("native fallback", lambda: check(dispatch=copy))
            copy = deepcopy(events)
            service = next(e for e in copy if e[-1] == "service")
            service[4] = "2B00023B"
            rejects("unsigned bitcast", lambda: check(managed=copy))
            rejects("missing return", lambda: check(managed=events[:-1]))
            rejects("signed extension hidden", lambda: check(results={**actual, ("Zero_0", 1): (-1, 0)}))
            rejects("unsigned extension", lambda: check(results={**actual, ("Extend_0", 1): (0, 0)}))
        else:
            rejects("extra event", lambda: check(managed=[["enter"]]))
            rejects("absence hidden", lambda: check(results={**actual, ("BothS_0", 1): (3, 0)}))
            rejects("sentinel overwritten", lambda: check(results={**actual, ("BothD_0", 1): (0, 5)}))
            rejects("conversion misreported as binding", lambda: check(
                diagnostics=log.replace("unsupported IL opcode", "unbound external method", 1)))
            rejects("missing diagnostic", lambda: check(diagnostics=log.replace("invoke:", "skip:", 1)))
            rejects("wrong diagnostic", lambda: check(diagnostics=log.replace("IL_003F", "IL_0001", 1)))
            rejects("premature dispatch", lambda: check(dispatch=raw + [raw[0]]))
        require(check() == expected, "recovery " + mode)
        require(replay() == actual, "restore results " + mode)
        summary.append([mode, *map(str, expected)])
        print("PASS restored", mode, expected)
    require(lines(folder / "summary.tsv") == summary, "summary counts")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--evidence", required=True, type=Path)
    run(parser.parse_args().evidence)
