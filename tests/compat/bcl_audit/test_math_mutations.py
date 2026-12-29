"""Test structural and archive mismatches on either reviewed math_cases.py observer.

python -B tests/compat/bcl_audit/test_math_mutations.py --out CAPTURE --runtime FX [--report NEW_FILE]
Requires Python 3.11, .NET SDK 10.0.403 and Windows x64 .NET 10.0.14. Exit 0
requires a valid baseline, a specific rejection for each mutation, unchanged
inputs and identical method and summary results after recovery.
"""
import argparse
from functools import cache
from itertools import pairwise
from pathlib import Path
import tempfile
from unittest.mock import patch

import math_proof as proof
from migration import require


INPUTS = ("caller/bin/Release/net10.0/MathCases.dll", "cases.tsv", "managed.tsv",
          "dispatch.tsv", "plain.log", "audit.log")


def replace(row, column, value):
    return row[:column] + [value] + row[column + 1:]


def mutations(events):
    # The first invocation is a simple return. Keep both rows of the pair
    # consistent so the image and IL checks run after structural checks.
    start, end = events[:2]
    require(start[:-1] == end[:-1] and (start[-1], end[-1]) == ("enter", "return"),
            "expected a leaf as the first numeric root")

    def pair(column, value):
        return [replace(start, column, value), replace(end, column, value)] + events[2:]

    def change(predicate, column, value):
        return [replace(row, column, value) if predicate(row) else row for row in events]

    yield "truncate", events[:-1], "truncated typed frame"
    yield "drop root", events[2:], "missing typed roots"
    yield "duplicate root", events[:2] + events, "missing typed roots"
    yield "caller digest", pair(1, "a" * 64), "wrong root at"
    yield "target digest", pair(5, "b" * 64), "foreign target image"
    yield "caller IL", pair(3, "IL_0000"), "wrong root at"
    yield "throw IL", change(lambda r: r[8] == "throw", 3, "IL_0000"), "missing or misplaced edge"
    # The Int16 and Int32 instantiations share a MethodDef in this patch.
    yield "MethodSpec", change(lambda r: r[4] == "2B00017B", 4, "2B00017A"), "wrong call at System.Math::Clamp"
    yield "MethodDef name", change(lambda r: r[6] == "06000693", 7, "System.Math::Other"), "wrong target MethodDef"
    for name in ("System.SR::GetResourceString", "System.Runtime.Intrinsics.Vector128::get_IsHardwareAccelerated",
                 "System.ArgumentException::.ctor"):
        # Drop one observation, retaining the service elsewhere in the capture.
        i = next(i for i, row in enumerate(events) if row[7:] == [name, "service"])
        yield "omit " + name, events[:i] + events[i + 1:], "missing or misplaced edge"
    returned = change(lambda r: r[1] == start[1] and r[8] == "unwind", 8, "return")
    yield "unwind as return", returned, "exception outcome mismatch"

    # Replace the complete getter subtree, leaving a structurally valid service
    # edge at the right call site. Only the IL/service distinction is wrong.
    i = next(i for i, row in enumerate(events) if row[7:] == ["System.SR::get_Argument_MinMaxValue", "enter"])
    require(events[i + 1][7:] == ["System.SR::GetResourceString", "service"] and
            events[i + 2] == replace(events[i], 8, "return"), "unexpected resource getter subtree")
    fake = events[:i] + [replace(events[i], 8, "service")] + events[i + 3:]
    yield "IL frame as service", fake, "IL frame replaced with a service"


def swap_branches(events):
    """Exchange two complete successful trees with the same root but different paths."""
    frames = list(proof.parse_events(events))
    for index, (first, second) in enumerate(pairwise(frames)):
        if (first.row == second.row and first.outcome == second.outcome == "return"
                and first.children != second.children):
            frames[index], frames[index + 1] = second, first
            return [[*event.row, event.event] for frame in frames for event in frame.events()]
    raise ValueError("missing pair of distinct successful branches in one wrapper")


def verify(capture, runtime):
    fx = proof.framework(runtime)
    original = {name: (capture / name).read_bytes() for name in INPUTS}
    lines = []
    # Only the two TSVs change. Cache the original PEReader results for the
    # same immutable images and exact token set, never the event validator.
    reader = cache(proof.metadata)

    def metadata(caller, images, tokens):
        return reader(caller, tuple(images), frozenset(tokens))

    with (tempfile.TemporaryDirectory(prefix="novaclr-math-mutations-") as temp,
          patch.object(proof, "metadata", metadata)):
        work = Path(temp)
        for name, data in original.items():
            path = work / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
        baseline = proof.validate(work, fx)
        proof.verify_archive(*baseline)

        def reject(name, updated, expected, filename="managed.tsv"):
            path = work / filename
            require(updated != proof.rows(path), f"{name} did not change any rows")
            path.write_bytes("".join("\t".join(row) + "\n" for row in updated).encode("utf-8"))
            try:
                proof.validate(work, fx)
            except ValueError as error:
                require(expected in str(error), f"{name} rejected for the wrong reason: {error}")
                lines.append(f"REJECT {name} | {error}")
            else:
                raise ValueError(f"{name} accepted")
            finally:
                path.write_bytes(original[filename])

        for case in mutations(proof.rows(work / "managed.tsv")):
            reject(*case)
        dispatch = proof.rows(work / "dispatch.tsv")
        wrong = [replace(row, 2, "20000") if row[2] == "20001" else row for row in dispatch]
        reject("dispatch status", wrong, "dispatch and typed evidence disagree", "dispatch.tsv")
        current = baseline[1]["caller"] == proof.CALLER
        other = proof.LEGACY_CALLER if current else proof.CALLER
        roots = proof.rows(work / "managed.tsv")
        mixed = [replace(row, 1, other) if row[1] == baseline[1]["caller"] else row for row in roots]
        reject("other caller", mixed, "wrong root at")

        # Do not accept one signed conversion as evidence for a pair of
        # GetBytes/ToIntXX calls, even when all 910 returned words agree.
        for width, array, signed, read in (("Single", "08", "38", "1E"), ("Double", "09", "3A", "20")):
            old, new = (array, signed) if current else (signed, array)
            index = next(i for i, row in enumerate(dispatch) if row[2:4] == ["100A3", "000000" + old])
            altered = dispatch.copy()
            altered[index] = replace(dispatch[index], 3, "000000" + new)
            reject(f"wrong {width} observer", altered, "dispatch and typed evidence disagree", "dispatch.tsv")
            if current:
                require(dispatch[index + 2][2:4] == ["100A3", "000000" + read], "missing observation pair")
                dropped = dispatch[:index + 1] + dispatch[index + 3:]
                reject(f"missing {width} read", dropped, "dispatch and typed evidence disagree", "dispatch.tsv")

        def reject_archive(name, result, expected):
            try:
                proof.verify_archive(*result)
            except ValueError as error:
                require(expected in str(error), f"{name} rejected for the wrong reason: {error}")
                lines.append(f"REJECT {name} | {error}")
            else:
                raise ValueError(f"{name} accepted")

        methods, summary = baseline
        path = work / "managed.tsv"
        swapped = swap_branches(proof.rows(path))
        path.write_bytes("".join("\t".join(row) + "\n" for row in swapped).encode("utf-8"))
        try:
            # The IL, outcomes, method table and all counts must still agree.
            changed, observed = proof.validate(work, fx)
            require(changed == methods and observed["managed"] != summary["managed"] and
                    observed == {**summary, "managed": observed["managed"]}, "unexpected branch swap effects")
            reject_archive("swap successful branches", (changed, observed), "math-summary.json")
        finally:
            path.write_bytes(original["managed.tsv"])
        reject_archive("other observer summary", (methods, {**summary, "caller": other}), "math-summary.json")
        wrong = {**summary, "returns": summary["returns"] + 1}
        reject_archive("summary count", (methods, wrong), "math-summary.json")
        altered = [replace(methods[0], 4, methods[0][4] + 1), *methods[1:]]
        reject_archive("method count", (altered, summary), "math-methods.tsv")
        recovered = proof.validate(work, fx)
        proof.verify_archive(*recovered)
        require(len(lines) == (24 if current else 22) and recovered == baseline, "incomplete checks or recovery drift")

    for name, data in original.items():
        require((capture / name).read_bytes() == data, f"input changed during replay: {name}")
    lines.append(f"PASS {len(lines)} rejections and exact recovery, managed SHA-256 {baseline[1]['managed']}")
    return "\n".join(lines) + "\n"


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--runtime", required=True, type=Path)
    parser.add_argument("--report", type=Path)
    args = parser.parse_args()
    capture = args.out.resolve()
    if args.report:
        require(not args.report.resolve().is_relative_to(capture), "put the report outside the capture")
        require(not args.report.exists(), "report already exists")
    result = verify(capture, args.runtime.resolve())
    if args.report:
        args.report.parent.mkdir(parents=True, exist_ok=True)
        with args.report.open("x", encoding="utf-8", newline="\n") as stream:
            stream.write(result)
    print(result, end="")
