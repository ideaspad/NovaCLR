"""Replay Priority batch fifteen offline with Python 3.11+ from the checkout root.

python -B tests/compat/bcl_audit/priority_product.py --input PRIOR --index SIGNED/declarations.csv
    --before OLD --after NEW --out FRESH
python -B tests/compat/bcl_audit/priority_product.py --verify docs/evidence/bcl-product

PRIOR holds Priority.dll, cases.tsv and trace.tsv. Each capture must contain both
plain/audit logs and errors, audit.tsv and managed.tsv. Compact verification checks
the archived tables and manifest without replaying captures. Errors exit nonzero.
"""
import argparse
from collections import Counter, defaultdict
import csv
from dataclasses import dataclass
from hashlib import sha256
from itertools import zip_longest
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path.cwd() / "tests/compat/bcl_audit"))
import priority_signed as signed
from priority_widths import (CORE_SHA, LinkedFrame, digest, ledger, parse_events,
                             prior_root, require, rows)


INDEX = signed.OUTPUTS["declarations.csv"]
SIGNED_TASKS = Path("docs/evidence/bcl-signed-bigmul/by-task.csv")
AUDIT = "3eb0a60840387e6a698c722d52ebe3957f0a6585146bf7d28500c5f183951d8f"
MANAGED = "8ec9e8adf3993c802bd3e504cee17f4eca133694c1eace9f05ee4e54b781816a"
# Derived independently from the pinned fourteenth ledger. These digests check
# the projection only. Publishing the full ledger also requires a capture replay.
OUTPUTS = {
    "by-task.csv": "ab20eb496744e4098381cf156c6863f09a5db880850499630831abb799ad239d",
    "changes.csv": "dfe54f0325db9d452a16bc8b7cef0736bc0c7f5743216bd55a6a01619e79f26d",
    "declarations.csv": "dbfb91d7b85040a3b8856c35604cc4254a0fc1b32c97325802984c109336bec7",
}
ENTRY = "Numeric23Cases::Products"
CALLER = "06001363"


@dataclass(frozen=True)
class Product:
    site: str
    operand: str
    owner: str
    signature: str
    handler: str
    token: str
    child: str

    def dispatch(self, opcode, operand, owner=ENTRY):
        return f"{owner}\t{self.site}\t{opcode}\t{operand}\t{ENTRY}\t{CALLER}\n".encode()

    def frame(self):
        root = (ENTRY, signed.IMAGE, CALLER, self.site, self.operand, CORE_SHA,
                self.token, self.owner + "::BigMul")
        leaf = (ENTRY, CORE_SHA, self.token, "IL_0002", self.child, CORE_SHA,
                self.child, "System.Math::BigMul")
        return LinkedFrame(root, "return", (LinkedFrame(leaf, "return", ()),))

    def declaration(self):
        return dict(signed.DECLARATION, type=self.owner, signature=self.signature,
                    tokens=self.token, handler_ids="MathScalar/" + self.handler)

    def change(self, count):
        row = self.declaration()
        return dict(row, after="ORIGINAL", handler_ids="", prior_handler=row["handler_ids"],
                    direct=str(count), sites=f"{CALLER}/{self.site}/{self.operand}/{count}",
                    nested_target=self.child, nested_site="IL_0002", nested_count=str(count))


# Priority MemberRefs and CoreLib MethodDefs were checked against the pinned
# images. The two previous Math roots and the adjacent Int64/UInt64 calls stay put.
PRODUCTS = (
    Product("IL_0003", "0A0037D6", "System.Int32", "cc=00 arity=0 required=2 (Int32,Int32)->Int64",
            "00000508", "06001658", "0600063B"),
    Product("IL_000C", "0A0037D7", "System.UInt32", "cc=00 arity=0 required=2 (UInt32,UInt32)->UInt64",
            "00000509", "060027DE", "0600063A"),
)
EXPECTED = {product.operand: 5 for product in PRODUCTS}


def compare(left, right, prior, current):
    calls = {product.dispatch("28", product.operand): product for product in PRODUCTS}
    counts = Counter()
    pending = None
    for line, (old, new) in enumerate(zip_longest(left, right), 1):
        require(old and new, f"dispatch length changed at {line}")
        if pending:
            require(old == pending.dispatch("100E5", pending.handler), f"wrong prior handler at {line}")
            require(new == pending.dispatch("20000", pending.token, pending.owner + "::BigMul"),
                    f"wrong {pending.owner} dispatch at {line}")
            require(next(current, None) == pending.frame(), f"wrong {pending.owner} tree at {line}")
            counts[pending.operand] += 1
            pending = None
            continue
        require(old == new, f"unrelated dispatch changed at {line}")
        pending = calls.get(old)
        if b"\t2000" in old and old.split(b"\t")[2] in (b"20000", b"20001"):
            require(list(prior_root(prior, signed.IMAGE)) == list(prior_root(current, signed.IMAGE)),
                    f"prior subtree changed at {line}")
    require(not pending and counts == EXPECTED, "missing or duplicated product call")
    require(next(prior, None) is None and next(current, None) is None, "extra managed roots")
    return counts


def managed_lines(stream, previous_digest):
    # parse_events folds suspend/resume into the reconstructed trees. Also pin
    # the original raw bytes after excluding just the new wrapper/leaf pairs.
    # The previous capture has no managed events under Products.
    additions = {("\t".join((*event.row, event.event)) + "\n").encode()
                 for product in PRODUCTS for event in product.frame().events()}
    unchanged = sha256()
    for line in stream:
        if line not in additions:
            unchanged.update(line)
        yield line.decode("utf8")
    require(unchanged.hexdigest() == previous_digest, "prior managed bytes changed")


def replay(inputs, before, after):
    for name, sha in signed.INPUTS.items():
        require(digest(inputs / name) == sha, f"wrong Priority input {name}")
    for folder in before, after:
        for program in ("plain", "audit"):
            require(digest(folder / (program + ".log")) == signed.RESULT and
                    not (folder / (program + ".err")).stat().st_size, f"wrong {program} results in {folder}")
    require(digest(before / "audit.tsv") == AUDIT and digest(before / "managed.tsv") == MANAGED,
            "wrong batch-fourteen baseline")
    with (before / "audit.tsv").open("rb") as left, (after / "audit.tsv").open("rb") as right, \
            (before / "managed.tsv").open(encoding="utf8", newline="") as old, \
            (after / "managed.tsv").open("rb") as new:
        return compare(left, right, parse_events(csv.reader(old, delimiter="\t")),
                       parse_events(csv.reader(managed_lines(new, MANAGED), delimiter="\t")))


def classify(table, counts):
    """Advance the ledger in place, counting each prior Math declaration only once."""
    require(counts == EXPECTED, "wrong product call counts")
    tasks = defaultdict(Counter)
    wrappers = {product.token: product for product in PRODUCTS}
    children = {product.child: product for product in PRODUCTS}
    seen = set()
    changes = []
    for row in table:
        row["before"] = row["after"]
        token = row["tokens"]
        if row["module"] == "System.Private.CoreLib" and (token in wrappers or token in children):
            require(token not in seen, f"duplicate product declaration {token}")
            seen.add(token)
            if token in wrappers:
                product = wrappers[token]
                require(row == product.declaration(), f"wrong wrapper declaration {token}")
                changes.append(product.change(counts[product.operand]))
                row.update(after="ORIGINAL", handler_ids="")
            else:
                product = children[token]
                expected = dict(signed.DECLARATION, signature=product.signature, tokens=token,
                                before="ORIGINAL", after="ORIGINAL", handler_ids="")
                require(row == expected, f"wrong prior Math.BigMul declaration {token}")
        tasks[row["task"]][row["after"]] += 1
    require(seen == wrappers.keys() | children.keys(), "missing product declaration")
    tasks["TOTAL"] = sum(tasks.values(), Counter())
    return changes, tasks


def project(index, counts, out):
    require(digest(index) == INDEX, "wrong batch-fourteen declarations")
    table = list(rows(index))
    changes, tasks = classify(table, counts)
    fields = ["NATIVE", "ORIGINAL", "NATIVE+ORIGINAL", "UNKNOWN"]
    ledger.write(out / "changes.csv", list(changes[0]), changes)
    ledger.write(out / "declarations.csv", list(table[0]), table)
    ledger.write(out / "by-task.csv", ["task", "declared", *fields],
                 ({"task": task, "declared": c.total(), **{k: c[k] for k in fields}}
                  for task, c in sorted(tasks.items())))
    with (out / "outputs.sha256").open("x", encoding="utf8", newline="\n") as log:
        for file in sorted(out.glob("*.csv")):
            print(digest(file), file.name, sep="  ", file=log)


def verify(folder):
    require(digest(SIGNED_TASKS) == signed.OUTPUTS["by-task.csv"], "wrong previous task totals")
    expected = list(rows(SIGNED_TASKS))
    for row in expected:
        if row["task"] in ("TASK-034", "TOTAL"):
            row.update(NATIVE=str(int(row["NATIVE"]) - 2), ORIGINAL=str(int(row["ORIGINAL"]) + 2))
    require(list(rows(folder / "by-task.csv")) == expected, "wrong batch-fifteen totals")
    require(list(rows(folder / "changes.csv")) == [p.change(EXPECTED[p.operand]) for p in PRODUCTS],
            "wrong product changes")
    manifest = (folder / "outputs.sha256").read_text(encoding="utf8").splitlines()
    require(manifest == [f"{sha}  {name}" for name, sha in OUTPUTS.items()], "wrong output manifest")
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
    values = [getattr(args, k) for k in keys]
    if args.verify:
        if any(values):
            parser.error("--verify is a separate mode")
        verify(args.verify)
        print("PASS batch fifteen compact tables")
        return
    if not all(values):
        parser.error("generation requires --input --index --before --after --out")
    require(not args.out.exists(), "output already exists")
    counts = replay(args.input, args.before, args.after)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.out.parent) as tmp:
        folder = Path(tmp) / "ledger"
        folder.mkdir()
        project(args.index, counts, folder)
        verify(folder)
        folder.rename(args.out)
    print("PASS batch fifteen Priority, 5 Int32 and 5 UInt32 BigMul roots, 10 Math leaves, prior calls preserved")


if __name__ == "__main__":
    main()
