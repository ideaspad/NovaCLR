"""Projection of joint Priority captures. Never update a declaration ledger here."""
from collections import Counter
import csv
import gzip
from hashlib import sha256
import io
import json

from joint_pe import check
from joint_stream import EVENTS, NATIVE, fields
from linked_events import LinkedFrame, parse_events
from assign import digest
from priority import binding

CALLS = ("direct", "nested", "return", "unwind", "throw", "rethrow", "service", "legacy")
FILES = {"definitions.csv.gz", "edges.csv.gz", "roots.csv.gz", "events.tsv.gz",
         "renumbered.csv", "siblings.csv.gz", "summary.json"}


def compressed(path):
    return gzip.GzipFile(filename=str(path), mode="wb", mtime=0, compresslevel=9)


def write_table(folder, file, header, rows):
    path = folder / file
    with compressed(path) if file.endswith(".gz") else path.open("wb") as out:
        with io.TextIOWrapper(out, encoding="utf8", newline="") as text:
            writer = csv.writer(text, lineterminator="\n")
            writer.writerow(header)
            writer.writerows(rows)


def records(path):
    with (gzip.open if path.suffix == ".gz" else open)(path, mode="rt", encoding="utf8", newline="") as stream:
        yield from csv.DictReader(stream)


def uncompressed_digest(path):
    if path.suffix != ".gz":
        return digest(path)
    h = sha256()
    with gzip.open(path, "rb") as stream:
        for block in iter(lambda: stream.read(1 << 16), b""):
            h.update(block)
    return h.hexdigest()


def declared(index, nodes, images):
    """Join by actual implementing module and MethodDef, excluding fields and ambiguous accessors."""
    names = {image.assembly: key for key, image in images.items()}
    found = {}
    for row in records(index):
        owner = names.get(row["module"])
        if owner is None or row["kind"] != "method":
            continue
        key = (owner, row["tokens"])
        if key not in nodes:
            continue
        method = images[owner].method(key[1])
        check(key not in found and method.full_name == row["type"] + "::" + row["name"]
              and row["static"] == "IL", "declaration identity mismatch")
        found[key] = row
    return found


def direct_sites(inventory, declarations):
    """Positive witnesses only. Do not infer the absence of other native paths."""
    by_signature = {}
    for key, row in declarations.items():
        signature = binding(row["assembly_identity"], row["type"], row["name"], row["signature"], "")
        check(signature not in by_signature, "ambiguous native signature")
        by_signature[signature] = key
    sites = {}
    for row in records(inventory):
        target = by_signature.get(row["binding"])
        if target:
            site = tuple(row[k] for k in ("caller", "site", "opcode", "token", "entry", "method"))
            check(site not in sites, "duplicate native site")
            sites[site] = target
    return sites


def sibling_calls(path, sites, app, images):
    """Require both the complete physical site and adjacent selected handler."""
    if not sites:
        return Counter()
    raw_tokens = {key[3].encode("ascii") for key in sites}
    hits = Counter()
    previous = None
    with path.open("rb") as stream:
        for raw in stream:
            if previous:
                row = fields(raw, 6)
                if row[2] not in ("20000", "20001"):
                    check(NATIVE.fullmatch(row[2]) and
                          (row[0], row[1], *row[4:]) == (*previous[:2], *previous[4:]),
                          "wrong native route at a direct site")
                    check(app.method(row[5]).full_name == row[0], "native caller name mismatch")
                    code, (ref_name, _, _) = app.site(row[5], row[1], previous[3])
                    image, token = sites[previous]
                    check(code[:2].upper() == previous[2] and ref_name == images[image].method(token).name,
                          "wrong direct signature member")
                    hits[(*sites[previous], *previous, row[2], row[3])] += 1
                previous = None
            if raw.split(b"\t", 4)[3] in raw_tokens:
                key = fields(raw, 6)
                if key in sites:
                    previous = key
    check(not previous, "missing native dispatch")
    return hits


def totals(counts, added):
    result = Counter()
    for (delta, source, method, kind), count in counts.items():
        if delta == added:
            result[kind] += count
    return {key: result[key] for key in CALLS}


def build_tables(out, replay, inputs, ledger, inventory, before, after):
    counts = replay.calls
    nodes = {(sha, token) for new, sha, token, event in counts if new and event in ("direct", "nested")}
    decl = declared(ledger, nodes, replay.images)
    physical = direct_sites(inventory, decl)
    left = sibling_calls(before / "audit.tsv", physical, replay.app, replay.images)
    right = sibling_calls(after / "audit.tsv", physical, replay.app, replay.images)
    native = Counter()
    for key, n in right.items():
        native[key[:2]] += n
    write_table(out, "siblings.csv.gz",
                ("target", "method", "caller", "site", "opcode", "operand", "entry", "caller_method",
                 "handler", "operation", "before", "after"),
                ((*k, left[k], right[k]) for k in sorted(left.keys() | right.keys())))
    names = {(sha, token) for _, sha, token, _ in counts}

    def definitions():
        for sha, token in sorted(names):
            m = replay.images[sha].method(token)
            info = decl.get((sha, token), {})
            added = (sha, token) in nodes
            mixed = added and native[sha, token] > 0
            yield (sha, token, m.full_name, m.signature.hex(), f"{m.impl:04X}", len(m.code),
                   sha256(m.code).hexdigest() if m.code else "", info.get("task", ""), info.get("after", ""),
                   "MIXED" if mixed else "IL_OBSERVED" if added else "", native[sha, token],
                   *(counts[flag, sha, token, event] for flag in (False, True) for event in CALLS))

    write_table(out, "definitions.csv.gz",
                ("image", "method", "name", "signature", "impl", "il_size", "il_sha256", "task", "prior",
                 "observation", "native_after", *(tag + k for tag in ("retained_", "added_") for k in CALLS)),
                definitions())
    write_table(out, "edges.csv.gz",
                ("source", "caller", "site", "operand", "target", "method", "role", "instruction", "calls"),
                ((*key, n) for key, n in sorted(replay.edges.items())))
    write_table(out, "renumbered.csv",
                ("caller", "site", "opcode", "operand", "entry", "caller_method",
                 "dispatch_site", "handler", "old_id", "new_id", "calls"),
                ((*key, n) for key, n in sorted(replay.renumbered.items())))
    qualified = {key[:6] for key in replay.sites}
    summary = {
        "inputs": inputs,
        "images": {key: [im.assembly, im.version, im.mvid] for key, im in replay.images.items()},
        "records": dict(replay.counts),
        "added": totals(counts, True), "retained": totals(counts, False),
        "added_definitions": len(nodes),
        "added_entries": len({k[9:11] for k in replay.sites}),
        "direct_signature_witnesses": sum(native.values()),
        "mixed_definitions": sum(native[node] > 0 for node in nodes),
        "physical_sites": len({(k[5], k[1], k[3]) for k in qualified}),
        "entry_qualified_sites": len(qualified),
        "renumbered": sum(replay.renumbered.values()),
        "delegate_invoke_dispatches": sum(replay.delegates.values()),
    }
    (out / "summary.json").write_text(json.dumps(summary, indent=2, sort_keys=True) + "\n",
                                      encoding="utf8", newline="\n")
    text = "".join(f"{uncompressed_digest(out / name)}  {name}\n" for name in sorted(FILES))
    (out / "contents.sha256").write_text(text, encoding="ascii", newline="\n")
    return summary


def replay_into(out, replay, before, after):
    with compressed(out / "events.tsv.gz") as events, compressed(out / "roots.csv.gz") as raw, \
            io.TextIOWrapper(raw, encoding="utf8", newline="") as table:
        writer = csv.writer(table, lineterminator="\n")
        writer.writerow(("audit_row", "first", "last", "caller", "site", "opcode", "operand", "entry",
                         "caller_method", "dispatch_site", "old_handler", "old_id", "outcome", "method", "name"))

        def emit(edge, first, rows):
            writer.writerow((edge.number, first, first + len(rows) - 1, *edge.visit,
                             *edge.older[1:4], edge.newer[2], edge.newer[3], edge.newer[0]))
            events.writelines(rows)

        replay.run(before, after, emit)


def check_manifest(folder, expected=None):
    file = folder / "contents.sha256"
    if expected:
        check(digest(file) == expected, "unexpected compact manifest")
    table = [line.split("  ", 1) for line in file.read_text(encoding="ascii").splitlines()]
    check([row[1] for row in table] == sorted(FILES), "wrong compact file list")
    for fingerprint, name in table:
        check(uncompressed_digest(folder / name) == fingerprint, "wrong digest for " + name)


def verify(folder, expected=None, *, virtual_calls=(), implicit_faults=()):
    """Validate compact files without claiming a replay of the absent historical rows."""
    check_manifest(folder, expected)
    summary = json.loads((folder / "summary.json").read_text(encoding="utf8"))
    roots = iter(records(folder / "roots.csv.gz"))
    observed = Counter()
    root_count = 0
    last = line = 0
    source = summary["inputs"]["Priority.dll"]
    with gzip.open(folder / "events.tsv.gz", "rt", encoding="utf8") as stream:
        rows = (raw.rstrip("\r\n").split("\t") for raw in stream)
        for tree in parse_events(rows, virtual_calls=virtual_calls, implicit_faults=implicit_faults):
            row = next(roots, None)
            check(row and isinstance(tree, LinkedFrame), "unmatched compact frame")
            key = tree.row
            check(key[1] == source and (key[0], *key[2:5], *key[6:8]) ==
                  tuple(row[k] for k in ("entry", "caller_method", "dispatch_site", "operand", "method", "name"))
                  and tree.outcome == {"20000": "return", "20001": "unwind"}.get(row["outcome"]),
                  "compact dispatch mismatch")
            count = 0
            for event in tree.events():
                check(event.event in EVENTS, "unsupported compact event")
                kind = event.event
                if kind == "enter":
                    kind = "direct" if event.row[1] == source else "nested"
                observed[(*event.row[5:7], kind)] += 1
                count += 1
            check(int(row["first"]) > last and int(row["audit_row"]) > line and
                  int(row["last"]) - int(row["first"]) + 1 == count, "compact position mismatch")
            last, line = int(row["last"]), int(row["audit_row"])
            root_count += 1
    check(next(roots, None) is None and root_count == summary["records"]["added_roots"], "wrong root count")
    totals_by_node = Counter()
    mixed = Counter()
    added = Counter(dict.fromkeys(CALLS, 0))
    for row in records(folder / "siblings.csv.gz"):
        mixed[row["target"], row["method"]] += int(row["after"])
    for row in records(folder / "definitions.csv.gz"):
        node = row["image"], row["method"]
        for key in CALLS:
            n = int(row["added_" + key])
            totals_by_node[(*node, key)] += n
            added[key] += n
        calls = int(row["added_direct"]) + int(row["added_nested"])
        check(calls == int(row["added_return"]) + int(row["added_unwind"]), "unbalanced method calls")
        role = "MIXED" if calls and mixed[node] else "IL_OBSERVED" if calls else ""
        check(row["observation"] == role and int(row["native_after"]) == mixed[node], "wrong source role")
    check(totals_by_node == observed and added == summary["added"], "unmatched MethodDef counts")
    check(sum(observed.values()) == summary["records"]["added_rows"], "wrong added event count")
    return summary
