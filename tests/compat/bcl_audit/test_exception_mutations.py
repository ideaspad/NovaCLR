"""Replay existing Decimal exception evidence and reject in-memory substitutions.

python -B test_exception_mutations.py --phase removed --out CAPTURE
For historical removed captures predating String.get_Length, add --legacy-length.
No SDK, host execution, or writes to the supplied capture are needed.
"""
import argparse
from pathlib import Path

import decimal_exceptions as ex
from linked_events import parse_events
from scale_proof import rows
from test_scale_mutations import mutation


def run(out, phase, legacy_length=False):
    linked_length = phase == "removed" and not legacy_length
    client = ex.digest(out / "caller/bin/Release/net10.0/DecimalExceptions.dll")
    library = ex.digest(out / "bridge/bin/Release/net10.0/Bounds.dll")
    sites = {k: v for k, *v in rows(out / "oracle.log")[1:] if k != "escape"}
    oracle = {name: list(map(int, values)) for _, name, *values in rows(out / "oracle.tsv")}
    routes = {}
    groups = {"direct": [], "control": [], "foreign": []}
    for group, name, key, suffix, _ in ex.cases():
        groups[group].append(name)
        routes[name] = key, suffix
    partial = [n for n in groups["foreign"] if n.endswith(("Escape", "Read", "After"))]
    full = {
        "direct": (groups["direct"], "legacy" if phase == "baseline" else "managed"),
        "foreign": (groups["foreign"], "reject" if phase == "baseline" else "managed"),
        "control": (groups["control"], "managed"),
        "absent": (groups["direct"], "reject" if phase == "removed" else "legacy"),
    }
    for key in ("no-core", "no-facade", "bridge-only", "no-bridge"):
        full[key] = partial, "reject"

    def check(label, managed, dispatch):
        frames = list(parse_events(managed))
        names, route = full[label]
        ex.verify_paths(names, route, dispatch, frames, routes, sites, client, library, linked_length)

    data = {}
    for label, (names, route) in full.items():
        managed = rows(out / (label + ".managed.tsv"))
        dispatch = rows(out / (label + ".dispatch.tsv"))
        data[label] = managed, dispatch
        ex.require(rows(out / (label + ".tsv")) ==
                   [["Entry", n, *map(str, oracle[n])] for n in names], label + " wrong case set")
        outputs = rows(out / (label + ".results.tsv"))[1:]
        ex.require([r[:3] for r in outputs] ==
                   [[n, str(x), str(v)] for n in names for x, v in zip(ex.INPUTS, oracle[n], strict=True)],
                   label + " wrong result inventory")
        actual = {(n, int(x)): (int(v), int(s)) for n, x, _, v, s in outputs}
        ex.verify_results(out, label, names, route, actual, oracle, sites)
        check(label, managed, dispatch)
        print("PASS", phase, label, route, len(actual), "rows")

    def reject(case, label, managed, dispatch, expected):
        # First prove the replacement still parses. Rejection must come from
        # the audited path checks, not an unbalanced event tree.
        list(parse_events(managed))
        try:
            check(label, managed, dispatch)
        except ValueError as error:
            ex.require(expected in str(error), f"{case}: unexpected diagnostic {error}")
            print("REJECT", case, str(error))
        else:
            raise AssertionError("accepted " + case)

    managed, dispatch = data["no-core"]
    for case, replacement in [
            ("empty", []), ("missing", dispatch[:-1]), ("extra", dispatch + dispatch[:1]),
            ("invented", [["AAA", "garbage", "7E", "XYZ", "Entry::BogusRead", "BAD"]]),
            ("reordered", dispatch[::-1])]:
        reject(case + " Read", "no-core", managed, replacement, "wrong Read dispatch")
    for index, value in ((1, "IL_FFFF"), (3, "04000003"), (5, "06000041")):
        changed = [r.copy() for r in dispatch]
        changed[0][index] = value
        reject(f"wrong Read field {index}", "no-core", managed, changed, "wrong Read dispatch")
    for label in (["control"] if phase == "baseline" else ["control", "foreign"]):
        managed, dispatch = data[label]
        changed = [r.copy() for r in managed]
        next(r for r in changed if r[-1] == "rethrow")[3] = "IL_FFFF"
        reject("wrong " + label + " rethrow", label, changed, dispatch, "wrong rethrow")
    for label in (["direct"] if phase == "baseline" else ["direct", "foreign"]):
        managed, dispatch = data[label]
        pos = next(i for i, row in enumerate(dispatch) if row[3] == ex.LENGTH_REF)
        pair = dispatch[pos:pos + 2]
        wrong = [row.copy() for row in pair]
        wrong[1][2:4] = ["1000D", "00000000"] if linked_length else ["20000", ex.LENGTH_DEF]
        for case, substitute in (("missing", []), ("duplicate", pair * 2), ("wrong route", wrong)):
            changed = dispatch[:pos] + substitute + dispatch[pos + 2:]
            reject(label + " Length " + case, label, managed, changed, "wrong Clamp or String.Length dispatch")
        if linked_length:
            for mode in ("delete", "offset", "spec"):
                changed = mutation(managed, ex.LENGTH_DEF, "enter", mode)
                reject(label + " Length " + mode, label, changed, dispatch, "wrong String.Length root")
            pos = next(i for i, row in enumerate(managed) if row[6] == ex.LENGTH_DEF)
            changed = managed[:pos] + managed[pos:pos + 2] + managed[pos:]
            reject(label + " duplicate Length root", label, changed, dispatch, "wrong target")
    if phase == "baseline":
        return
    for label in ("direct", "foreign"):
        managed, dispatch = data[label]
        for token in ("06000473", "0600044E"):
            changed = mutation(managed, token, "enter", "service")
            reject(label + " service " + token, label, changed, dispatch, "missing Decimal.Clamp original IL")
    # Swap legal getter sites for a different VarDecCmp input branch.
    managed, dispatch = data["foreign"]
    changed = [r.copy() for r in managed]
    for old, new in (("IL_002F", "IL_0011"), ("IL_0035", "IL_0017")):
        pair = [r for r in changed if r[2:4] == ["06000473", old]][:2]
        ex.require([r[-1] for r in pair] == ["enter", "return"], "getter not found")
        for row in pair:
            row[3] = new
    reject("wrong comparison input", "foreign", changed, dispatch, "wrong Decimal.Clamp input path")


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--phase", choices=("baseline", "prefer", "removed"), required=True)
    cli.add_argument("--out", type=Path, required=True)
    cli.add_argument("--legacy-length", action="store_true")
    args = cli.parse_args()
    run(args.out, args.phase, args.legacy_length)
