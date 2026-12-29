"""Reject corrupted rows using the actual pre/post three-entry samples."""
from decimal_cases import CORE
from migration import require


def check(before, after, dispatch, managed, sites):
    def records(folder, file):
        return (folder / file).read_bytes().splitlines(keepends=True)

    def bad(verify, left, right, description):
        try:
            verify(iter(left), iter(right))
        except ValueError:
            return 1
        raise ValueError("accepted altered " + description)

    def edit(rows, at, column, value):
        modified = rows.copy()
        parts = modified[at].rstrip(b"\n").split(b"\t")
        require(parts[column] != value, "unchanged test record")
        parts[column] = value
        modified[at] = b"\t".join(parts) + b"\n"
        return modified

    count = 0
    old, current = (records(d, "audit.tsv") for d in (before, after))
    entry = "NumericWide32Cases::GenericRange"
    where = old.index(sites[0].service(entry))
    for col, replacement in ((0, b"System.Int32::Max"), (1, b"IL_0089"), (3, b"06003273"), (5, b"060013C2")):
        count += bad(dispatch, old, edit(current, where, col, replacement), "result binding")
    count += bad(dispatch, old, current[:-1], "truncation")
    count += bad(dispatch, old, current + [current[-1]], "extra dispatch")
    count += bad(dispatch, old, old, "unchanged service")
    # Forging the same MemberRef in both captures must still fail.
    forged = [edit(seq, where - 1, 3, b"0A0034A1") for seq in (old, current)]
    count += bad(dispatch, *forged, "service parent")
    for tag in (b"0C00004C", b"0D000049", b"00000048", b"0000004B"):
        other = next(i for i, row in enumerate(old) if b"\t10119\t" + tag + b"\t" in row)
        count += bad(dispatch, old, edit(current, other, 2, b"20000"), "float or default")
    old, current = (records(d, "managed.tsv") for d in (before, after))
    where = next(i for i, row in enumerate(current) if row.split(b"\t")[6] == b"060016A8")
    for col, replacement in ((1, CORE.encode()), (2, b"060013C2"), (3, b"IL_0089"), (4, b"0A0034A1"),
                             (5, b"f" * 64), (6, b"06003273"), (7, b"System.Int32::Max")):
        count += bad(managed, old, edit(current, where, col, replacement), "root event")
    count += bad(managed, old, edit(current, where - 1, 2, b"060016AA"), "second level")
    count += bad(managed, old, edit(current, where - 2, 6, b"06000675"), "Math leaf")
    count += bad(managed, old, current[:where] + current[where + 1:], "missing root")
    count += bad(managed, old, current[:where + 1] + current[where:], "duplicated root")
    count += bad(managed, old, current + [current[-1]], "unmatched tail")
    swapped = current.copy()
    swapped[where - 1], swapped[where - 2] = swapped[where - 2], swapped[where - 1]
    count += bad(managed, old, swapped, "reordered returns")
    print("PASS rejected", count, "corrupted dispatches or events")
