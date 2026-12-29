"""Adversarial replay of authentic pre/post rows from the fixed five-entry subset."""
from constrained_order_priority import CLIENT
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
    old, new = (records(d, "audit.tsv") for d in (before, after))
    entry = "NumericWide32Cases::GenericRange"
    at = old.index(sites[0].service(entry))
    for col, value in ((0, b"System.Int32::Max"), (1, b"IL_005F"), (3, b"06001696"), (5, b"060013C2")):
        count += bad(dispatch, old, edit(new, at, col, value), "result binding")
    count += bad(dispatch, old, new[:-1], "truncation")
    count += bad(dispatch, old, new + [new[-1]], "extra dispatch")
    count += bad(dispatch, old, old, "unchanged service")
    forged = [edit(seq, at - 1, 3, b"0A00388D") for seq in (old, new)]
    count += bad(dispatch, *forged, "same false caller in both captures")
    for tag in (b"0C00000D", b"0D00000D", b"0C00000F", b"0D00000F"):
        other = next(i for i, row in enumerate(old) if b"\t10119\t" + tag + b"\t" in row)
        count += bad(dispatch, old, edit(new, other, 2, b"20000"), "float service")
        forged = [edit(seq, other - 1, 3, b"0A00388D") for seq in (old, new)]
        count += bad(dispatch, *forged, "same false control parent")
    old, new = (records(d, "managed.tsv") for d in (before, after))
    at = new.index(sites[0].events(entry, CLIENT)[0])
    for col, value in ((1, CORE.encode()), (2, b"060013C2"), (3, b"IL_005F"), (4, b"0A00388D"),
                       (5, CLIENT.encode()), (6, b"06003275"), (7, b"System.Int32::Max"), (8, b"return")):
        count += bad(managed, old, edit(new, at, col, value), "default event")
    for col, value in ((1, CLIENT.encode()), (2, b"06003275"), (3, b"IL_0008"), (4, b"0A000F7F"),
                       (5, CLIENT.encode()), (6, b"0600321B"), (7, b"System.Int32::Max"), (8, b"service")):
        count += bad(managed, old, edit(new, at + 1, col, value), "comparison event")
    count += bad(managed, old, edit(new, at + 2, 6, b"06001694"), "wrong child return")
    count += bad(managed, old, new[:at] + new[at + 1:], "missing root")
    count += bad(managed, old, new[:at + 1] + new[at:], "duplicated root")
    count += bad(managed, old, new + [new[-1]], "unmatched tail")
    swapped = new.copy()
    swapped[at + 2], swapped[at + 3] = swapped[at + 3], swapped[at + 2]
    count += bad(managed, old, swapped, "return order")
    print("PASS rejected", count, "corrupted dispatch or event pairs")
