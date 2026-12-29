"""Replay the fixed Priority Decimal sign and extrema calls (batch 26).

Python 3.11+ at the checkout root, with Priority.dll, cases.tsv and trace.tsv in PRIOR:
  python -B tests/compat/bcl_audit/priority_decimal_sign.py --input PRIOR --index U25/declarations.csv
      --before U25-capture --after U26-capture --out FRESH
Both captures require the plain/audit logs, errors, audit.tsv and managed.tsv.
Use --verify DIRECTORY to check compact tables only, without replaying the captures.
"""
import argparse
from collections import Counter, defaultdict
import csv
from dataclasses import dataclass
from itertools import zip_longest
from pathlib import Path
import tempfile

from priority_extrema import check_capture, preserved
from priority_product import CORE_SHA, digest, ledger, parse_events, prior_root, require, rows, signed
from scale_proof import INPUTS, call, comparison, number


AUDIT = "021c685d1080eae7a624a88e832834e8b4356ad0f9b863b4752ac33ccdb5f4df"
MANAGED = "ca6d258f6b0db34efd9f844cad736dc652db64d87aad56b2a1e80c6e6c3b9998"
INDEX = "71b2fb1df713d8543d1e2a782aca332b3ff8718eac13cdb59202db2af2023406"
OUTPUTS = {
    "by-task.csv": "d475668bcf3ab2add0f243ad48e62d8527024acbae250d577990680c7eab2db2",
    "changes.csv": "f4881df55d884c8f7cdbd7f9987533f84cb80bf8d7ea9694cca048265dd4eca8",
    "declarations.csv": "18973299e16456ceb68fa8daf25a55d8f5c830e3c1b10675851e5f9da0b7d86e",
}
DECIMAL = "valuetype [System.Runtime]System.Decimal"
FORWARDS = {"06000672": ("IL_0002", "0600041A"), "06000664": ("IL_0002", "06000418"),
            "06000689": ("IL_0001", "0600041C")}


@dataclass(frozen=True)
class Site:
    entry: str
    caller: str
    offset: str
    raw: str
    token: str
    name: str
    handler: str

    @property
    def owner(self):
        return "System.Math" if self.token in FORWARDS else "System.Decimal"

    def dispatch(self, opcode, operand, owner=None):
        return (f"{owner or self.entry}\t{self.offset}\t{opcode}\t{operand}\t"
                f"{self.entry}\t{self.caller}\n").encode()

    def declaration(self):
        n = 2 if self.name in ("Min", "Max") else 1
        result = "Boolean" if self.name.startswith("Is") else "Int32" if self.name == "Sign" else DECIMAL
        signature = f"cc=00 arity=0 required={n} ({','.join([DECIMAL] * n)})->{result}"
        return dict(signed.DECLARATION, type=self.owner, name=self.name, signature=signature, tokens=self.token,
                    handler_ids="Decimal/" + self.handler)


SITES = (
    Site("Decimal16Cases::Compare", "060006BA", "IL_0068", "0A0015BC", "0600041C", "Sign", "00000011"),
    Site("Decimal16Cases::EqualScales", "060006BC", "IL_0043", "0A0015C5", "0600041A", "Min", "00000016"),
    Site("Decimal16Cases::EqualScales", "060006BC", "IL_0055", "0A0015C6", "06000418", "Max", "00000015"),
    Site("Decimal16Cases::Sign", "060006BB", "IL_0017", "0A0015C0", "060003BD", "Negate", "00000013"),
    Site("Decimal16Cases::Sign", "060006BB", "IL_0035", "0A0015C1", "060003E7", "op_UnaryNegation", "00000013"),
    Site("Decimal17Cases::Predicates", "060006C7", "IL_0042", "0A0015DE", "0600042C", "IsNegative", "0000002C"),
    Site("Decimal17Cases::Predicates", "060006C7", "IL_004E", "0A0015DF", "06000430", "IsPositive", "0000002D"),
    Site("Decimal20Cases::DecimalBounds", "060006F1", "IL_004E", "0A001622", "06000672", "Min", "00000016"),
    Site("Decimal20Cases::DecimalBounds", "060006F1", "IL_0068", "0A001623", "06000664", "Max", "00000015"),
    Site("Decimal20Cases::DecimalBounds", "060006F1", "IL_0077", "0A001624", "06000689", "Sign", "00000011"),
)
CALLS = {site.dispatch("28", site.raw): site for site in SITES}
EXPECTED = {site: 5 for site in SITES}


# CoreLib call targets and the three non-MethodDef operands of the scale path.
NAMES = {
    "0600044E": "System.Decimal::get_Low64", "0600044B": "System.Decimal::get_High",
    "06000398": "System.Decimal::.ctor",
    "06000473": "System.Decimal+DecCalc::VarDecCmp", "06000474": "System.Decimal+DecCalc::VarDecCmpSub",
    "0600045C": "System.Decimal+DecCalc::get_UInt32Powers10",
    "0600812F": "System.Runtime.CompilerServices.RuntimeHelpers::CreateSpan",
    "06001CD9": "System.ReadOnlySpan`1::get_Item", "06008364": "System.Runtime.CompilerServices.Unsafe::Add",
    "060077FE": "System.Runtime.Intrinsics.X86.Bmi2+X64::get_IsSupported",
    "06000699": "System.Math::<BigMul>g__SoftwareFallback|49_0",
    **{key: "System.Math::BigMul" for key in ("0600063C", "0600063E", "0600063A")},
    **{site.token: site.owner + "::" + site.name for site in SITES},
}
OPERANDS = {"0600812F": "2B0000AF", "06001CD9": "0A0000FF", "06008364": "2B0004B3"}


def dependencies(site, x):
    if site.name == "Sign":
        return call(2, 0x44E), call(9, 0x44B)
    if site.name in ("Negate", "op_UnaryNegation"):
        return (call(0xE, 0x398),)
    if site.name not in ("Min", "Max"):
        return ()
    # DecimalBounds compares signed raw Int32 coefficient bits to +/-0.010;
    # EqualScales compares +/-12.00 and +/-12. Use the existing scale proof
    # to select the zero, opposite-sign or aligned comparison subtree.
    sign = str(x < 0).lower()
    if site.token in FORWARDS:
        left = number(f"new decimal({x},0,0,{sign},2)")
        right = number("0.010m" if site.name == "Min" else "-0.010m")
    else:
        left = number(f"new decimal(1200,0,0,{sign},2)")
        right = number("-12m" if x < 0 else "12m")
    return comparison(0, left, right, Counter()).children


def events(site, x):
    def visit(caller, offset, token, children, kind="return", root=False):
        raw = site.raw if root else OPERANDS.get(token, token)
        row = (site.entry, signed.IMAGE if root else CORE_SHA, caller, offset, raw, CORE_SHA, token, NAMES[token])

        def wire(outcome):
            return ("\t".join((*row, outcome)) + "\n").encode()

        if kind == "service":
            yield wire("service")
            return
        yield wire("enter")
        for edge in children:
            yield from visit(token, f"IL_{edge.offset:04X}", edge.target, edge.children, edge.kind)
        yield wire("return")

    children = dependencies(site, x)
    if site.token in FORWARDS:
        offset, target = FORWARDS[site.token]
        children = (call(int(offset[3:], 16), int(target[2:], 16), *children),)
    yield from visit(site.caller, site.offset, site.token, children, root=True)


def compare(left, right, prior, current):
    current = iter(current)
    history = parse_events(csv.reader(preserved(prior, current), delimiter="\t"))
    counts = Counter()
    pending = None
    for line, (old, new) in enumerate(zip_longest(left, right), 1):
        require(old and new, f"dispatch length changed at {line}")
        if pending:
            site, pending = pending, None
            require(old == site.dispatch("100C7", site.handler), f"wrong Decimal handler at {line}")
            target = site.owner + "::" + site.name
            require(new == site.dispatch("20000", site.token, target), f"wrong IL target at {line}")
            require(counts[site] < len(INPUTS), f"extra call at {line}")
            for event in events(site, INPUTS[counts[site]]):
                require(next(current, None) == event, f"wrong Decimal subtree at dispatch {line}")
            counts[site] += 1
            continue
        require(old == new, f"unrelated dispatch changed at {line}")
        pending = CALLS.get(old)
        if b"\t2000" in old and old.split(b"\t")[2] in (b"20000", b"20001"):
            for _ in prior_root(history, signed.IMAGE):
                pass
    require(not pending and counts == EXPECTED, "missing or duplicated Decimal site")
    require(next(history, None) is None and next(current, None) is None, "extra managed roots")
    return counts


def replay(inputs, before, after):
    for name, sha in signed.INPUTS.items():
        require(digest(inputs / name) == sha, f"wrong Priority input {name}")
    check_capture(before, (AUDIT, MANAGED))
    check_capture(after)
    with (before / "audit.tsv").open("rb") as left, (after / "audit.tsv").open("rb") as right, \
            (before / "managed.tsv").open("rb") as prior, (after / "managed.tsv").open("rb") as current:
        return compare(left, right, prior, current)


def changes(counts):
    require(counts == EXPECTED, "wrong Decimal coverage")
    delta = []
    for site in SITES:
        row = site.declaration()
        offset, token = FORWARDS.get(site.token, ("", ""))
        n = counts[site]
        delta.append(dict(row, after="ORIGINAL", handler_ids="", prior_handler=row["handler_ids"],
                          direct=str(n), sites=f"{site.caller}/{site.offset}/{site.raw}/{n}",
                          nested_target=token, nested_site=offset, nested_count=str(n if token else 0)))
    return sorted(delta, key=lambda row: (row["type"], row["name"]))


def classify(table, counts):
    delta = changes(counts)
    remaining = {site.token: site.declaration() for site in SITES}
    relevant = set(remaining)
    tasks = defaultdict(Counter)
    for row in table:
        row["before"] = row["after"]
        token = row["tokens"]
        if row["module"] == "System.Private.CoreLib" and token in relevant:
            require(row == remaining.pop(token, None), f"wrong or duplicate Decimal declaration {token}")
            row.update(after="ORIGINAL", handler_ids="")
        tasks[row["task"]][row["after"]] += 1
    require(not remaining, "missing Decimal declaration")
    tasks["TOTAL"] = sum(tasks.values(), Counter())
    return delta, tasks


def project(index, counts, out):
    require(digest(index) == INDEX, "wrong batch 25 declarations")
    table = list(rows(index))
    delta, tasks = classify(table, counts)
    fields = ["NATIVE", "ORIGINAL", "NATIVE+ORIGINAL", "UNKNOWN"]
    ledger.write(out / "changes.csv", list(delta[0]), delta)
    ledger.write(out / "declarations.csv", list(table[0]), table)
    ledger.write(out / "by-task.csv", ["task", "declared", *fields],
                 ({"task": task, "declared": c.total(), **{k: c[k] for k in fields}}
                  for task, c in sorted(tasks.items())))
    with (out / "outputs.sha256").open("x", encoding="utf8", newline="\n") as log:
        for file in sorted(out.glob("*.csv")):
            print(digest(file), file.name, sep="  ", file=log)


def verify(folder):
    require(list(rows(folder / "changes.csv")) == changes(EXPECTED), "wrong Decimal changes")
    manifest = "".join(f"{sha}  {name}\n" for name, sha in OUTPUTS.items()).encode()
    require((folder / "outputs.sha256").read_bytes() == manifest, "wrong output manifest")
    for name, sha in OUTPUTS.items():
        path = folder / name
        if name != "declarations.csv" or path.exists():
            require(digest(path) == sha, f"wrong output digest for {name}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    keys = ("input", "index", "before", "after", "out")
    for key in (*keys, "verify"):
        parser.add_argument("--" + key, type=Path)
    args = parser.parse_args()
    values = [getattr(args, key) for key in keys]
    if args.verify:
        if any(values):
            parser.error("--verify is a separate mode")
        verify(args.verify)
        print("PASS batch 26 compact tables")
        return
    if not all(values):
        parser.error("generation requires --input --index --before --after --out")
    require(not args.out.exists(), "output already exists")
    require(digest(args.index) == INDEX, "wrong batch 25 declarations")
    counts = replay(args.input, args.before, args.after)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.out.parent) as tmp:
        folder = Path(tmp) / "ledger"
        folder.mkdir()
        project(args.index, counts, folder)
        verify(folder)
        folder.rename(args.out)
    print("PASS batch 26 Priority, 50 Decimal roots, 15 Math forwards, 10 declarations")


if __name__ == "__main__":
    main()
