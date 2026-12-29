"""Check C# 14 integer tuple constructors against Windows x64 .NET 10.0.14.

python -B tests/compat/bcl_audit/integer_tuple_ctor.py --hosts DIR --runtime FX --out NEW
Use --source FILE for a separate IntegerTupleCtorCases.cs fixture.
"""
import argparse
from contextlib import closing
from pathlib import Path

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from list_add_linked import reference
from migration import require
from joint_pe import Image


# MethodDef and MemberRef operands below belong to the digest-checked CoreLib.
TOKEN = "06002A7F"
CTOR = "System.ValueTuple`2::.ctor"
SIG = bytes.fromhex("20020113001301")
BODY = bytes.fromhex("02037d8a0e000a02047d8b0e000a2a")
LOW, HIGH, NARROW = bytes.fromhex("080a"), bytes.fromhex("0a08"), bytes.fromhex("0808")
CASES = {
    "LowHigh": (LOW,), "HighLow": (HIGH,), "Narrow": (NARROW,),
    "BothOrders": (LOW, HIGH), "Zero": (HIGH,), "Returned": (LOW,),
    "Nested": (LOW, HIGH, None), "Control": (),
}
NAMES = tuple(CASES)


def constructed_type(client, name):
    refs = [rid for rid in range(1, client.counts[1] + 1)
            if tuple(client.string(i) for i in client.row(1, rid)[1:]) == (name, "System")]
    require(len(refs) == 1 and refs[0] < 32, "expected one short TypeRef for " + name)
    return (refs[0] << 2) | 1


def replace_spec(client, app, original, replacement):
    # Edit only the TypeSpec blob. The caller's LocalSig and MethodDef
    # signatures keep the original declaration for independent checking.
    require(len(original) == len(replacement) < 128, "unexpected TypeSpec length")
    specs = [client.blob(client.row(27, i)[0]) for i in range(1, client.counts[27] + 1)]
    prefix = bytes([len(original)])
    require(specs.count(original) == app.count(prefix + original) == 1, "ambiguous TypeSpec")
    return app.replace(prefix + original, prefix + replacement)


def check_events(client, caller_hash, target_hash, names, traces, frames):
    expected = [(name, shape) for name in names for _ in INPUTS for shape in CASES[name]]
    require(not any(row[2] == "10085" for row in traces), "legacy constructor dispatch")
    calls = [row for row in traces if row[2] == "20000"]
    require(len(frames) == len(calls) == len(expected), "missing or surplus constructor calls")
    for (name, fields), raw, frame in zip(expected, calls, frames):
        entry, source, caller, site, operand, target, token, method = frame.row
        require(entry == "Entry::" + name and source == caller_hash and target == target_hash and
                (token, method) == (TOKEN, CTOR) and frame.outcome == "return" and not frame.children and
                raw == [CTOR, site, "20000", TOKEN, entry, caller], "wrong constructor frame")
        il = bytes.fromhex(client.site(caller, site, operand)[0])
        opcode = 0x73 if name in ("Returned", "Nested") else 0x28
        require(operand.startswith("0A") and len(il) == 5 and il[0] == opcode, "wrong call opcode")
        parent, member, signature = client.row(10, int(operand[2:], 16))
        require(parent & 7 == 4 and client.string(member) == ".ctor" and client.blob(signature) == SIG,
                "invalid constructor MemberRef")
        spec = client.blob(client.row(27, parent >> 3)[0])
        require(spec[:2] == bytes.fromhex("1511") and spec[2] & 3 == 1 and spec[2] < 128 and spec[3] == 2,
                "expected a closed two-argument value type")
        scope, owner, namespace = client.row(1, spec[2] >> 2)
        require(scope & 3 == 2 and client.string(client.row(35, scope >> 2)[6]) == "System.Runtime" and
                client.string(owner) == "ValueTuple`2" and client.string(namespace) == "System",
                "wrong constructor owner")
        expected_fields = fields if fields is not None else spec[:4] + LOW + spec[:4] + HIGH
        require(spec[4:] == expected_fields, "wrong closed tuple fields")


def verify(hosts, runtime, out, source):
    out.mkdir(parents=True)
    fx = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in fx), "unexpected framework")
    with closing(Image(fx[1], CORE)) as core:
        ctor = core.method(TOKEN)
        require(ctor.full_name == CTOR and ctor.ordinary_il() and ctor.signature == SIG and ctor.code == BODY,
                "wrong constructor definition")
    caller, oracle = reference(out, "IntegerTupleCtor", source.read_text(encoding="utf-8"), NAMES)
    caller_hash = digest(caller)
    with closing(Image(caller, caller_hash)) as client:
        def positive(group, libraries, names=NAMES, expected=oracle):
            values, traces, frames = capture(hosts, libraries, out, caller, group, names, expected)
            require(all(values[n, x] == (v, 0) for n in names for x, v in zip(INPUTS, expected[n])),
                    group + " incorrect tuple values")
            check_events(client, caller_hash, digest(libraries[1]), names, traces, frames)

        positive("official", fx)

        # Change only private probe images. The oracle always uses the original framework.
        patch = out / "variant.dll"
        altered = [fx[0], patch]

        def reject(group, libraries, app, status, names):
            names = (*names, "Control")
            values, traces, frames = capture(hosts, libraries, out, app, group, names, oracle)
            require(not frames and not traces, group + " started execution before rejection")
            require(all(values[n, x] == ((v, 0) if n == "Control" else (-2147483648, status))
                        for n in names for x, v in zip(INPUTS, oracle[n])),
                    group + " failure status, output sentinel or recovery differs")

        body = fx[1].read_bytes()
        app = caller.read_bytes()
        require(body.count(BODY) == 1 and app.count(SIG) == 1, "ambiguous probe mutation")
        try:
            patch.write_bytes(app.replace(SIG, SIG[:-1] + bytes(1)))
            reject("wrong_var", fx, patch, 5, ("LowHigh", "HighLow", "Narrow"))

            head = bytes([0x15, 0x11, constructed_type(client, "ValueTuple`2"), 2])
            patch.write_bytes(replace_spec(client, app, head + LOW, head + bytes([8, 11])))
            reject("unsigned64", fx, patch, 5, ("LowHigh",))

            outer = head + head + LOW
            nested = outer + head + HIGH
            patch.write_bytes(replace_spec(client, app, nested, outer + head + LOW))
            reject("nested_order", fx, patch, 3, ("Nested",))
            other = bytes([0x15, 0x11, constructed_type(client, "Converter`2"), 2])
            patch.write_bytes(replace_spec(client, app, nested, outer + other + HIGH))
            reject("nested_owner", fx, patch, 5, ("Nested",))

            duplicate = BODY[:10] + BODY[3:7] + BODY[-1:]
            patch.write_bytes(body.replace(BODY, duplicate))
            reject("same_field", altered, caller, 3, ("LowHigh", "HighLow", "Narrow"))

            # Writing Item2 before Item1 preserves the logical field order, including nested values.
            patch.write_bytes(body.replace(BODY, BODY[7:14] + BODY[:7] + BODY[-1:]))
            positive("reverse_stores", altered)

            # Swapping ldarg only is illegal for unequal widths and observable for Int32 pairs.
            swapped = BODY[:1] + bytes([4]) + BODY[2:8] + bytes([3]) + BODY[9:]
            patch.write_bytes(body.replace(BODY, swapped))
            reject("wrong_width", altered, caller, 3, ("LowHigh", "HighLow"))
            changed = [((x * 13 + ~x + 2**31) % 2**32) - 2**31 for x in INPUTS]
            require(changed != oracle["Narrow"], "swapped arguments did not affect the witness")
            positive("swapped_args", altered, ("Narrow",), {"Narrow": changed})
        finally:
            patch.unlink(missing_ok=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("--hosts", "--runtime", "--out"):
        parser.add_argument(option, required=True, type=Path)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("IntegerTupleCtorCases.cs"))
    args = parser.parse_args()
    verify(args.hosts, args.runtime, args.out, args.source)
