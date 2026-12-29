"""Check actual sizeof and volatile dispatches independently of CSharp14.dll."""

import argparse
from pathlib import Path
import subprocess


# Layout values independently checked by ../sizeof_exec/Oracle. These are
# local TypeDefs only. Generic ValueTuple cases belong to that suite.
SIZES = {
    "EmptySize": 1, "NaturalSize": 12, "PackedOneSize": 7, "PackedTwoSize": 8,
    "ExplicitSize": 13, "NestedSize": 24, "WithEmptySize": 3, "PairSize": 8,
    "TripleSize": 12, "QuadSize": 16,
}

# Each entry starts in a separate process with Cell = 0. From the source in
# ../volatile_exec/fixture, Cycle(7) returns 7 * 31 + (7 * 3 + 1).
VOLATILE = (
    ("Read", 0, 0, 1, 0),
    ("WriteAndRead", -3, -3, 1, 1),
    ("Cycle", 7, 239, 3, 2),
    ("Fault", 1, 1, 2, 1),
)


def execute(driver, dll, owner, method, expected, *args):
    output = subprocess.check_output(
        [driver.resolve(), dll, owner, method, str(expected), *map(str, args)],
        text=True, timeout=30,
    )
    entry, *rows = output.splitlines()
    if entry != f"entry {method} {expected}":
        raise ValueError(f"{method} returned unexpected result")
    visits = {}
    for row in rows:
        label, op, total, flag, prefixed = row.split()
        opcode = int(op, 16)
        if label != "visit" or flag != "volatile" or opcode in visits:
            raise ValueError(f"{method} unexpected trace {row}")
        visits[opcode] = (int(total), int(prefixed))
    return visits


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("driver", type=Path)
    parser.add_argument("size_dll", type=Path)
    parser.add_argument("volatile_dll", type=Path)
    args = parser.parse_args()
    for method, size in SIZES.items():
        visits = execute(args.driver, args.size_dll, "SizeCases", method, size)
        if visits != {0xFE1C: (1, 0), 0x2A: (1, 0)}:
            raise ValueError(f"{method} expected one sizeof and ret, got {visits}")
        print(f"{method} = {size}, sizeof 1")
    for method, value, result, loads, stores in VOLATILE:
        visits = execute(args.driver, args.volatile_dll, "VolatileCases", method, result, value)
        if (visits.get(0x7E) != (loads, loads) or
                visits.get(0x80, (0, 0)) != (stores, stores) or
                sum(prefix for _, prefix in visits.values()) != loads + stores):
            raise ValueError(f"{method} unexpected volatile accesses {visits}")
        print(f"{method}({value}) = {result}, volatile loads {loads}, stores {stores}")


if __name__ == "__main__":
    main()
