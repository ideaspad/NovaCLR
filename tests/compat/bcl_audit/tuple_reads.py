"""Check Tuple getter and TupleExtensions.Deconstruct IL on Windows x64 .NET 10.0.14.

python -B tests/compat/bcl_audit/tuple_reads.py --hosts DIR --runtime FX --out NEW
Use --source FILE for a separate TupleReadCases.cs fixture.
"""
import argparse
from contextlib import closing
from pathlib import Path

from decimal_cases import IMAGES, INPUTS, digest
from decimal_scale import capture
from list_add_linked import reference
from migration import require
from joint_pe import Image
from tuple_factories import check_node, factory


# These MethodDefs are in the digest-locked .NET 10.0.14 implementation.
FIRST = {1: 0x2657, 2: 0x2668, 7: 0x26cc, 8: 0x26e3}
REST = FIRST[8] + 7
DIRECT = {
    "Single": [FIRST[1]],
    "Pair": [FIRST[2], FIRST[2] + 1],
    "Seven": list(range(FIRST[7], FIRST[7] + 7)),
    "Eight": [REST, FIRST[1], FIRST[8] + 5],
    "Deep": [FIRST[8], REST, FIRST[8] + 6, REST, REST, FIRST[1]],
    "NullItem": [FIRST[2] + 1],
    "Control": [],
}
CREATES = {"Pair": 2, "Seven": 7, "Split": 2, "Alias": 2, "NullItem": 2, "MaxArity": 7, "NullSplit": 2}
SPLITS = {"Split": 2, "Alias": 2, "SplitEight": 8, "SplitDeep": 15, "MaxArity": 21, "NullSplit": 2}
NAMES = ("Single", "Pair", "Seven", "Eight", "Deep", "Split", "Alias", "SplitEight", "SplitDeep",
         "NullItem", "MaxArity", "NullSplit", "Control")


def expected_getters(length, reverse):
    for i in reversed(range(length)) if reverse else range(length):
        yield from [REST] * (i // 7)
        yield FIRST[min(8, length - i // 7 * 7)] + i % 7


def check_events(client, core, names, traces, frames, reverse):
    roots = []
    for name in names:
        n = SPLITS.get(name, 0)
        for x in INPUTS:
            if name == "NullItem" and x == 0:
                continue  # the caller's callvirt checks null before entry
            if name in CREATES and (name != "NullSplit" or x):
                roots.append((name, 0, factory(CREATES[name])[0], False))
            for rid in [0x26fd + n] if n else DIRECT[name]:
                roots.append((name, n, rid, name == "NullSplit" and x == 0))

    require(not any(r[2] in ("1005D", "1006F") for r in traces), "native getter or deconstruction")
    raw = [r for r in traces if r[2] in ("20000", "20001")]
    require(len(raw) == len(frames) == len(roots), "wrong number of root calls")
    for (name, n, rid, fault), dispatch, frame in zip(roots, raw, frames):
        entry, source, caller, site, operand, target, token, member = frame.row
        if name in CREATES and rid == factory(CREATES[name])[0]:
            check_node(client, core, frame, factory(CREATES[name]), name)
            require(dispatch == [member, site, "20000", token, entry, caller], "wrong tuple creation dispatch")
            continue
        method = core.method(token)
        require(entry == "Entry::" + name == client.method(caller).full_name and
                (source, target) == (client.sha, core.sha) and token == f"06{rid:06X}" and
                member == method.full_name and method.ordinary_il(), "wrong root identity")
        il, (requested, signature, args) = client.site(caller, site, operand)
        require(il[:2] == ("28" if n or name == "Single" else "6f") and requested == method.name and
                frame.outcome == ("unwind" if fault else "return") and
                dispatch == [member, site, "20001" if fault else "20000", token, entry, caller],
                "wrong root call site or result")
        if not n:
            require(not frame.children and operand.startswith("0A") and not args and
                    method.signature.hex() == signature, "unexpected getter signature")
            continue
        require(operand.startswith("2B") and args == bytes([10, n] + [8] * n).hex() and
                method.full_name == "System.TupleExtensions::Deconstruct", "wrong generic closure")
        if fault:
            require(len(frame.children) == 1 and frame.children[0].event == "throw" and
                    frame.children[0].row == (entry, core.sha, token, "IL_0002", "00000000",
                                             core.sha, token, member), "missing null exception")
            continue
        getters = list(expected_getters(n, reverse))
        require(len(frame.children) == len(getters), "wrong number of physical reads")
        for child, expected in zip(frame.children, getters):
            _, origin, parent, where, ref, image, callee, getter = child.row
            code, (called, sig, _) = core.site(parent, where, ref)
            body = core.method(callee)
            require(origin == image == core.sha and token == parent and code.startswith("6f") and
                    callee == f"06{expected:06X}" and called == body.name and body.signature.hex() == sig and
                    getter == body.full_name and body.ordinary_il() and child.outcome == "return" and
                    not child.children, "wrong nested property call")


def verify(hosts, runtime, out, source):
    out.mkdir(parents=True)
    fx = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in fx), "unexpected runtime image")
    app, oracle = reference(out, "TupleRead", source.read_text(encoding="utf-8"), NAMES)
    private = out / "variant" / fx[1].name
    private.parent.mkdir()

    def positive(group, libraries, names=NAMES, expected=oracle, reverse=False):
        values, trace, frames = capture(hosts, libraries, out, app, group, names, expected)
        require(all(values[n, x] == (v, 0) for n in names for x, v in zip(INPUTS, expected[n])),
                group + " incorrect values")
        with closing(Image(app, digest(app))) as client, closing(Image(libraries[1], digest(libraries[1]))) as core:
            check_events(client, core, names, trace, frames, reverse)

    positive("official", fx)
    data = fx[1].read_bytes()
    with closing(Image(fx[1], digest(fx[1]))) as core:
        one = core.method("06002668").code
        two = core.method("06002669").code
        split = core.method("060026FF").code
    require(len(split) == 25 and len(one) == len(two) == 7 and data.count(one) == data.count(split) == 1,
            "ambiguous private mutation")

    def reject(group, original, changed, failures):
        require(len(original) == len(changed), "mutation changes IL size")
        private.write_bytes(data.replace(original, changed))
        values, trace, frames = capture(hosts, [fx[0], private], out, app, group,
                                        (*failures, "Control"), oracle)
        require(not trace and not frames, group + " reached execution")
        require(all(values[n, x] == (-2147483648, 5) for n in failures for x in INPUTS) and
                all(values["Control", x] == (v, 0) for x, v in zip(INPUTS, oracle["Control"])),
                group + " rejection, output sentinel or recovery mismatch")

    try:
        # The two fields close to Int32 but their declaration variables differ.
        reject("foreign_field", one, two, ("Pair", "Split"))
        reject("duplicate_out", split, split[:12] * 2 + split[-1:], ("Split", "Alias"))
        reject("wrong_store", split, split[:20] + split[8:12] + split[-1:], ("Split",))

        # Reverse both complete out assignments. Independent outputs are
        # unchanged, while aliased addresses now contain the first field.
        private.write_bytes(data.replace(split, split[12:24] + split[:12] + split[-1:]))
        alias = [(x - 14 + 2**31) % 2**32 - 2**31 for x in INPUTS]
        require(alias != oracle["Alias"], "alias witness did not distinguish the stores")
        positive("reverse_out", [fx[0], private], ("Split", "Alias"),
                 {"Split": oracle["Split"], "Alias": alias}, True)
    finally:
        private.unlink(missing_ok=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("--hosts", "--runtime", "--out"):
        parser.add_argument(option, required=True, type=Path)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("TupleReadCases.cs"))
    options = parser.parse_args()
    verify(options.hosts, options.runtime, options.out, options.source)
