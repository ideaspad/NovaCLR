"""Check original CoreLib guard order and fault sites for numeric matrices.

Use --runtime FRAMEWORK --hosts HOSTS --out NEW with .NET 10.0.14 on x64.
"""

import argparse
from pathlib import Path

from list_add_linked import reference
from numeric_matrix_linked import (
    CLEAR_ERROR, CONSTRAINED, DESTINATION, IMPL, NEGATIVE, RANK, SHORT_SOURCE, SOURCE, replay,
)
from value_array_linked import COPY, MOVE, RANGE, program


ROOTS = {
    "NegativeLength": (COPY,),
    "LengthFirst": (MOVE,),
    "SourceFirst": (CONSTRAINED, CONSTRAINED),
    "Destination": (MOVE,),
    "NonZero": (MOVE, MOVE, CONSTRAINED, MOVE),
    "RankFirst": (CONSTRAINED,),
    "ClearEdges": (RANGE,) * 6,
    "Overflow": (MOVE, MOVE),
}
THROWS = {
    "NegativeLength": (NEGATIVE,),
    "LengthFirst": (NEGATIVE,),
    "SourceFirst": (SOURCE,),
    "Destination": (DESTINATION,),
    "NonZero": (SOURCE, DESTINATION, SHORT_SOURCE),
    "RankFirst": (RANK,),
    "ClearEdges": (CLEAR_ERROR,) * 4,
    # Subtracting the lower bound wraps the signed index. CopyImpl jumps
    # to the extent fault before reading the corresponding NativeLength.
    "Overflow": ((IMPL, "IL_0087", 3), (IMPL, "IL_00C1", 6)),
}


def verify(args):
    args.out.mkdir(parents=True)
    source = program(args.source, "MatrixGuardCases", tuple(ROOTS))
    caller, rows = reference(args.out, "MatrixGuard", source, tuple(ROOTS))
    replay(args, caller, rows, ROOTS, THROWS)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("MatrixGuardCases.cs.in"))
    for key in ("runtime", "hosts", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    verify(parser.parse_args())
