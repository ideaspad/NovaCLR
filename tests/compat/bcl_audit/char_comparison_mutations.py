"""Reject same-width UInt16 substitutions on either side of a Char instance call.

python -B tests/compat/bcl_audit/char_comparison_mutations.py --hosts HOSTS --runtime FX --out NEW
Run against the migrated Windows x64 hosts with SDK 10.0.403 and .NET 10.0.14.
Requires the original fixture in char_comparisons.py. Exit 0 verifies rejection
before dispatch, sentinel preservation and recovery on the unchanged DLL.
"""
import argparse
from pathlib import Path

from char_comparisons import OPS, prepare
from decimal_cases import CORE, INPUTS, digest, invoke
from migration import require
from scalar_cases import framework


def replace_char(image, signature):
    # A length-prefixed signature in the generated caller's #Blob heap.
    # Reject layout drift or ambiguous matches before changing the clone.
    original = bytes.fromhex(signature)
    require(image.count(original) == 1 and original[-1] == 3, "ambiguous signature " + signature)
    return image.replace(original, original[:-1] + b"\x07")


def verify(hosts, runtime, out):
    fx = framework(runtime)
    out.mkdir(parents=True)
    caller, rows, sites, kinds = prepare(out)
    rows = {name: row for name, row in rows.items() if kinds[name][1] == "Local"}
    require(len(rows) == 6, "local comparison inventory")
    image = caller.read_bytes()
    original = digest(caller)
    parameter = image
    for _, _, signature, _ in OPS.values():
        parameter = replace_char(parameter, "04" + signature)
    receiver = replace_char(image, "03070103")  # LOCAL_SIG, one Char
    for label, modified, status in (("parameter", parameter, 5), ("receiver", receiver, 3)):
        clone = out / label / caller.name
        clone.parent.mkdir()
        clone.write_bytes(modified)
        actual, dispatch, frames = invoke(hosts, out, label, fx, clone, rows)
        for name in rows:
            for x in INPUTS:
                require(actual[name, x] == (-2147483648, status), f"{label}/{name}/{x} status or sentinel")
        require(not dispatch and not frames.read_bytes(), label + " unexpected dispatch")
        print("PASS", label, len(actual), "status", status, flush=True)

    require(digest(caller) == original, "original fixture changed")
    actual, dispatch, frames = invoke(hosts, out, "recovery", fx[::-1], caller, rows)
    expected, events = [], []
    for name, values in rows.items():
        for x, value in zip(INPUTS, values, strict=True):
            require(actual[name, x] == (value, 0), f"recovery/{name}/{x}")
        method, il, opcode, raw, token, target = sites[name]
        entry = "Entry::" + name
        expected.extend([[entry, il, opcode, raw, entry, method],
                         [target, il, "20000", token, entry, method]] * len(INPUTS))
        frame = [entry, original, method, il, raw, CORE, token, target]
        events.extend([frame + ["enter"], frame + ["return"]] * len(INPUTS))
    observed = [line.split("\t") for line in frames.read_text(encoding="ascii").splitlines()]
    require(dispatch == expected and observed == events, "wrong recovery path")
    print("PASS recovery", len(actual), "events", len(observed))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("hosts", "runtime", "out"):
        parser.add_argument("--" + arg, type=Path, required=True)
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve())
