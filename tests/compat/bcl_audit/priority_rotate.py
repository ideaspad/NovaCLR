"""Audit Priority batch seventeen offline with Python 3.11+ from the checkout root.

python -B tests/compat/bcl_audit/priority_rotate.py --input PRIOR --index CHAR/declarations.csv
    --before P16 --after Q17 --out FRESH
Use --native P16 to inventory the old sites or --verify docs/evidence/bcl-rotate
to check compact tables. PRIOR contains Priority.dll, cases.tsv and trace.tsv.
Each capture needs both plain/audit logs and errors, audit.tsv and managed.tsv.
Verification of compact tables does not replay a host. Errors exit nonzero.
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
import priority_char_compare as previous
from priority_product import (CORE_SHA, LinkedFrame, digest, ledger, parse_events,
                              prior_root, require, rows, signed)


AUDIT = "40026e634b86f7024503bbff66aa78ca42c29e2d6e254a8d8a6ea3e796d75335"
MANAGED = "83416aa743861b80f3fe74a340e820fdded936cc29a61d7d129e3b9406fb36fe"
INDEX = previous.OUTPUTS["declarations.csv"]
# The permitted projection was calculated separately from the batch-sixteen
# ledger, MemberRefs and CoreLib IL. A new capture must still pass replay().
OUTPUTS = {
    "by-task.csv": "2d4cca281d92f447f5eb027e3051bd3cc8463df7e37f6e49d9e60b08ced1f4f6",
    "changes.csv": "828e67c452e724698d0c430e5fee62629d0302004d6875f2740567d119d33aa8",
    "declarations.csv": "cd0a961a4447fccabb0892bee7fa00e208b5c04cfbfabbcdc4cc4b81eb0dcf5d",
}
BITS = "System.Numerics.BitOperations"


@dataclass(frozen=True)
class Site:
    entry: str
    caller: str
    offset: str
    raw: str
    opcode: str
    handler: str
    scalar: str = ""
    method: str = ""
    token: str = ""
    child: str = ""

    def dispatch(self, opcode, operand, owner=None):
        return (f"{owner or self.entry}\t{self.offset}\t{opcode}\t{operand}\t"
                f"{self.entry}\t{self.caller}\n").encode()

    def frame(self):
        row = (self.entry, signed.IMAGE, self.caller, self.offset, self.raw, CORE_SHA,
               self.token, f"System.{self.scalar}::{self.method}")
        children = ()
        if self.child:
            leaf = (self.entry, CORE_SHA, self.token, "IL_0002", self.child, CORE_SHA,
                    self.child, BITS + "::" + self.method)
            children = (LinkedFrame(leaf, "return", ()),)
        return LinkedFrame(row, "return", children)

    def evidence(self, count):
        return f"{self.caller}/{self.offset}/{self.raw}/{count}"


def rotations():
    # Each pair lists (call offset, Priority MemberRef, CoreLib MethodDef,
    # optional nested BitOperations MethodDef) for left and right respectively.
    for scalar, tag, caller, left, right in (
            ("Byte", "05", "06001354", ("IL_0051", "0A003769", "06000DA8"),
             ("IL_005B", "0A00376A", "06000DA9")),
            ("Int16", "06", "06001356", ("IL_0058", "0A003777", "060015F2"),
             ("IL_0062", "0A003778", "060015F3")),
            ("Int64", "0A", "0600135E", ("IL_0068", "0A0037BB", "06001716", "06002D07"),
             ("IL_0072", "0A0037BC", "06001717", "06002D0A")),
            ("SByte", "04", "06001352", ("IL_0055", "0A003755", "06001D26"),
             ("IL_005F", "0A003756", "06001D27")),
            ("UInt16", "07", "06001358", ("IL_0051", "0A00378B", "06002779"),
             ("IL_005B", "0A00378C", "0600277A")),
            ("UInt32", "09", "0600135C", ("IL_0050", "0A0037AD", "0600280A", "06002D06"),
             ("IL_005A", "0A0037AE", "0600280B", "06002D09")),
            ("UInt64", "0B", "06001360", ("IL_005E", "0A0037CF", "0600289B", "06002D07"),
             ("IL_0068", "0A0037D0", "0600289C", "06002D0A"))):
        for method, prefix, site in (("RotateLeft", "000034", left), ("RotateRight", "000035", right)):
            offset, raw, *tokens = site
            yield Site("Numeric23Cases::Bits" + scalar, caller, offset, raw, "100E5", prefix + tag,
                       scalar, method, *tokens)


ROOTS = tuple(rotations())
# These direct TypeRef sites stay native. In particular the two Bits64 calls
# share the UInt64 wrapper handlers. Neither handler alone identifies a member.
CONTROLS = (
    Site("Math21Cases::Bits64", "0600107F", "IL_003F", "0A002D83", "100E5", "0000340B"),
    Site("Math21Cases::Bits64", "0600107F", "IL_0051", "0A002D84", "100E5", "0000350B"),
    Site("Math21Cases::NativeBits", "06001080", "IL_004F", "0A002D8C", "100E5", "00003419"),
    Site("Math21Cases::NativeBits", "06001080", "IL_0055", "0A002D8D", "100E5", "00003519"),
    Site("Numeric23Cases::BitsInt32", "0600135A", "IL_0056", "0A003799", "10003", "0000000A"),
    Site("Numeric23Cases::BitsInt32", "0600135A", "IL_0060", "0A00379A", "10003", "0000000B"),
    Site("BigInteger32Cases::Shifts", "0600020F", "IL_0045", "0A000593", "1011B", "0000003E"),
    Site("BigInteger32Cases::Shifts", "0600020F", "IL_0054", "0A000594", "1011B", "0000003F"),
    Site("NativeIntegerCases::SignedRotate", "06001299", "IL_0003", "0A0035D6", "10057", "0000002C"),
    Site("NativeIntegerCases::SignedRotate", "06001299", "IL_000B", "0A0035D7", "10057", "0000002E"),
    Site("NativeIntegerCases::UnsignedRotate", "0600129A", "IL_0003", "0A0035D8", "10057", "0000002F"),
    Site("NativeIntegerCases::UnsignedRotate", "0600129A", "IL_000B", "0A0035D9", "10057", "0000002D"),
    Site("Wide24Cases::SignedShift", "06001DAE", "IL_0087", "0A0053B8", "100C7", "000C0015"),
    Site("Wide24Cases::SignedShift", "06001DAE", "IL_00AA", "0A0053B9", "100C7", "000C0016"),
    Site("Wide24Cases::UnsignedShift", "06001DB5", "IL_0078", "0A0053DA", "100C7", "00040015"),
    Site("Wide24Cases::UnsignedShift", "06001DB5", "IL_0096", "0A0053DB", "100C7", "00040016"),
)
SITES = {site.raw: site for site in (*ROOTS, *CONTROLS)}
CALLS = {site.dispatch("28", site.raw): site for site in SITES.values()}
EXPECTED = {raw: 5 for raw in SITES}
CHILDREN = {
    "06002D06": ("UInt32", "RotateLeft", None),
    "06002D07": ("UInt64", "RotateLeft", "0A002D83"),
    "06002D09": ("UInt32", "RotateRight", None),
    "06002D0A": ("UInt64", "RotateRight", "0A002D84"),
}


def compare(left, right, prior, current):
    counts = Counter()
    pending = None
    for line, (old, new) in enumerate(zip_longest(left, right), 1):
        require(old and new, f"dispatch length changed at {line}")
        if pending:
            require(old == pending.dispatch(pending.opcode, pending.handler), f"wrong prior handler at {line}")
            if pending.token:
                frame = pending.frame()
                require(new == pending.dispatch("20000", pending.token, frame.row[7]),
                        f"wrong rotation dispatch at {line}")
                require(next(current, None) == frame, f"wrong rotation tree at {line}")
            else:
                require(old == new, f"native control changed at {line}")
            counts[pending.raw] += 1
            pending = None
            continue
        require(old == new, f"unrelated dispatch changed at {line}")
        pending = CALLS.get(old)
        if b"\t2000" in old and old.split(b"\t")[2] in (b"20000", b"20001"):
            require(list(prior_root(prior, signed.IMAGE)) == list(prior_root(current, signed.IMAGE)),
                    f"prior managed tree changed at {line}")
    require(not pending and counts == EXPECTED, "missing or duplicated rotation or control")
    require(next(prior, None) is None and next(current, None) is None, "extra managed roots")
    return counts


def managed_lines(stream, expected):
    # Bits* already has managed calls, including nested IsPow2. Remove only the
    # exact additions before hashing, so suspend/resume and old bytes survive.
    added = {("\t".join((*event.row, event.event)) + "\n").encode()
             for site in ROOTS for event in site.frame().events()}
    unchanged = sha256()
    for line in stream:
        if line not in added:
            unchanged.update(line)
        yield line.decode("utf8")
    require(unchanged.hexdigest() == expected, "prior managed bytes changed")


def check_baseline(folder):
    require(digest(folder / "audit.tsv") == AUDIT and digest(folder / "managed.tsv") == MANAGED,
            "wrong batch-sixteen baseline")


def inventory(folder):
    check_baseline(folder)
    counts = Counter()
    with (folder / "audit.tsv").open("rb") as stream:
        for line in stream:
            site = CALLS.get(line)
            if site:
                require(next(stream, None) == site.dispatch(site.opcode, site.handler), "wrong old dispatch")
                counts[site.raw] += 1
    require(counts == EXPECTED, "wrong baseline rotation inventory")
    for site in SITES.values():
        print(site.entry, site.evidence(counts[site.raw]), site.opcode, site.handler,
              site.token or "retained", site.child, sep="\t")


def replay(inputs, before, after):
    for name, sha in signed.INPUTS.items():
        require(digest(inputs / name) == sha, f"wrong Priority input {name}")
    for folder in before, after:
        for program in ("plain", "audit"):
            require(digest(folder / (program + ".log")) == signed.RESULT and
                    not (folder / (program + ".err")).stat().st_size, f"wrong {program} results in {folder}")
    check_baseline(before)
    with (before / "audit.tsv").open("rb") as left, (after / "audit.tsv").open("rb") as right, \
            (before / "managed.tsv").open(encoding="utf8", newline="") as old, \
            (after / "managed.tsv").open("rb") as new:
        return compare(left, right, parse_events(csv.reader(old, delimiter="\t")),
                       parse_events(csv.reader(managed_lines(new, MANAGED), delimiter="\t")))


def declaration(owner, scalar, method, token, handler):
    state = "NATIVE" if handler else "UNKNOWN"
    return dict(signed.DECLARATION, type=owner, name=method, tokens=token, before=state, after=state,
                signature=f"cc=00 arity=0 required=2 ({scalar},Int32)->{scalar}",
                handler_ids="MathScalar/" + handler if handler else "")


def changes(counts):
    require(counts == EXPECTED, "wrong rotation or control coverage")
    delta = []
    for site in ROOTS:
        old = declaration("System." + site.scalar, site.scalar, site.method, site.token, site.handler)
        count = counts[site.raw]
        delta.append(dict(old, after="ORIGINAL", handler_ids="", prior_handler=old["handler_ids"],
                          direct=str(count), sites=site.evidence(count), nested="0", nested_sites="",
                          retained="0", retained_sites=""))
    for token, (scalar, method, raw) in CHILDREN.items():
        # A UInt64 helper is shared by signed and unsigned wrappers, and has
        # its own retained public call. No direct UInt32 helper call was observed.
        control = SITES[raw] if raw else None
        old = declaration(BITS, scalar, method, token, control.handler if control else "")
        calls = [site for site in ROOTS if site.child == token]
        nested = sum(counts[site.raw] for site in calls)
        sites = sorted(f"{site.token}/IL_0002/{token}/{counts[site.raw]}" for site in calls)
        require(nested and all(site.method == method for site in calls), "wrong nested rotation direction")
        delta.append(dict(old, after="NATIVE+ORIGINAL" if control else "ORIGINAL",
                          prior_handler=old["handler_ids"], direct="0", sites="",
                          nested=str(nested), nested_sites=" ".join(sites),
                          retained=str(counts[raw]) if control else "0",
                          retained_sites=control.evidence(counts[raw]) if control else ""))
    return sorted(delta, key=lambda row: row["tokens"])


def classify(table, counts):
    delta = changes(counts)
    wanted = {item["tokens"]: item for item in delta}
    seen = set()
    tasks = defaultdict(Counter)
    for row in table:
        row["before"] = row["after"]
        token = row["tokens"]
        if row["module"] == "System.Private.CoreLib" and token in wanted:
            require(token not in seen, f"duplicate rotation declaration {token}")
            seen.add(token)
            item = wanted[token]
            prior = {field: item[field] for field in signed.DECLARATION}
            prior.update(after=item["before"], handler_ids=item["prior_handler"])
            require(row == prior, f"wrong rotation signature or native handler {token}")
            row.update(after=item["after"], handler_ids=item["handler_ids"])
        tasks[row["task"]][row["after"]] += 1
    require(len(seen) == len(delta) == 18, "missing rotation declaration")
    tasks["TOTAL"] = sum(tasks.values(), Counter())
    return delta, tasks


def project(index, counts, out):
    require(digest(index) == INDEX, "wrong batch-sixteen declarations")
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
    require(list(rows(folder / "changes.csv")) == changes(EXPECTED), "wrong rotation changes")
    manifest = (folder / "outputs.sha256").read_text(encoding="utf8").splitlines()
    require(manifest == [f"{sha}  {name}" for name, sha in OUTPUTS.items()], "wrong output manifest")
    for name, sha in OUTPUTS.items():
        path = folder / name
        if name != "declarations.csv" or path.exists():
            require(digest(path) == sha, f"wrong output digest for {name}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    keys = ("input", "index", "before", "after", "out")
    for key in keys:
        parser.add_argument("--" + key, type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--native", type=Path)
    mode.add_argument("--verify", type=Path)
    args = parser.parse_args()
    values = [getattr(args, key) for key in keys]
    if args.verify or args.native:
        if any(values):
            parser.error("inventory and compact verification are separate modes")
        if args.native:
            inventory(args.native)
        else:
            verify(args.verify)
            print("PASS batch seventeen compact tables")
        return
    if not all(values):
        parser.error("generation requires --input --index --before --after --out")
    require(not args.out.exists(), "output already exists")
    require(digest(args.index) == INDEX, "wrong batch-sixteen declarations")
    counts = replay(args.input, args.before, args.after)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.out.parent) as tmp:
        folder = Path(tmp) / "ledger"
        folder.mkdir()
        project(args.index, counts, folder)
        verify(folder)
        folder.rename(args.out)
    print("PASS batch seventeen Priority, 70 roots, 30 nested calls, 80 native controls, 18 declarations")


if __name__ == "__main__":
    main()
