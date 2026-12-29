"""Positive native witnesses for the newly observed NY5 methods, slots and services."""
from collections import Counter, defaultdict
from itertools import zip_longest

from priority_joint import CORE_SHA, INVENTORY, check
from priority_virtual_calls import SITES
from joint_report import records, write_table
from joint_stream import NATIVE, OUTCOME, actual_visit, fields
from priority import TRACE, binding


APPEND = {"060082BC": 10, "060082BD": 25, "060082BE": 5, "060082BF": 10}
ROOTS = {**APPEND, "06001ADD": 25, "06000888": 5, "06000889": 5}
PROPERTIES = {"06000A9B": "06000888", "06000A9C": "06000889"}
SITE = ("caller", "site", "opcode", "operand", "entry", "caller_method")
COLUMNS = (*SITE, "dispatch_site", "slot", "instantiation", "binding",
           "old_handler", "old_id", "handler", "id", "first", "last", "visits")


def declaration_key(row):
    return tuple(row[k] for k in ("scope", "assembly_identity", "type", "kind", "name", "signature"))


def declared_rows(index, core, tokens):
    result = {}
    for row in records(index):
        if row["module"] != core.assembly:
            continue
        for token in tokens.intersection(row["tokens"].split()):
            check(token not in result and row["type"] == core.method(token).owner, "duplicate or wrong owner")
            result[token] = row
    return result


def bindings(declarations, core):
    # The signed claim identifies the exact accessor, even when the property
    # owns two MethodDefs. Only its matching physical method can be credited.
    keys = {(*declaration_key(row), core.method(t).name): t for t, row in declarations.items()}
    check(len(keys) == len(declarations), "ambiguous signatures")
    stamps = {}
    for row in records(INVENTORY.with_name("evidence.csv")):
        tok = keys.get((*declaration_key(row), row["member_ref"]))
        if tok:
            stamp = binding(*(row[k] for k in ("assembly_identity", "type", "member_ref",
                                               "call_signature", "instantiation")))
            check(stamps.setdefault(stamp, tok) == tok, "ambiguous evidence")
    return stamps


def member(app, operand):
    # A closed MethodSpec can share a MemberRef with other instantiations.
    # Require the same owner, name and full uninstantiated signature.
    rid, inst = int(operand[2:], 16), ""
    if operand.startswith("2B"):
        ref, index = app.row(43, rid)
        check(ref & 1, "expected a MemberRef")
        rid, inst = ref >> 1, app.blob(index).hex()
    else:
        check(operand.startswith("0A"), "unexpected external call")
    owner, name, signature = app.row(10, rid)
    if owner & 7 == 4:  # TypeSpec. Preserve the raw type arguments separately.
        blob = app.blob(app.row(27, owner >> 3)[0])
        inst = blob.hex() + "/" + inst
        if blob[:2] in (b"\x15\x11", b"\x15\x12") and blob[2] < 192:
            size = 1 if blob[2] < 128 else 2
            parent = int.from_bytes(blob[2:2 + size], "big") & (0x7f if size == 1 else 0x3fff)
            if parent & 3 == 1:  # Same declaring TypeRef, same MemberRef name and signature.
                owner = (parent >> 2) << 3 | 1
    return (owner, app.string(name), app.blob(signature)), inst


def sites(app, stamps, previous):
    inventory, open_members = [], {}
    for row in records(INVENTORY):
        visit = tuple(row[k] for k in TRACE)
        key, inst = member(app, visit[3])
        stamp = row["binding"]
        tok = stamps.get(stamp)
        if tok:
            check(open_members.setdefault(key, tok) == tok, "ambiguous open signature")
        inventory.append((visit, key, inst, stamp))
    selected = {}
    for visit, key, inst, stamp in inventory:
        tok = open_members.get(key)
        if tok:
            selected[visit] = (tok, inst, stamp)
    # Preserve all interpolation controls from the NY3 -> NY4 projection,
    # including constrained Object.ToString and non-Int32 instantiations.
    expected = {}
    for row in records(previous / "calls.csv.gz"):
        if row["ny4_route"] != "10099":
            continue
        visit = tuple(row[k] for k in SITE)
        value = (row["slot"], member(app, visit[3])[1], row["binding"])
        check(selected.setdefault(visit, value) == value, "different prior interpolation target")
        for n in row["audit_rows"].split():
            check(int(n) not in expected, "duplicate prior visit")
            expected[int(n)] = (visit, row["ny4_id"])
    check(len(expected) == 1084, "wrong interpolation predecessor")
    return {("\t".join(k) + "\n").encode(): (k, *v) for k, v in selected.items()}, expected


def check_change(visit, tok, inst, old, new):
    if old == new:
        return
    target = PROPERTIES.get(tok, tok)
    check(target in ROOTS and new[3] == target and new[2] in OUTCOME, "wrong migrated implementation")
    if tok in APPEND:
        check(inst == "0a0108" and old[2:4] == ("10099", "00000028") and new[2] == "20000",
              "wrong AppendFormatted instantiation")
    elif tok in PROPERTIES:
        check(visit[2] == "6F" and old[2:4] == ("100E6", "0000001F" if tok == "06000A9B" else "00000020")
              and new[2] == "20000", "wrong property route")
    else:
        check(old[2:4] == ("10093", "0000000D") and
              (new[2] == "20001") == (visit[4] == "NullableCases::UnderlyingNull"), "wrong Nullable route")


def witnesses(args, app, core, folder):
    joint = folder / "joint"
    tokens = {x[2] for x in SITES}
    for row in records(joint / "definitions.csv.gz"):
        if any(int(row["added_" + event]) for event in ("direct", "nested", "service")):
            check(row["image"] == CORE_SHA, "unexpected image")
            tokens.add(row["method"])
    declarations = declared_rows(args.index, core, tokens)
    selected, expected = sites(app, bindings(declarations, core), args.previous)
    groups, pending = defaultdict(list), None
    skipped = Counter()
    with (args.before / "audit.tsv").open("rb") as before, (args.after / "audit.tsv").open("rb") as after:
        for n, (a, b) in enumerate(zip_longest(before, after), 1):
            check(a and b, "uneven dispatch streams")
            if b"\t10099\t" in a:
                check(pending and expected.pop(n, None) == (pending[0], fields(a, 6)[3]),
                      "unknown interpolation visit")
            check(a == b or pending, "unmapped migration")
            if pending:
                visit, token, inst, stamp = pending
                old, new = fields(a, 6), fields(b, 6)
                # A call to Object::.ctor may have no separate dispatch row.
                # No adjacent dispatch means no positive source witness here.
                if not NATIVE.fullmatch(old[2]) and old[2] not in OUTCOME:
                    check(a == b and token == "060006ED", "unexpected missing dispatch")
                    skipped[token] += 1
                else:
                    check_change(visit, token, inst, old, new)
                    if NATIVE.fullmatch(old[2]):
                        check(old[0] == visit[0], "wrong native caller")
                        key = (*visit, old[1], token, inst, stamp, *old[2:4], *new[2:4])
                        if key not in groups:
                            actual_visit(app, visit, old)
                            actual_visit(app, visit, new)
                        groups[key].append(n)
            pending = selected.get(a)
    check(not pending and not expected, "missing controls")
    write_table(folder, "controls.csv.gz", COLUMNS,
                ((*key, rows[0], rows[-1], len(rows)) for key, rows in sorted(groups.items())))
    return declarations, skipped
