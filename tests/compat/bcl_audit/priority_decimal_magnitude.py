"""Replay Priority batch 30 against the two fixed Decimal magnitude sites.

From the checkout root use --input PRIOR --index W29/declarations.csv
--before W29-capture --after Y30-capture --out FRESH. The captures must
include plain/audit logs and errors, audit.tsv and managed.tsv. To check
archived tables only, use --verify ARCHIVE (declarations.csv is optional).
"""
from collections import Counter

from priority_decimal_sign import DECIMAL, NAMES, OPERANDS
from priority_replay import CORE_SHA, Migration, Site, require, run, signed
from scale_proof import INPUTS, call, comparison, number


AUDIT = "e78c41626db88be3d07ec9dab41a58249b43afcae64f9e5d4b1fa4139c5d3abc"
MANAGED = "f291c125c2d29c3db294fec1687e590d74c8278d5d3b25a1cc71eb51231e2395"
INDEX = "39993cca1f823c6eddf6a3a574e1b99af4b8133e5b6504f8103f5a6f2d0c4940"
# Projection digests anchor the tables only. Actual visits require paired captures.
OUTPUTS = {
    "by-task.csv": "f8c790d9f676345d74c94a1eddb1de3579ef6a0e0178b4dadc5cc83ab5875b28",
    "changes.csv": "f44c8e0b238aa712c4a56d9c93a8d59c07250dfa53817ef414ab4b8adb32d583",
    "declarations.csv": "9efd1561a96b8845e1a753d9f50cf74fd457f788e108289e17ea75607a1c81c7",
}
OPS = {"MaxMagnitude": ("06000435", "00000032"), "MinMagnitude": ("06000437", "00000033")}
TARGETS = {
    **NAMES,
    "06000420": "System.Decimal::Abs",
    "060003F3": "System.Decimal::op_GreaterThan",
    "060003F1": "System.Decimal::op_LessThan",
    "060003EF": "System.Decimal::op_Equality",
}


def declaration(name):
    token, handler = OPS[name]
    return dict(signed.DECLARATION, type="System.Decimal", name=name, tokens=token,
                signature=f"cc=00 arity=0 required=2 ({DECIMAL},{DECIMAL})->{DECIMAL}",
                handler_ids="Decimal/" + handler)


def dependencies(name, x):
    # Decimal17Cases.Magnitude constructs a from the low *unsigned* word
    # of x, scale 4, and b from CopySign(42.00m, a). Both comparisons use Abs.
    a = number(f"new decimal({x},0,0,false,4)")
    b = number("42.00m")
    maximum = name == "MaxMagnitude"
    subtree = comparison(0, a, b, Counter()).children
    yield call(1, 0x420, call(0xE, 0x398))
    yield call(8, 0x420, call(0xE, 0x398))
    yield call(0x10, 0x3F3 if maximum else 0x3F1, *subtree)
    if (a[0] <= b[0] if maximum else a[0] >= b[0]):
        yield call(0x1B, 0x3EF, *subtree)
    if a[0] == b[0]:
        yield call(0x23, 0x42C)


def children(site, visit):
    def emit(caller, edge):
        token = edge.target
        frame = (site.entry, CORE_SHA, caller, f"IL_{edge.offset:04X}",
                 OPERANDS.get(token, token), CORE_SHA, token, TARGETS[token])
        if edge.kind == "service":
            yield (*frame, "service")
            return
        yield (*frame, "enter")
        for child in edge.children:
            yield from emit(token, child)
        yield (*frame, "return")

    require(0 <= visit < len(INPUTS), "invalid Decimal magnitude visit")
    for edge in dependencies(site.key, INPUTS[visit]):
        yield from emit(OPS[site.key][0], edge)


def details(name, counts):
    site, = (s for s in counts if s.key == name)
    # The seven public nested IL targets (Abs, three operators, two BigMul
    # overloads and ReadOnlySpan.Item) were already classified ORIGINAL.
    # Count these calls inside their roots without introducing declarations.
    nested = Counter((row[6], row[8]) for visit in range(counts[site]) for row in children(site, visit))
    return dict(abs_calls=str(nested["06000420", "enter"]),
                equality_calls=str(nested["060003EF", "enter"]),
                sign_checks=str(nested["0600042C", "enter"]),
                comparisons=str(nested["06000473", "enter"]),
                aligned_comparisons=str(nested["06000474", "enter"]),
                services=str(sum(n for (_, kind), n in nested.items() if kind == "service")),
                events=str(nested.total() + 2 * counts[site]))


migration = Migration({name: declaration(name) for name in OPS}, set(),
                      lambda site: len(INPUTS), children, details)
require(set(migration.sites) == {
    Site("MaxMagnitude", "Decimal17Cases::Magnitude", "060006C8", "IL_004D", "0A0015E2"),
    Site("MinMagnitude", "Decimal17Cases::Magnitude", "060006C8", "IL_005A", "0A0015E3"),
}, "wrong Decimal magnitude sites")


if __name__ == "__main__":
    run(__doc__, migration, AUDIT, MANAGED, INDEX, OUTPUTS)
