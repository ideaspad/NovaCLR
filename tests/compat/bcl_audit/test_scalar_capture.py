"""Check the phase 2 return sites in an existing scalar_cases.py capture.

Run from the repository root with --capture DIRECTORY --runtime FX.
Only the four image identities can change across independent builds.
"""
import argparse
import csv
import hashlib
from pathlib import Path

from migration import require
from scalar_cases import framework, verify_returns

PROFILE = Path("docs/evidence/bcl-phase2/managed.tsv")
PROFILE_SHA256 = "7531d0f70686649b803407829077fdf34d3716c51358718cef4010947f4fb2df"


def records(path):
    with path.open(encoding="utf-8", newline="") as stream:
        return list(csv.reader(stream, delimiter="\t"))


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def approved(caller, middle, tail, core):
    require(digest(PROFILE) == PROFILE_SHA256, "unreviewed scalar site profile")
    rows = records(PROFILE)
    # The first four Chain returns unwind in CoreLib, Tail, Middle and Client.
    chain = [r for r in rows if r[0] == "Entry::Chain"][:4]
    identities = {row[1]: digest(path)
                  for row, path in zip(chain, (core, tail, middle, caller), strict=True)}
    require(len(identities) == len(set(identities.values())) == 4, "ambiguous image")
    require(identities[chain[0][1]] == chain[0][1], "wrong CoreLib")
    for row in rows:
        row[1], row[5] = identities[row[1]], identities[row[5]]
    return rows


def check(rows, expected):
    require(len(rows) == len(expected), "wrong return count")
    for index, pair in enumerate(zip(rows, expected, strict=True), 1):
        actual, want = pair
        require(actual == want, f"wrong return, image or site at line {index} ({want[0]})")


def controls(rows, expected):
    i = next(i for i, r in enumerate(rows) if r[0] == "Entry::Chain" and r[7] == "Second.Calc::Map")
    j = next(i for i, r in enumerate(rows) if r[0] == "Entry::TypedChain" and r[7] == "Second.Calc::Map")
    for label, at, column, value in [
        ("missing parent", i, None, []),
        ("reordered returns", i - 1, None, [rows[i], rows[i - 1]]),
        ("wrong target", i, 6, "06000002"),
        ("same RID in other image", i, 5, rows[i - 1][5]),
        ("wrong scalar IL", i, 3, "IL_0002"),
        ("wrong scalar MemberRef", i, 4, "0A000012"),
        ("wrong typed IL", j, 3, "IL_0002"),
    ]:
        altered = [r.copy() for r in rows]
        if column is None:
            altered[at:at + max(1, len(value))] = value
        else:
            altered[at][column] = value
        require(altered != rows, "ineffective control " + label)
        try:
            check(altered, expected)
        except ValueError as error:
            print("REJECT", label, error)
        else:
            raise ValueError("accepted " + label)


def verify(capture, runtime):
    def assembly(folder, name):
        return capture / folder / "bin/Release/net10.0" / (name + ".dll")

    caller = assembly("caller", "Client")
    middle, tail = assembly("middle", "Middle"), assembly("tail", "Tail")
    facade, core = framework(runtime)
    trace = capture / "managed.tsv"
    dispatch = verify_returns(trace, [middle, tail, facade, core], caller)
    require(dispatch == records(capture / "after.tsv"), "typed dispatch mismatch")
    rows, expected = records(trace), approved(caller, middle, tail, core)
    check(rows, expected)
    controls(rows, expected)
    check(records(trace), expected)
    print("PASS 150 ordered returns, 45 typed dispatch pairs, 7 controls and restored capture")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--capture", type=Path, required=True)
    parser.add_argument("--runtime", type=Path, required=True)
    args = parser.parse_args()
    verify(args.capture, args.runtime)
