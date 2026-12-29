"""Differential for CoreLib's Version.Clone, private constructor and instance fields.

Run with --hosts DIR --runtime FX --out NEW, optionally --baseline OLD.
The negative fixtures are private copies used only by the two NovaCLR hosts.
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


NAMES = ("Pair", "Triple", "Quad", "Default", "Revision", "Identities", "Typed", "Repeated",
         "Test", "Invalid", "NullCast", "NullCall", "Parsed")
CLONE, COPY, BASE, DEFAULT = "06002AEE", "06002AED", "060006ED", "06002AEC"
GETTERS = {"06002AEF": 6, "06002AF0": 7, "06002AF1": 6, "06002AF2": 6, "06002AF3": 1, "06002AF4": 2}
# Constructor, Parse and equality roots now run CoreLib IL alongside Clone.
INITIALIZERS = {
    "06002AEA": ("Pair", "Identities", "Test", "Invalid"),
    "06002AE9": ("Triple", "Repeated"),
    "06002AE8": ("Quad", "Revision", "Typed"),
    "06002B05": ("Parsed",),
    "06002B0F": ("NullCast",),
}
ORIGIN = "System.Version::"


def nested(frame, target, token, owner, opcode):
    require(len(frame.children) == 1, "wrong constructor chain")
    child = frame.children[0]
    expected = (frame.row[0], CORE, frame.row[6], "IL_0001", token, CORE, token, owner + "::.ctor")
    require(child.row == expected and child.outcome == "return", "wrong constructor binding")
    code, ref = target.site(frame.row[6], child.row[3], token)
    require(code.startswith(opcode) and ref[0] == ".ctor" and target.method(token).ordinary_il(),
            "missing constructor body or instruction")
    return child


def reference_signature(app, target, operand, body):
    # MemberRefs use a local TypeRef, while the two Version signatures in
    # CoreLib refer to its own TypeDef. Verify both encodings independently.
    if body.name not in ("op_Equality", "Parse"):
        return body.signature.hex()
    owner = app.row(10, int(operand[2:], 16))[0]
    require(owner & 7 == 1, "expected Version TypeRef")
    rid = owner >> 3
    scope, name, namespace = app.row(1, rid)
    require(scope & 3 == 2 and app.string(app.row(35, scope >> 2)[6]) == "System.Runtime" and
            (app.string(namespace), app.string(name)) == ("System", "Version"), "wrong Version reference")
    # In the pinned 10.0.14 CoreLib, 88 6c encodes TypeDef 0x21b.
    require(target.type_name(0x21b) == "System.Version", "wrong Version definition")
    forms = {"op_Equality": "000202{0}{0}", "Parse": "0001{0}0e"}
    form = forms[body.name]
    require(body.signature.hex() == form.format("12886c"), "wrong CoreLib Version signature")
    require(rid < 32, "fixture TypeRef no longer fits a single byte")
    return form.format(f"12{(rid << 2) | 1:02x}")


def check(values, dispatch, frames, caller, oracle, core):
    for name in NAMES:
        for x, expected in zip(INPUTS, oracle[name], strict=True):
            require(values[name, x] == (expected, 0), f"{name} input {x} mismatch")
    app = Image(caller, digest(caller))
    target = Image(core, CORE)
    try:
        roots = [f for f in frames if f.row[7].startswith(ORIGIN)]
        seen = Counter()
        for frame in roots:
            name, source, method, il, operand, image, token, member = frame.row
            require(frame.outcome == "return" and source == app.sha and operand.startswith("0A") and image == CORE,
                    "unverified record root")
            code, ref = app.site(method, il, operand)
            body = target.method(token)
            require(body.full_name == member and body.ordinary_il() and
                    ref == (body.name, reference_signature(app, target, operand, body), ""),
                    "wrong record declaration")
            if token == CLONE:
                seen[name[7:]] += 1
                # Roslyn emits call on a freshly constructed, non-null receiver.
                direct = name in ("Entry::Default", "Entry::Test", "Entry::Invalid")
                require(code.startswith("28" if direct else "6f"), "wrong Clone opcode")
                copy = nested(frame, target, COPY, "System.Version", "73")
                require(not nested(copy, target, BASE, "System.Object", "28").children, "unexpected base edge")
            elif token == DEFAULT:
                require(code.startswith("73") and not nested(frame, target, BASE, "System.Object", "28").children,
                        "wrong default construction")
            elif token in INITIALIZERS:
                opcode = "73" if body.name == ".ctor" else "28"
                require(name[7:] in INITIALIZERS[token] and code.startswith(opcode),
                        "wrong Version initializer or operator")
            else:
                require(token in GETTERS and not frame.children, "unexpected record member")
        counts = {name: 1 for name in NAMES if name not in ("NullCast", "NullCall")}
        counts.update(Identities=2, Repeated=5)
        require(seen == Counter({name: n * len(INPUTS) for name, n in counts.items()}), "missing clone entry")
        expect = {CLONE: sum(counts.values()), DEFAULT: 1, **GETTERS}
        expect.update({token: len(names) for token, names in INITIALIZERS.items()})
        require(Counter((f.row[6], f.row[0]) for f in roots if f.row[6] in INITIALIZERS) ==
                Counter({(token, "Entry::" + name): len(INPUTS)
                         for token, names in INITIALIZERS.items() for name in names}),
                "wrong per-caller Version initializers")
        require(Counter(f.row[6] for f in roots) == Counter({k: n * len(INPUTS) for k, n in expect.items()}),
                "wrong record target counts")
        require([(r[0], r[1], r[3], r[4], r[5]) for r in dispatch if r[2] == "20000" and r[0].startswith(ORIGIN)]
                == [(f.row[7], f.row[3], f.row[6], f.row[0], f.row[2]) for f in roots], "lost dispatch")
        print("PASS", len(values), "rows", len(roots), "public entries", sum(seen.values()), "copy chains")
    finally:
        app.close()
        target.close()


def rejected(hosts, fx, out, caller, oracle):
    original = Image(caller, digest(caller))
    try:
        refs = {original.string(original.row(10, i)[1]): i for i in range(1, original.counts[10] + 1)}
        clone, major = refs["Clone"], refs["get_Major"]
        require(original.reference(f"0A{clone:06X}")[:2] == ("Clone", "20001c"), "wrong source MemberRef")
        data = bytearray(caller.read_bytes())
        start, stride, widths = original.tables[10]
        pos = start + stride * (clone - 1) + sum(widths[:2])
        data[pos:pos + widths[2]] = original.row(10, major)[2].to_bytes(widths[2], "little")
        wrong = out / "wrong-signature" / caller.name
        wrong.parent.mkdir()
        wrong.write_bytes(data)
    finally:
        original.close()
    core = Image(fx[1], CORE)
    try:
        owner = next(i for i in range(1, core.counts[2] + 1) if core.type_name(i) == "System.Version")
        field = core.row(2, owner)[4]
        require(core.row(4, field)[0] == 0x21, "missing readonly field")
        start, stride, _ = core.tables[4]
        wrong_core = out / "wrong-layout" / fx[1].name
        wrong_core.parent.mkdir()
        data = bytearray(fx[1].read_bytes())
        data[start + stride * (field - 1)] = 1
        wrong_core.write_bytes(data)
    finally:
        core.close()
    # Pair must now bind its constructor before Clone. NullCall exercises Clone
    # directly so the same three failures still reach the original binding site.
    pair_errors = {
        "missing": "IL_0010: incomplete version dependencies",
        "signature": "IL_0015: unbound external method",
        "layout": "IL_0010: unverified version layout",
    }
    for name, images, test in (("missing", fx[:1], caller), ("signature", fx, wrong),
                               ("layout", [fx[0], wrong_core], caller)):
        names = ("Pair", "NullCall")
        values, _, frames = capture(hosts, images, out, test, name, names, oracle)
        require(not frames, name + " executed before refusal")
        for entry in names:
            for x, expected in zip(INPUTS, oracle[entry], strict=True):
                sentinel = 2147483647 if expected == -2147483648 else -2147483648
                require(values[entry, x] == (sentinel, 5), f"{name} accepted {entry} input {x}")
        reason = "unverified record layout" if name == "layout" else "unbound external method"
        log = (out / (name + ".priority_plain.log")).read_text(encoding="utf-8")
        require(log.count(pair_errors[name] + " [VersionObjects.dll!Entry.Pair]") == len(INPUTS) and
                log.count("IL_0003: " + reason + " [VersionObjects.dll!Entry.NullCall]") == len(INPUTS),
                name + " refused at the wrong site")
    print("PASS missing image, wrong return signature and altered private field")


def verify(hosts, runtime, out, baseline=None):
    out.mkdir(parents=True)
    require(subprocess.check_output(["dotnet", "--version"], cwd=out, text=True, timeout=60).strip() == "10.0.403",
            "wrong SDK")
    fx = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in fx), "wrong framework")
    source = Path(__file__).with_name("VersionObjects.cs").read_text(encoding="utf-8")
    caller, oracle = reference(out, "VersionObjects", source, NAMES)
    if baseline:
        before, _, _ = capture(baseline, fx, out, caller, "before", NAMES, oracle)
        for name in NAMES:
            for x, expected in zip(INPUTS, oracle[name], strict=True):
                sentinel = 2147483647 if expected == -2147483648 else -2147483648
                require(before[name, x] == (sentinel, 5), "unexpected baseline " + name)
        log = (out / "before.priority_plain.log").read_text(encoding="utf-8")
        require(log.count("unbound external method") == 12 * len(INPUTS)
                and log.count("unsupported cast target") == len(INPUTS), "wrong baseline cause")
    for label, images in (("forward", fx), ("reverse", fx[::-1])):
        check(*capture(hosts, images, out, caller, label, NAMES, oracle), caller, oracle, fx[1])
    rejected(hosts, fx, out, caller, oracle)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("hosts", "runtime", "out", "baseline"):
        parser.add_argument("--" + option, type=Path, required=option != "baseline")
    verify(**{k: p.resolve() if p else None for k, p in vars(parser.parse_args()).items()})
