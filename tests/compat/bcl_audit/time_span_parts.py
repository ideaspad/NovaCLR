"""Validate the five compound TimeSpan factories and their signed Int128 dependencies.

Requires Python 3.11+, SDK 10.0.403, .NET 10.0.14 x64 and matching plain/audit hosts.
python -B tests/compat/bcl_audit/time_span_parts.py --hosts HOSTS --runtime FX --out NEW
Use --source CS for an external fixture, --baseline HOSTS to check the previous
dispatch, and --budget EXE for the optional time_span_parts_budget.cpp probe.
Nonzero exit indicates a build, value, provenance, rejection or limit failure.
"""
import argparse
from contextlib import closing
from pathlib import Path
import subprocess

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from list_add_linked import reference
from migration import require
from time_span_operators import member
from joint_pe import Image


# RIDs apply only after the framework digest check.
FACTORIES = {
    "Days": (0x253A, 6), "Hours": (0x253C, 5), "Minutes": (0x253E, 4),
    "Seconds": (0x2540, 3), "Milliseconds": (0x2542, 2), "Endpoints": (0x2542, 2),
    "Range": (0x2540, 3), "Recovery": (0x253E, 4),
}
NAMES = tuple(FACTORIES)
CTOR, ADD, EXTEND = 0x177C, 0x17C1, 0x17BA
PRODUCT = (0x0641, 0x063F, 0x063E, 0x0699, CTOR)
TICKS = 0x251F


def factory(name, parts, overflow=0):
    rid, count = FACTORIES[parts]
    # Every term except the final microseconds goes through signed BigMul,
    # the unsigned helper, its capability query and the managed fallback.
    terms = PRODUCT + (PRODUCT + (ADD, CTOR)) * (count - 2) + (EXTEND, CTOR, ADD, CTOR)
    services = (0x77FE,) * (count - 1)
    checks = (0x2543, EXTEND, CTOR, 0x17DA)
    if overflow <= 0:
        checks += (EXTEND, CTOR, 0x17D8)
    if overflow:
        return name, rid, terms + checks + (0x2460, 0x22EE), services + (0x1F56, 0x0CA0), (0x2460,)
    return name, rid, terms + checks + (0x179F, 0x2551, 0x251A), services, ()


def expected():
    for name in NAMES:
        for x in INPUTS:
            if name == "Range" and x:
                yield factory(name, name, x)
                yield factory(name, "Milliseconds")
            else:
                yield factory(name, name)
            yield name, TICKS, (), (), ()


def check_frames(frames, traces, client, sha, core):
    entries = []
    for frame, (name, rid, children, services, throws) in zip(frames, expected(), strict=True):
        entry, source, token, il, operand, image, target, label = frame.row
        body = core.method(target)
        require(entry == "Entry::" + name == client.method(token).full_name and source == sha and
                image == CORE and target == f"06{rid:06X}" and body.owner == "System.TimeSpan" and
                label == body.full_name and body.ordinary_il(), str(frame.row))
        member(client, operand, body)
        require(client.site(token, il, operand)[0][:2] == "28", "expected direct call")
        entries.append([entry, il, "28", operand, entry, token])
        observed = {"enter": [], "service": [], "throw": []}
        for event in frame.events():
            if event.event not in observed or event.row == frame.row:
                continue
            root, source, parent, offset, arg, image, child, full_name = event.row
            method = core.method(child)
            require(root == entry and source == image == CORE and method.full_name == full_name, str(event))
            if event.event == "throw":
                require(parent == child and method.code[int(offset[3:], 16)] == 0x7A, "wrong throw site")
            else:
                core.site(parent, offset, arg)
                require(child == arg and (event.event != "enter" or method.ordinary_il()), str(event))
            observed[event.event].append(int(child[2:], 16))
        require(frame.outcome == ("unwind" if throws else "return") and
                (tuple(observed["enter"]), tuple(observed["service"]), tuple(observed["throw"])) ==
                (children, services, throws), f"{entry} unexpected chain {observed}")
    sites = {(row[0], row[1]) for row in entries}
    require([row for row in traces if tuple(row[:2]) in sites] == entries, "missing call or native fallback")
    print(f"PASS {len(entries)} roots, {sum(row[2].count(ADD) for row in expected())} BigMul/add pairs, "
          f"{sum(f.outcome == 'unwind' for f in frames)} exception paths")


def reject_changes(hosts, fx, out, caller, oracle, core):
    # Only NovaCLR sees these temporary images. The oracle always uses the
    # original framework and the same immutable application assembly.
    original = fx[1].read_bytes()
    ctor = core.method("0600177C").code
    require(original.count(ctor) == 1 and ctor[:3] == bytes.fromhex("02047d") and
            ctor[7:10] == bytes.fromhex("02037d"), "unexpected Int128 constructor")
    low = int.from_bytes(ctor[3:7], "little")
    rid = low & 0xFFFFFF
    flags, name, signature = core.row(4, rid)
    require(low >> 24 == 4 and flags == 0x21 and core.string(name) == "_lower" and
            core.blob(signature) == bytes.fromhex("060b"), "unexpected Int128 field")
    fields, stride, _ = core.tables[4]

    def blob_data(method, expected):
        index = core.row(6, method)[4]
        require(core.blob(index) == bytes.fromhex(expected), "unexpected signature")
        return core.streams["#Blob"][0] + index + 1

    changes = (
        ("repeated-field", original.index(ctor) + 10, ctor[3:7], 3),
        ("writable-word", fields + (rid - 1) * stride, bytes((1, 0)), 5),
        ("wrong-output", blob_data(0x063F, "00030a0a0a100a") + 6, bytes((11,)), 5),
        ("wrong-input", blob_data(0x2543, "00011187a41185c0") + 6, bytes.fromhex("87a4"), 5),
    )
    clone = out / "invalid-parts.dll"
    try:
        for group, pos, replacement, status in changes:
            clone.write_bytes(original[:pos] + replacement + original[pos + len(replacement):])
            values, traces, frames = capture(hosts, [fx[0], clone], out, caller, group, ("Milliseconds",), oracle)
            require(not traces and not frames and all(code == status for _, code in values.values()),
                    group + " must be rejected before execution")
    finally:
        clone.unlink(missing_ok=True)


def verify(hosts, runtime, out, baseline, source, budget):
    out.mkdir(parents=True)
    fx = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in fx), "unexpected framework")
    caller, oracle = reference(out, "TimeSpanParts", source.read_text(encoding="utf-8"), NAMES)
    sha = digest(caller)
    wanted = {(n, x): (v, 0) for n in NAMES for x, v in zip(INPUTS, oracle[n])}
    with closing(Image(caller, sha)) as client, closing(Image(fx[1], CORE)) as core:
        if baseline:
            values, traces, frames = capture(baseline, fx, out, caller, "before", NAMES, oracle)
            require(values == wanted and sum(row[2] == "100CA" for row in traces) ==
                    sum(rid != TICKS for _, rid, *_ in expected()) and len(frames) == len(wanted) and
                    all(f.row[7] == "System.TimeSpan::get_Ticks" for f in frames), "unexpected baseline")
        def positive(group, order):
            values, traces, frames = capture(hosts, order, out, caller, group, NAMES, oracle)
            require(values == wanted, "compound TimeSpan result mismatch")
            check_frames(frames, traces, client, sha, core)
            return traces, frames

        initial = positive("forward", fx)
        missing, rejected, frames = capture(hosts, fx[:1], out, caller, "without-core", NAMES, oracle)
        log = (out / "without-core.priority_plain.log").read_text(encoding="utf-8")
        require(not rejected and not frames and all(code == 5 for _, code in missing.values()) and
                log.count("assembly: missing identity") >= len(missing), "missing CoreLib did not fail closed")
        reject_changes(hosts, fx, out, caller, oracle, core)
        require(digest(caller) == sha and all(digest(p) == IMAGES[p.name] for p in fx),
                "changed source assembly")
        require(positive("reverse", fx[::-1]) == initial, "changed trace after rejection")
    if budget:
        result = subprocess.run([budget, *fx, caller, out / "TimeSpanParts.oracle.tsv"],
                                capture_output=True, timeout=180)
        (out / "budget.log").write_bytes(result.stdout + result.stderr)
        require(result.returncode == 0 and result.stdout.count(b"PASS ") == 4, "budget or depth check failed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("hosts", "runtime", "out", "baseline", "budget"):
        parser.add_argument("--" + option, type=Path, required=option in ("hosts", "runtime", "out"))
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("TimeSpanParts.cs"))
    verify(**vars(parser.parse_args()))
