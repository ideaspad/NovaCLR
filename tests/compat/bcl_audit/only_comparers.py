"""Check DateOnly and TimeOnly defaults with the .NET 10.0.14 x64 binaries.

python -B tests/compat/bcl_audit/only_comparers.py --hosts HOSTS --runtime FX --out NEW
Optional --source PATH selects OnlyComparers.cs and --baseline HOSTS checks the pre-change rejection.
"""
import argparse
from contextlib import closing
from pathlib import Path

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from joint_pe import Image
from list_add import COLLECTIONS
from list_add_linked import reference
from migration import require
from time_comparers import bindings, token, verify_comparer_frames


DAY, CLOCK = "DateOnly", "TimeOnly"
SETUP = {"Day": (DAY, 0x1063, 0x105E), "Clock": (CLOCK, 0x24C5)}
DE, CE, DC, CC = (DAY, 0xA2BE), (CLOCK, 0xA2BE), (DAY, 0xA2B0), (CLOCK, 0xA2B0)
DAY_EQ, CLOCK_EQ = (DAY, 0xA2CD, 0x1079), (CLOCK, 0xA2CD, 0x24E8)
DAY_HASH, CLOCK_HASH = (DAY, 0xA2CE, 0x107B), (CLOCK, 0xA2CE, 0x24EA)
DAY_CMP, CLOCK_CMP = (DAY, 0xA303, 0x1077, 0x27E0), (CLOCK, 0xA303, 0x24E6, 0x2871)
ROOTS = {
    "DayEquals": (DE, "Day", "Day", DAY_EQ),
    "ClockEquals": (CE, "Clock", "Clock", CLOCK_EQ),
    "DayHash": (DE, "Day", DAY_HASH),
    "ClockHash": (CE, "Clock", CLOCK_HASH),
    "DayOrder": (DC, "Day", "Day", DAY_CMP),
    "ClockOrder": (CC, "Clock", "Clock", CLOCK_CMP),
    "Repeated": (DC, DC, CE, CE),
    "Distinct": (DC, CC, DE, CE, CC, CE, DC, DE),
    "Retained": (DE, CC, "Day", DAY_HASH, "Clock", "Clock", CLOCK_CMP, DE, CC),
    "Mixed": (DC, CE, "Day", "Day", DAY_CMP, "Clock", "Clock", CLOCK_EQ, "Clock", CLOCK_HASH),
}
NAMES = tuple(ROOTS)


def reject_invalid(hosts, fx, out, caller, oracle, client, core):
    def reject(label, libraries, source=caller, names=NAMES, expected=5):
        values, traces, frames = capture(hosts, libraries, out, source, label, names, oracle)
        require(not traces and not frames and all(code == expected for _, code in values.values()),
                label + " must fail before execution")

    reject("no-core", [fx[0], fx[2]])
    reject("no-collections", fx[:2])
    # Alter only private host inputs. Leave the oracle and installed assemblies intact.
    image = fx[1].read_bytes()
    clone = out / "invalid-comparer.dll"
    try:
        for label, name, rid, offset, before, after in (
                ("wrong-field", "DayEquals", 0xA2C7, 21, "931f000a", "901f000a"),
                ("wrong-box", "ClockHash", 0xA2CE, 2, "0400001b", "0200001b"),
                ("wrong-prefix", "DayEquals", 0xA2CD, 21, "0400001b", "0200001b"),
                ("wrong-interface", "ClockOrder", 0xA303, 26, "711f000a", "801b000a")):
            header = core.offset(core.method(token(rid)).rva)
            size = 1 if image[header] & 3 == 2 else 4 * (core.u16(header) >> 12)
            pos = header + size + offset
            require(image[pos:pos + 4].hex() == before, "wrong mutation site")
            clone.write_bytes(image[:pos] + bytes.fromhex(after) + image[pos + 4:])
            reject(label, [fx[0], clone, fx[2]], names=(name,))
        # Replace only a closed getter. Its consumer must retain the original receiver type.
        methods = {body.name: body.code for i in range(1, client.counts[6] + 1)
                   if (body := client.method(token(i))).owner == "Entry"}
        source = caller.read_bytes()
        for original, other in (("DayHash", "ClockHash"), ("ClockOrder", "DayOrder")):
            a, b = methods[original], methods[other]
            require(a[0] == b[0] == 0x28 and a[1:5] != b[1:5] and source.count(a) == 1,
                    "unexpected getter site")
            pos = source.index(a) + 1
            clone.write_bytes(source[:pos] + b[1:5] + source[pos + 4:])
            reject("wrong-receiver-" + original, fx, clone, (original,), 3)
    finally:
        clone.unlink(missing_ok=True)


def verify(hosts, runtime, out, source, baseline):
    out.mkdir(parents=True)
    images = {**IMAGES, "System.Collections.dll": COLLECTIONS}
    fx = [runtime / name for name in images]
    require(all(digest(p) == images[p.name] for p in fx), "unexpected framework")
    caller, oracle = reference(out, "OnlyComparers", source.read_text(encoding="utf-8"), NAMES)
    caller_hash = digest(caller)
    with closing(Image(caller, caller_hash)) as client, closing(Image(fx[1], CORE)) as core:
        if baseline:
            values, traces, frames = capture(baseline, fx, out, caller, "before", NAMES, oracle)
            require(not traces and not frames and all(code == 5 for _, code in values.values()),
                    "unexpected baseline route")
        bound = bindings(core, ((0x107B, DAY), (0x24EA, CLOCK)))
        for order, libraries in (("forward", fx), ("reverse", fx[::-1])):
            values, traces, frames = capture(hosts, libraries, out, caller, order, NAMES, oracle, **bound)
            require(all(values[n, x] == (v, 0) for n in NAMES for x, v in zip(INPUTS, oracle[n], strict=True)),
                    order + " returned unexpected results")
            require(not any(row[2] in ("100CA", "100D9") for row in traces), "unexpected native time call")
            expected = ((name, item) for name in NAMES for _ in INPUTS for item in ROOTS[name])
            verify_comparer_frames(frames, traces, client, caller_hash, core, expected, SETUP, {DE, CE, DC, CC})
        reject_invalid(hosts, fx, out, caller, oracle, client, core)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("--hosts", "--runtime", "--out"):
        parser.add_argument(option, required=True, type=Path)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("OnlyComparers.cs"))
    parser.add_argument("--baseline", type=Path)
    opts = parser.parse_args()
    verify(opts.hosts, opts.runtime, opts.out, opts.source, opts.baseline)
