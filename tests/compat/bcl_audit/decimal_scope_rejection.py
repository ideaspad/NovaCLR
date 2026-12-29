"""Missing dependencies must not imply a malformed MethodSpec in a generic caller.

Pass the output of decimal_create_scopes.py via --fixture. The two edited
copies change one generic variable index in a local caller's #Blob heap.
"""
import argparse
from pathlib import Path

from decimal_cases import IMAGES, INPUTS, answers, digest, invoke
from decimal_create_scopes import generate
from migration import require


def invalid_copy(caller, out, kind):
    # MethodSpec instantiation, arity one, VAR or MVAR 0. The fixture
    # shares a single blob for every use of each of these signatures.
    marker = bytes.fromhex("040A01" + ("13" if kind == "type" else "1E") + "00")
    original = caller.read_bytes()
    require(original.count(marker) == 1, "ambiguous generic argument blob")
    edited = out / (kind + ".dll")
    edited.write_bytes(original.replace(marker, marker[:-1] + b"\x01"))
    return edited


def reject(hosts, out, label, images, caller, selected, status):
    actual, trace, path = invoke(hosts, out, label, images, caller, selected)
    for name, values in selected.items():
        expected = [(sentinel, status) for sentinel, _ in answers(name, values, "reject")]
        require([actual[name, x] for x in INPUTS] == expected, f"{label}/{name} wrong error or changed sentinel")
    require(not trace and not path.stat().st_size, "refused scope entered execution")
    print(f"{label} rows={len(actual)} status={status}")


def verify(hosts, runtime, fixture, out, before):
    out.mkdir(parents=True)
    images = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in images), "wrong implementation image")
    caller = fixture / "caller/bin/Release/net10.0/DecimalScopes.dll"
    oracle = [line.split("\t") for line in (fixture / "oracle.tsv").read_text().splitlines()]
    rows = {name: list(map(int, values)) for _, name, *values in oracle}
    require(list(rows) == list(generate()[1]) and len(oracle) == len(rows) and
            all(len(r) == 7 and r[0] == "Entry" for r in oracle), "wrong caller oracle")
    original = digest(caller)
    if before:
        reject(before, out, "before", [], caller, rows, 3)
    for label, deps in (("absent", []), ("no-core", images[:1]), ("no-facade", images[1:])):
        reject(hosts, out, label, deps, caller, rows, 5)
    for kind in ("type", "method"):
        edited = invalid_copy(caller, out, kind)
        affected = {name: row for name, row in rows.items() if name.startswith("Pair") == (kind == "type")}
        for label, deps in (("absent", []), ("full", images)):
            reject(hosts, out, kind + "-" + label, deps, edited, affected, 3)
    require(digest(caller) == original, "immutable caller changed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("hosts", "runtime", "fixture", "out"):
        parser.add_argument("--" + arg, type=Path, required=True)
    parser.add_argument("--before", type=Path)
    verify(**vars(parser.parse_args()))
