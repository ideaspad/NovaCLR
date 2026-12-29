"""Replay batch 25 on Python 3.11+ from the repository root.

python -B tests/compat/bcl_audit/priority_whitespace.py --input PRIOR --index BATCH24/declarations.csv
    --before U24 --after U25 --out NEW
python -B tests/compat/bcl_audit/priority_whitespace.py --verify COMPACT

PRIOR contains Priority.dll, cases.tsv and trace.tsv. Each capture must include
both host logs, both error files, audit.tsv and managed.tsv. Compact mode checks
only the small tables and manifest, plus declarations.csv if present. A failure
exits nonzero. The fixed population does not measure other executables.
"""
import argparse
from collections import Counter, defaultdict
import csv
from dataclasses import dataclass
from itertools import zip_longest
from pathlib import Path
import tempfile

from char_whitespace import whitespace_events
from priority_extrema import check_capture, preserved
from priority_product import digest, ledger, parse_events, prior_root, require, rows, signed
from priority_readonly import ARCHIVE_SHA, wire
from priority_widths import ARCHIVE, priority


INDEX = "32535d83d9c4327211f4f0a09df6edf26e95f4f6fd68ac9b08b6fa45155097c9"
AUDIT = "1f248ff586ae3cd5e5a430de030a61505d740e238afef83b32b1200344a30280"
MANAGED = "8cc53d3981d874421dbd2e05546ccb8e42eeb20eaf97df0f570ac02d7a8ad642"
OUTPUTS = {
    "by-task.csv": "634a56445b53ce7c28f9840afe1349a80107f7a57fa9de50f9e4f27bff5d2b54",
    "changes.csv": "de8442ca92e0cb5b680f896d9b1b4f3d5a272d808a791cc2fbcda941bae8c935",
    "declarations.csv": "71b2fb1df713d8543d1e2a782aca332b3ff8718eac13cdb59202db2af2023406",
}
CHAR, STRING = "06000E3A", "06000E6B"
TARGET = "System.Char::IsWhiteSpace"
HANDLER = "Char/00000019"
SIGNATURES = {
    CHAR: "cc=00 arity=0 required=1 (Char)->Boolean",
    STRING: "cc=00 arity=0 required=2 (String,Int32)->Boolean",
}
# Priority/Chars.cs Input in consumer.c order. Both loops visit UTF-16
# units, including the unpaired surrogates and both halves of every pair.
INPUTS = (
    "\0\t\r \u0085\u00a0\u2028\u2029\u3000",
    "/09:AFGZafgz~\u007f\u0080",
    "éßİıΣςЖ中\u0301\uffff",
    "\ud800A\udfff\U00010400\U0001f680\udbff",
    "\u0669\u00bd\u2165\u00a3\u2014\u2605\U0001d7db",
)
DATA = "".join(INPUTS).encode("utf-16le", "surrogatepass")
UNITS = tuple(int.from_bytes(DATA[i:i + 2], "little") for i in range(0, len(DATA), 2))


def declaration(token):
    return dict(signed.DECLARATION, task="TASK-032", type="System.Char", name="IsWhiteSpace",
                signature=SIGNATURES[token], tokens=token, handler_ids=HANDLER)


@dataclass(frozen=True)
class Site:
    entry: str
    method: str
    il: str
    raw: str

    def row(self, opcode, token, owner=None):
        return wire((owner or self.entry, self.il, opcode, token, self.entry, self.method))


SITES = {
    CHAR: Site("CharCases::Units", "0600034D", "IL_00D9", "0A000966"),
    STRING: Site("CharCases::Scalars", "0600034E", "IL_00DF", "0A000975"),
}
CALLS = {site.row("28", site.raw): token for token, site in SITES.items()}


def inventory():
    """Prove each overload's physical site independently of the shared handler."""
    path = ARCHIVE / "priority-sites.csv"
    require(digest(path) == ARCHIVE_SHA, "wrong Priority site archive")
    identity = signed.DECLARATION["assembly_identity"]
    bindings = {priority.binding(identity, "System.Char", "IsWhiteSpace", sig, ""): token
                for token, sig in SIGNATURES.items()}
    found = set()
    for row in rows(path):
        token = bindings.get(row["binding"])
        if token:
            key = wire([row[field] for field in priority.TRACE])
            require(token not in found and CALLS.get(key) == token, "wrong or duplicate whitespace site")
            found.add(token)
    require(found == SITES.keys(), "missing whitespace overload")


def compare(left, right, prior, current):
    current = iter(current)
    history = parse_events(csv.reader(preserved(prior, current), delimiter="\t"))
    visits, events = Counter(), Counter()
    pending = None
    for number, (old, new) in enumerate(zip_longest(left, right), 1):
        require(old and new, f"dispatch length changed at {number}")
        if pending:
            token, pending = pending, None
            site = SITES[token]
            require(old == site.row("1005E", "00000019"), f"wrong native whitespace at {number}")
            require(visits[token] < len(UNITS), f"extra whitespace dispatch at {number}")
            unit = UNITS[visits[token]]
            visits[token] += 1
            if token == STRING:
                require(old == new, f"string overload changed at {number}")
                continue
            require(new == site.row("20000", CHAR, TARGET), f"wrong Char IL at {number}")
            visits["latin1" if unit < 256 else "unicode"] += 1
            for event in whitespace_events(site.entry, site.method, site.il, site.raw, signed.IMAGE, unit):
                require(next(current, None) == wire(event), f"wrong U+{unit:04X} call tree at dispatch {number}")
                events[event[-1]] += 1
            continue
        require(old == new, f"unrelated dispatch changed at {number}")
        pending = CALLS.get(old)
        if b"\t1005E\t00000019\t" in old:
            raise ValueError(f"unmatched whitespace handler at {number}")
        if b"\t2000" in old and old.split(b"\t")[2] in (b"20000", b"20001"):
            for _ in prior_root(history, signed.IMAGE):
                pass
    require(not pending and next(history, None) is None and next(current, None) is None,
            "incomplete dispatch or extra managed events")
    check_counts(visits, events)
    return visits, events


def check_counts(visits, events):
    require(dict(visits) == {CHAR: 50, STRING: 50, "latin1": 26, "unicode": 24},
            "missing or duplicate whitespace visits")
    require(dict(events) == {"enter": 518, "return": 518, "service": 146}, "wrong whitespace event totals")


def classify(table, counts):
    visits, events = counts
    check_counts(visits, events)
    site = SITES[CHAR]
    changes = []
    seen = set()
    tasks = defaultdict(Counter)
    for row in table:
        row["before"] = row["after"]
        token = row["tokens"]
        signature = (row["type"], row["name"], row["signature"])
        same_method = signature[:2] == ("System.Char", "IsWhiteSpace") and signature[2] in SIGNATURES.values()
        if row["module"] == "System.Private.CoreLib" and (same_method or set(token.split()) & SITES.keys()):
            require(token in SITES and token not in seen and row == declaration(token),
                    f"wrong whitespace declaration {token}")
            seen.add(token)
            if token == CHAR:
                row.update(after="ORIGINAL", handler_ids="")
                changes.append(dict(row, prior_handler=HANDLER, member_ref=site.raw,
                                    sites=f"{site.method}/{site.il}/{site.raw}/{visits[CHAR]}",
                                    direct=str(visits[CHAR]), returns=str(visits[CHAR]), unwinds="0",
                                    latin1=str(visits["latin1"]), unicode=str(visits["unicode"]),
                                    helper_entries=str(events["enter"] - visits[CHAR]),
                                    services=str(events["service"]), events=str(events.total()),
                                    retained_token=STRING, retained_direct=str(visits[STRING])))
        tasks[row["task"]][row["after"]] += 1
    require(seen == SITES.keys() and len(changes) == 1, "missing whitespace declaration")
    tasks["TOTAL"] = sum(tasks.values(), Counter())
    return changes, tasks


def replay(inputs, before, after):
    for name, expected in signed.INPUTS.items():
        require(digest(inputs / name) == expected, f"wrong Priority input {name}")
    check_capture(before, (AUDIT, MANAGED))
    check_capture(after)
    inventory()
    with (before / "audit.tsv").open("rb") as left, (after / "audit.tsv").open("rb") as right, \
            (before / "managed.tsv").open("rb") as prior, (after / "managed.tsv").open("rb") as current:
        return compare(left, right, prior, current)


def project(index, visits, out):
    require(digest(index) == INDEX, "wrong batch-24 declarations")
    table = list(rows(index))
    delta, tasks = classify(table, visits)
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
    manifest = "".join(f"{sha}  {name}\n" for name, sha in OUTPUTS.items()).encode("ascii")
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
            parser.error("compact verification and generation are separate modes")
        verify(args.verify)
        print("PASS batch 25 compact tables")
        return
    if not all(values):
        parser.error("generation requires --input --index --before --after --out")
    require(not args.out.exists(), "output already exists")
    require(digest(args.index) == INDEX, "wrong batch-24 declarations")
    visits = replay(args.input, args.before, args.after)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.out.parent) as tmp:
        folder = Path(tmp) / "ledger"
        folder.mkdir()
        project(args.index, visits, folder)
        verify(folder)
        folder.rename(args.out)
    print("PASS batch 25 Priority, 50 Char calls, 50 string controls, 1182 new events, one declaration")


if __name__ == "__main__":
    main()
