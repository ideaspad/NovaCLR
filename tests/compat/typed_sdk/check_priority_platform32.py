"""Validate native-sized and newline-sensitive .32 operations against independent arithmetic.

Use --pair for the current four reference tables. --previous validates an
existing .31 reference directory separately, preserving historical counts.
"""

import argparse
from pathlib import Path
import shutil
import tempfile

from check_pair import require
from priority_wasm import (INPUTS, checked_c_long_mix, expected, formatted_output,
                           native_alias_mix, native_field_mix, native_generic_size,
                           native_lengths, native_vector_shift)


TABLES = ("cases.tsv", "lf.tsv", "x86.tsv", "x86-lf.tsv")
PROJECT = {
    "Vector32Cases::ShiftSigned": lambda x, bits: native_vector_shift(x, bits, True),
    "Vector32Cases::ShiftUnsigned": lambda x, bits: native_vector_shift(x, bits, False),
    "ComInfo32Cases::AliasedStorage": native_alias_mix,
    "ComInfo32Cases::CheckedConversion": checked_c_long_mix,
    "Layouts32Cases::NativeFields": native_field_mix,
    "Native32Cases::GenericSize": native_generic_size,
    "Native32Cases::Lengths": native_lengths,
}
FORMAT = {
    "JsonNodes32Cases::Formatting": "json",
    "XmlWrite32Cases::Legacy": "legacy",
    "XmlNavigation32Cases::Serialize": "navigation",
    "XmlDom32Cases::Writable": "document",
}


def table(path):
    entries = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        owner, method, *columns = line.split("\t")
        key = owner + "::" + method
        require(key not in entries and len(columns) == len(INPUTS), key)
        entries[key] = list(map(int, columns))
    return entries


def validate(pair):
    tables = [table(pair / name) for name in TABLES]
    for rows in tables:
        require(list(rows) == list(tables[0]), "method order")
    delta = 0
    for key, project in PROJECT.items():
        for rows, bits in zip(tables, (64, 64, 32, 32)):
            require(rows.get(key) == [project(x, bits) for x in INPUTS], "reference " + key)
        delta += sum(project(x, 64) != project(x, 32) for x in INPUTS)
    for key, kind in FORMAT.items():
        for rows, sep in zip(tables, ("\r\n", "\n", "\r\n", "\n")):
            require(rows.get(key) == [formatted_output(x, sep, kind) for x in INPUTS], "reference " + key)
    count = len(tables[0])
    _, raw, lf = expected(pair, count, True)
    require(len(lf) == 120 + len(FORMAT) * len(INPUTS), "newline differences")
    require(len(raw) - len(lf) == 60 + delta, "width differences")
    return count, raw, lf, delta


def reject_changes(pair, count):
    # Mutate corresponding cells together to preserve agreement between
    # platforms. The reference guard must still reject each change.
    rejected = 0
    with tempfile.TemporaryDirectory() as temp:
        folder = Path(temp)
        for name in TABLES:
            shutil.copyfile(pair / name, folder / name)
        for key in (*PROJECT, *FORMAT):
            prefix = key.replace("::", "\t") + "\t"
            if key in FORMAT:
                groups = (TABLES[::2], TABLES[1::2], TABLES)
                message = "indented formatting reference for "
            else:
                groups = (TABLES[:2], TABLES[2:], TABLES)
                message = "native-width reference for "
            for group in groups:
                for column in range(2, 2 + len(INPUTS)):
                    for name in group:
                        rows = (pair / name).read_text(encoding="utf-8").splitlines()
                        index, = [i for i, row in enumerate(rows) if row.startswith(prefix)]
                        cells = rows[index].split("\t")
                        cells[column] = str(int(cells[column]) ^ 1)
                        rows[index] = "\t".join(cells)
                        (folder / name).write_text("\n".join(rows) + "\n", encoding="utf-8")
                    try:
                        expected(folder, count, True)
                    except ValueError as exc:
                        require(message + key in str(exc), str(exc))
                        rejected += 1
                    else:
                        raise ValueError("accepted changed reference " + key)
                    for name in group:
                        shutil.copyfile(pair / name, folder / name)
    require(rejected == 3 * (len(PROJECT) + len(FORMAT)) * len(INPUTS), "mutation count")
    return rejected


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--pair", required=True, type=Path)
    parser.add_argument("--previous", type=Path, help="historical .31 four-table directory")
    args = parser.parse_args()
    count, raw, lf, delta = validate(args.pair)
    if args.previous:
        _, old_raw, old_lf = expected(args.previous, 3921, True)
        require(len(old_raw) == 180 and len(old_lf) == 120, ".31 reference differences")
        added = set(PROJECT) | set(FORMAT)
        require([line for line in raw if line.split()[0] not in added] == old_raw and
                [line for line in lf if line.split()[0] not in FORMAT] == old_lf,
                "historical differences changed")
    print(count, "methods,", delta, "additional width-sensitive inputs,", len(lf), "newline differences")
    print("Rejected", reject_changes(args.pair, count), "modified references")


if __name__ == "__main__":
    main()
