"""Replay the flat Int32 tuple construction paths with implementation IL.

python -B tests/compat/bcl_audit/tuple_factories.py --hosts DIR --runtime FX --out NEW
Use --source FILE for a separate TupleFactoryCases.cs fixture.
"""
import argparse
from contextlib import closing
from pathlib import Path

from decimal_cases import IMAGES, INPUTS, digest
from decimal_scale import capture
from list_add_linked import reference
from migration import require
from joint_pe import Image

# MethodDef RIDs in the digest-checked 10.0.14 implementation image.
CTOR = (0, 0x2658, 0x266a, 0x267d, 0x2691, 0x26a6, 0x26bc, 0x26d3)
VALUE_CTOR = (0, 0x2a71, 0x2a7f, 0x2a8e, 0x2a9d, 0x2aac, 0x2abb, 0x2aca)
NAMES = ("One", "Two", "Three", "Four", "Five", "Six", "Seven",
         "ValueCreate", "ZeroValue", "Identity", "Null", "Control")


def sentinel(value):
    return 2147483647 if value == -2147483648 else -2147483648


def factory(n, value=False):
    if value:
        return 0x2a68 + n, [(VALUE_CTOR[n], [])]
    return 0x2647 + n, [(CTOR[n], [(0x06ed, [])])]


def expected(name, x):
    if name == "Control":
        return []
    if name == "ValueCreate":
        return [factory(2, True)]
    if name == "ZeroValue":
        getters = [(CTOR[2] - 2 + i, []) for i in range(2)]
        roots = [] if x == 0 else [factory(2, True)]
        roots.extend([(0x2729, [factory(2)]), *getters])
        return roots
    if name == "Identity":
        getters = [(CTOR[2] - 2 + i, []) for i in range(2)]
        return [
            factory(2),
            factory(2),
            (0x2714, getters + [factory(2, True)]),
            (0x2729, [factory(2)]),
            (CTOR[2] - 2, []),
            (CTOR[2] - 1, []),
            *getters,
        ]
    n = 2 if name == "Null" else NAMES.index(name) + 1
    if name == "Null" and not x:
        return [(0x2712 + n, None)]
    getters = [(CTOR[n] - n + i, []) for i in range(n)]
    roots = [factory(n), (0x2712 + n, getters + [factory(n, True)])]
    if name != "Null":
        roots.extend([(0x2727 + n, [factory(n)]), *getters])
    return roots


def check_node(client, core, frame, node, name, parent=None):
    rid, children = node
    entry, source, caller, site, operand, target, token, member = frame.row
    image = client if parent is None else core
    require(entry == "Entry::" + name and source == image.sha and target == core.sha and
            token == f"06{rid:06X}" and (caller == parent if parent else client.method(caller).full_name == entry),
            "incorrect tuple origin or MethodDef")
    method = core.method(token)
    code, (requested, signature, args) = image.site(caller, site, operand)
    require(member == method.full_name and method.ordinary_il() and requested == method.name,
            "wrong tuple method")
    if method.name.startswith("get_"):
        require(code.startswith("6f") and not args and signature == method.signature.hex(), "wrong getter")
    elif method.name == ".ctor":
        require(code.startswith("28" if rid == 0x06ed else "73") and not args and
                signature == method.signature.hex(), "wrong constructor")
    else:
        n = method.signature[1]
        types = [item for i in range(n) for item in (30, i)] if parent else [8] * n
        require(code.startswith("28") and args == bytes([10, n] + types).hex() and
                (not parent or signature == method.signature.hex()), "wrong factory closure")
    if children is None:
        require(frame.outcome == "unwind" and len(frame.children) == 1 and
                frame.children[0].event == "throw" and
                frame.children[0].row == (entry, core.sha, token, "IL_0001", "00000000", core.sha, token, member),
                "missing null getter fault")
        return
    require(frame.outcome == "return" and len(frame.children) == len(children), "wrong tuple call tree")
    for nested, child in zip(frame.children, children):
        check_node(client, core, nested, child, name, token)


def verify(hosts, runtime, out, source):
    out.mkdir(parents=True)
    fx = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in fx), "unexpected runtime image")
    app, oracle = reference(out, "TupleFactory", source.read_text(encoding="utf-8"), NAMES)

    def positive(label, libraries, names=NAMES):
        values, trace, frames = capture(hosts, libraries, out, app, label, names, oracle)
        require(all(values[n, x] == (v, 0) for n in names for x, v in zip(INPUTS, oracle[n])),
                label + " tuple output")
        require(not any(row[2] in ("1005C", "10085") for row in trace), label + " native tuple factory")
        calls = [row for row in trace if row[2] in ("20000", "20001")]
        roots = [(name, node) for name in names for x in INPUTS for node in expected(name, x)]
        require(len(calls) == len(frames) == len(roots), label + " missing tuple factory calls")
        with closing(Image(app, digest(app))) as client, closing(Image(libraries[1], digest(libraries[1]))) as core:
            for (name, node), frame, dispatch in zip(roots, frames, calls):
                check_node(client, core, frame, node, name)
                entry, _, caller, site, _, _, token, member = frame.row
                require(dispatch == [member, site, "20001" if node[1] is None else "20000", token, entry, caller],
                        label + " wrong tuple dispatch")

    positive("official", fx)
    with closing(Image(fx[1], digest(fx[1]))) as core:
        create = core.method("06002649").code
        ctor = core.method("0600266A").code
        extension = core.method("06002729").code
        other = core.method("06002714").code
        value_ctor = core.method("06002A7F").code

    private = out / "variant" / fx[1].name
    private.parent.mkdir()
    data = fx[1].read_bytes()

    def reject(label, before, after, failures=("Two",)):
        require(len(before) == len(after) and before != after and data.count(before) == 1,
                "ambiguous tuple mutation")
        private.write_bytes(data.replace(before, after))
        values, trace, frames = capture(hosts, [fx[0], private], out, app, label, (*failures, "Control"), oracle)
        require(not trace and not frames and
                all(values[n, x] == (sentinel(v), 5) for n in failures for x, v in zip(INPUTS, oracle[n])) and
                all(values["Control", x] == (v, 0) for x, v in zip(INPUTS, oracle["Control"])),
                label + " rejection, output or recovery")

    try:
        # Independent constructor field stores may appear in reverse order.
        reversed_data = data.replace(ctor, ctor[:6] + ctor[13:20] + ctor[6:13] + ctor[-1:])
        reversed_data = reversed_data.replace(value_ctor, value_ctor[7:14] + value_ctor[:7] + value_ctor[-1:])
        require(len(reversed_data) == len(data) and reversed_data != data, "failed reverse ctor mutation")
        private.write_bytes(reversed_data)
        positive("reverse_ctor", [fx[0], private], ("Two", "ValueCreate", "ZeroValue", "Identity", "Null", "Control"))

        # Preserve stack heights and arities. All closed slots have the same
        # width. Generic variable order and the defining member still matter.
        reject("duplicate_arg", create, create[:1] + create[:1] + create[2:], ("Two", "Identity"))
        reject("wrong_store", ctor, ctor[:13] + ctor[6:13] + ctor[-1:], ("Two", "ZeroValue", "Identity"))
        reject("swapped_field", ctor, ctor[:8] + ctor[15:20] + ctor[13:15] + ctor[8:13] + ctor[-1:],
               ("Two", "Identity"))
        reject("wrong_base_ctor", ctor, ctor[:1] + b"\x6f" + ctor[2:], ("Two",))
        reject("wrong_load", extension, extension[:6] * 2 + extension[12:], ("Two", "ZeroValue"))
        reject("wrong_getter", other, other[:6] * 2 + other[12:], ("Two", "Null"))
        reject("wrong_factory", extension, extension[:12] + other[12:], ("Two",))
        reject("wrong_value_field", value_ctor, value_ctor[:7] * 2 + value_ctor[-1:],
               ("Two", "ValueCreate", "ZeroValue"))
    finally:
        private.unlink(missing_ok=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("--hosts", "--runtime", "--out"):
        parser.add_argument(option, required=True, type=Path)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("TupleFactoryCases.cs"))
    args = parser.parse_args()
    verify(args.hosts, args.runtime, args.out, args.source)
