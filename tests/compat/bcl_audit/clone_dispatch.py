"""Run CoreLib and local ICloneable dispatch through both NovaCLR hosts.

Run with --hosts DIR --runtime FX --out NEW, optionally --baseline OLD.
The independent oracle runs only the unchanged C# caller on Microsoft .NET.
"""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from joint_pe import Image
from list_add_linked import reference
from migration import require
from version_objects import BASE, COPY, nested


NAMES = ("Direct", "Text", "ArrayData", "Parent", "Child", "Shadow", "Renew", "Explicit",
         "Mixed", "NullReceiver", "IsClone", "Cast", "DirectText", "Callable", "Derived",
         "Recovery", "ViaBox", "Shadowed", "Matrix", "Cells")
SLOT = "0600158F"
BODIES = {"System.Version": "06002AEE", "System.String": "060009B5",
          "System.Array": "060002AD", "System.Delegate": "060004B1"}


def owner(app, operand):
    parent, _, _ = app.row(10, int(operand[2:], 16))
    require((parent & 7) == 1, "expected TypeRef parent")
    scope, name, namespace = app.row(1, parent >> 3)
    require(scope & 3 == 2 and app.string(app.row(35, scope >> 2)[6]) == "System.Runtime",
            "unexpected interface scope")
    return app.string(namespace) + "." + app.string(name)


def check(values, dispatch, frames, caller, oracle, core):
    for name in NAMES:
        for x, expected in zip(INPUTS, oracle[name], strict=True):
            require(values[name, x] == (expected, 0), f"{name} input {x} mismatch")
    app = Image(caller, digest(caller))
    target = Image(core, CORE)
    try:
        declaration = target.method(SLOT)
        require(declaration.full_name == "System.ICloneable::Clone" and declaration.flags == 0x5c6 and
                not declaration.code and declaration.signature.hex() == "20001c", "wrong interface definition")
        types = {target.type_name(i): i for i in range(1, target.counts[2] + 1)}
        edges = {target.row(9, i) for i in range(1, target.counts[9] + 1)}
        roots = [f for f in frames if f.row[7].endswith("::Clone")]
        seen = Counter()
        for f in roots:
            name, source, method, il, operand, image, token, member = f.row
            require(f.outcome == "return" and source == app.sha and operand.startswith("0A") and image == CORE,
                    "unverified dispatch")
            code, ref = app.site(method, il, operand)
            body = target.method(token)
            require(body.full_name == member and body.ordinary_il() and body.signature == declaration.signature and
                    ref == ("Clone", body.signature.hex(), "") and BODIES[body.owner] == token, "wrong Clone body")
            require((types[body.owner], types["System.ICloneable"] << 2) in edges, "missing InterfaceImpl")
            direct = name == "Entry::DirectText"
            require(owner(app, operand) == ("System.String" if direct else "System.ICloneable") and
                    (code.startswith("6f") or (direct and code.startswith("28"))), "wrong call instruction")
            if body.owner == "System.Version":
                copy = nested(f, target, COPY, "System.Version", "73")
                require(not nested(copy, target, BASE, "System.Object", "28").children, "unexpected base edge")
            else:
                require(not f.children, "unexpected IL child")
            seen[name, body.owner] += 1
        n = len(INPUTS)
        negative = sum(x < 0 for x in INPUTS)
        want = Counter({("Entry::" + label, "System." + typ): n for label, typ in
                        (("Direct", "Version"), ("Text", "String"), ("ArrayData", "Array"),
                         ("DirectText", "String"), ("Callable", "Delegate"),
                         ("Matrix", "Array"), ("Cells", "Array"))})
        want["Entry::Mixed", "System.String"] = negative
        want["Entry::Mixed", "System.Version"] = n - negative
        want["Entry::Cast", "System.Version"] = n - negative
        require(seen == want, "wrong concrete Clone target counts")
        require([(r[0], r[1], r[3], r[4], r[5]) for r in dispatch if r[2] == "20000" and r[0].endswith("::Clone")]
                == [(f.row[7], f.row[3], f.row[6], f.row[0], f.row[2]) for f in roots], "lost dispatch evidence")
        local = {"Parent": ("CopyBase",), "Child": ("OverrideCopy",), "Shadow": ("CopyBase",),
                 "Shadowed": ("ShadowCopy", "CopyBase"), "Renew": ("RenewCopy",), "Explicit": ("ExplicitCopy",),
                 "ViaBox": ("ExplicitCopy",), "Derived": ("DerivedCopy",), "Recovery": ("ThrowingCopy", "OverrideCopy")}
        for name, owners in local.items():
            hits = [r for r in dispatch if r[4] == "Entry::" + name and r[0].endswith("Clone") and
                    (r[2] == "7B" or (r[2] == "73" and r[0].startswith("ThrowingCopy::")))]
            require([r[0].split("::")[0] for r in hits] == list(owners) * n and
                    all(app.method(r[5]).ordinary_il() and app.method(r[5]).full_name == r[0] for r in hits),
                    "wrong local implementation in " + name)
        print("PASS", len(values), "rows", len(roots), "CoreLib entries", len(local), "local dispatch scenarios")
    finally:
        app.close()
        target.close()


def edited(app, out, caller, label, table, rid, column, value):
    data = bytearray(caller.read_bytes())
    start, stride, widths = app.tables[table]
    pos = start + stride * (rid - 1) + sum(widths[:column])
    width = widths[column]
    require(app.row(table, rid)[column] != value, "ineffective metadata edit")
    data[pos:pos + width] = value.to_bytes(width, "little")
    path = out / label / caller.name
    path.parent.mkdir()
    path.write_bytes(data)
    return path


def rejected(hosts, fx, out, caller, oracle):
    app = Image(caller, digest(caller))
    try:
        refs = {(owner(app, f"0A{i:06X}"), app.string(app.row(10, i)[1])): i
                for i in range(1, app.counts[10] + 1) if app.row(10, i)[0] & 7 == 1 and
                app.string(app.row(10, i)[1]) in ("Clone", "get_Minor")}
        clone, getter = refs["System.ICloneable", "Clone"], refs["System.Version", "get_Minor"]
        wrong = edited(app, out, caller, "sig", 10, clone, 2, app.row(10, getter)[2])
        obj = next(i for i in range(1, app.counts[1] + 1) if app.string(app.row(1, i)[1]) == "Object")
        owner_changed = edited(app, out, caller, "owner", 10, clone, 0, (obj << 3) | 1)
        impl = next(i for i in range(1, app.counts[25] + 1) if app.row(25, i)[2] == (clone << 1) | 1)
        foreign = next(i for i in range(1, app.counts[6] + 1)
                       if app.method(f"06{i:06X}").full_name == "CopyBase::Clone")
        foreign_body = edited(app, out, caller, "body", 25, impl, 1, foreign << 1)
    finally:
        app.close()
    for name, images, test, entry in (("missing", fx[:1], caller, "Direct"), ("signature", fx, wrong, "Direct"),
                                      ("owner", fx, owner_changed, "Direct"), ("body", fx, foreign_body, "Explicit")):
        values, _, frames = capture(hosts, images, out, test, name, (entry,), oracle)
        status = 3 if name == "body" else 5
        require(not frames and all(v == (-2147483648, status) for v in values.values()),
                "unexpectedly accepted altered interface " + name)
    print("PASS missing CoreLib, wrong signature, wrong interface and foreign MethodImpl body")


def verify(hosts, runtime, out, baseline=None):
    out.mkdir(parents=True)
    require(subprocess.check_output(["dotnet", "--version"], cwd=out, text=True, timeout=60).strip() == "10.0.403",
            "wrong SDK")
    fx = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in fx), "wrong framework")
    source = Path(__file__).with_name("CloneDispatch.cs").read_text(encoding="utf-8")
    caller, oracle = reference(out, "CloneDispatch", source, NAMES)
    if baseline:
        before, _, _ = capture(baseline, fx, out, caller, "before", NAMES, oracle)
        for name in NAMES:
            for x, expected in zip(INPUTS, oracle[name], strict=True):
                sentinel = 2147483647 if expected == -2147483648 else -2147483648
                want = (expected, 0) if name == "DirectText" else (sentinel, 5)
                require(before[name, x] == want, "unexpected baseline " + name)
    for label, images in (("forward", fx), ("reverse", fx[::-1])):
        check(*capture(hosts, images, out, caller, label, NAMES, oracle), caller, oracle, fx[1])
    rejected(hosts, fx, out, caller, oracle)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("hosts", "runtime", "out", "baseline"):
        parser.add_argument("--" + option, type=Path, required=option != "baseline")
    verify(**{k: p.resolve() if p else None for k, p in vars(parser.parse_args()).items()})
