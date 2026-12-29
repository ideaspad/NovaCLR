"""Audit .31 Microsoft reference projections and optionally compare a frozen .29 run."""

import argparse
from pathlib import Path
import shutil
import tempfile

from check_pair import require
from priority_wasm import INPUTS, expected
from wasm import digest


TABLES = ("cases.tsv", "lf.tsv", "x86.tsv", "x86-lf.tsv")
ROW = "Math31Cases\tNative\t"


def reject_changes(pair):
    # Change both newline versions in lockstep. Equality between the
    # projections alone must not hide a changed NFloat formatting value.
    rejected = 0
    with tempfile.TemporaryDirectory() as temp:
        folder = Path(temp)
        for name in TABLES:
            shutil.copyfile(pair / name, folder / name)
        for group in (TABLES[:2], TABLES[2:], TABLES):
            for column in range(2, 2 + len(INPUTS)):
                for name in group:
                    rows = (pair / name).read_text(encoding="utf-8").splitlines()
                    index, = [i for i, row in enumerate(rows) if row.startswith(ROW)]
                    cells = rows[index].split("\t")
                    cells[column] = str(int(cells[column]) ^ 1)
                    rows[index] = "\t".join(cells)
                    (folder / name).write_text("\n".join(rows) + "\n", encoding="utf-8")
                try:
                    expected(folder, 3921, True)
                except ValueError as exc:
                    require("NFloat decimal formatting for pointer width" in str(exc), str(exc))
                    rejected += 1
                else:
                    raise ValueError("accepted changed NFloat reference")
                for name in group:
                    shutil.copyfile(pair / name, folder / name)
    require(rejected == 15, "mutation count")
    return rejected


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--pair", required=True, type=Path)
    parser.add_argument("--previous", type=Path, help="original .29 priority-pair folder")
    args = parser.parse_args()
    _, raw, lf = expected(args.pair, 3921, True)
    extra = [row for row in raw if row.startswith("Math31Cases::Native ")]
    require(len(extra) == 1 and " input=2147483647 " in extra[0], "NFloat rounding")
    require(len(raw) - len(lf) == 60 and len(lf) == 120, ".31 width and newline deltas")
    if args.previous:
        require(digest(args.previous / "summary.json") ==
                "65c41d74a11dedd259e14e3602a630d9d28dda422ce032333f200af35d9f73cf",
                ".29 priority summary")
        _, prior_raw, prior_lf = expected(args.previous, 3805, True)
        require(prior_lf == lf and [row for row in raw if row not in extra] == prior_raw,
                "historical differences changed")
        print(".29 retained 59 width and 120 newline differences")
    print(".31 retained 60 width and 120 newline differences, rejected", reject_changes(args.pair), "mutations")


if __name__ == "__main__":
    main()

