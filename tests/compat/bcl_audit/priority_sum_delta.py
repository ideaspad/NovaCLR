"""Compare real Priority Sum call sites against the batch-sixteen capture.

From checkout root, Python 3.11, .NET SDK 10.0.403 and Windows x64 10.0.14:
python -B tests/compat/bcl_audit/priority_sum_delta.py --inputs PRIOR --before P16 \
    --index LEDGER16/declarations.csv --out NEW [--hosts RELEASE --runtime FX]
PRIOR contains Priority.dll, cases.tsv and trace.tsv. Without hosts, verify and
project P16 only. With hosts, replay the 28 original entries in three configurations.
Require unchanged native routes unless --promote METHOD/IL_xxxx (repeatable) or
--promote all is specified. Exit 0 means every selected visit and control matched.
Add --list-add to require List<Int32>.Add IL with System.Collections.dll loaded.
No SumProbe cases, no extrapolation from these entries to a new full ledger.
"""
import argparse
from collections import Counter
import csv
import hashlib
import json
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path.cwd() / "tests/compat/bcl_audit"))
import priority_sum as frozen
import sum_public_trace as public
from priority_char_compare import OUTPUTS
from test_sum_trace import LINQ, NAME, TARGET, parse_events, probe, reject, require, rows, transition


AUDIT = "40026e634b86f7024503bbff66aa78ca42c29e2d6e254a8d8a6ea3e796d75335"
MANAGED = "83416aa743861b80f3fe74a340e820fdded936cc29a61d7d129e3b9406fb36fe"
# Priority MemberRef -> declaring module, MethodDef, observed sites, test entries.
MEMBERS = {
    "0A0008EA": ("System.Linq", TARGET, 18, 14),
    "0A0039D9": ("System.Linq.Parallel", "0600007F", 14, 6),
    "0A00029C": ("System.Linq.AsyncEnumerable", "060000A5", 17, 8),
}
SUM = "0A0008EA"
UNVISITED = ("Grouping32Cases::Bounds", "IL_0055", "28", SUM, "Grouping32Cases::Bounds", "06000C97")
# Linq19.cs initializes the list with int.MaxValue and 1 before the caught Sum.
OVERFLOW = ("06000F86", "IL_004D")


# Grouping32.Snapshot starts with three initializer calls and appends once
# after constructing the query. Linq19.EmptyAndOverflow appends twice.
# Both lists start empty. The unrelated builder shares the native handler.
LIST_ADD = "0A000ACD"
BUILDER_ADD = "0A001B12"
ADD_SITES = {
    ("06000C96", "IL_0007"): "empty", ("06000C96", "IL_000E"): "fast",
    ("06000C96", "IL_0015"): "fast", ("06000C96", "IL_008F"): "fast",
    ("06000F86", "IL_0040"): "empty", ("06000F86", "IL_0047"): "fast",
}


def add_inventory(calls):
    owners = {LIST_ADD: ("System.Collections", "System.Collections.Generic.List`1"),
              BUILDER_ADD: ("System.Linq.Expressions", "System.Runtime.CompilerServices.ReadOnlyCollectionBuilder`1")}
    sites = set()
    builder_sites = set()
    for call in calls:
        token = call.get("token")
        if token not in owners or call["method"] not in ("06000C96", "06000F86", "060008B6"):
            continue
        assembly, owner = owners[token]
        identity = assembly + ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a"
        require(call["op"] == "6F" and call["name"] == "Add" and call["type"] == owner and
                call["identity"] == identity and call["signature"] == "cc=20 arity=0 required=1 (!0)->Void" and
                call["instantiation"] == f"class [{assembly}]{owner}<Int32>", "wrong Add reference")
        if token == LIST_ADD:
            sites.add((call["method"], call["site"]))
        else:
            builder_sites.add((call["method"], call["site"]))
    require(ADD_SITES.keys() == sites and len(builder_sites) == 3, "wrong Add sites")


def inventory(opts):
    archive = frozen.ARCHIVE
    locked = frozen.report.baseline.read_json(archive / "priority-summary.json", frozen.SUMMARY)
    for name, key in (("Priority.dll", "dll"), ("cases.tsv", "cases"), ("trace.tsv", "trace")):
        require(frozen.digest(opts.inputs / name) == locked[key + "_sha256"], "wrong " + name)
    table = archive / "priority-sites.csv"
    require(frozen.digest(table) == locked["sites_sha256"], "wrong site archive")
    require(frozen.digest(opts.index) == OUTPUTS["declarations.csv"], "wrong batch-sixteen ledger")
    with opts.index.open(encoding="utf8", newline="") as stream:
        shared = {(r["module"], r["tokens"]): r for r in csv.DictReader(stream)
                  if r["handler_ids"] == "LinqArray/00000006" and r["after"] == "NATIVE"}
    require(shared.keys() == {m[:2] for m in MEMBERS.values()}, "unclassified native alias")
    dll = opts.inputs / "Priority.dll"
    calls = frozen.priority.inspect(dll, opts.out / "reader")
    if opts.list_add:
        add_inventory(calls)
    decoded = {}
    for call in calls:
        raw = call.get("token")
        if raw not in MEMBERS:
            continue
        declaration = shared[MEMBERS[raw][:2]]
        key = tuple(declaration[k] for k in ("assembly_identity", "type", "name", "signature"))
        require(tuple(call[k] for k in ("identity", "type", "name", "signature")) == key and
                call["op"] == "28" and not call["instantiation"], f"wrong reference {call}")
        trace = (call["caller"], call["site"], "28", raw, call["caller"], call["method"])
        require(trace not in decoded, "duplicate physical call")
        decoded[trace] = frozen.priority.site(call)[3]
    # The pinned PE has no other occurrences of these operands. This extra
    # cross-check catches references skipped by the ordinary call decoder.
    data = dll.read_bytes()
    for raw, (_, _, sites, _) in MEMBERS.items():
        operand = int(raw, 16).to_bytes(4, "little")
        require(data.count(operand) == data.count(b"\x28" + operand) ==
                sum(t[3] == raw for t in decoded) == sites + int(raw == SUM), "operand inventory " + raw)
    actual = {tuple(row[k] for k in frozen.priority.TRACE): row["binding"]
              for row in frozen.report.rows(table) if row["token"] in MEMBERS}
    require(decoded.keys() - actual.keys() == {UNVISITED} and
            all(decoded.get(k) == v for k, v in actual.items()), "wrong static/observed join")
    return decoded, actual, locked


def project(opts, static, indexed, locked):
    selected = {t[4] for t in indexed}
    require(len(selected) == 28, "entry set changed")
    cases = [line for line in (opts.inputs / "cases.tsv").read_text(encoding="utf8").splitlines()
             if "::".join(line.split("\t")[:2]) in selected]
    entries = [e for e in locked["entries"] if e in selected]
    require(["::".join(line.split("\t")[:2]) for line in cases] == entries, "case order")
    (opts.out / "cases.tsv").write_text("\n".join(cases) + "\n", encoding="utf8", newline="\n")
    logs(opts.before, locked["entries"])
    keys = {e.encode() for e in entries}
    records = []
    for name, expected in (("audit.tsv", AUDIT), ("managed.tsv", MANAGED)):
        digest = hashlib.sha256()
        with (opts.before / name).open("rb") as stream:
            for line in stream:
                digest.update(line)
                if name == "audit.tsv":
                    if line.rsplit(b"\t", 2)[1] in keys:
                        records.append(line)
                    else:
                        require(b"\t1002F\t00000006\t" not in line and b"\t0A0008EA\t" not in line,
                                "unclassified Sum outside selection")
                else:
                    require(line.split(b"\t", 1)[0] not in keys, "unexpected prior managed visit")
        require(digest.hexdigest() == expected, f"wrong batch-sixteen {name}")
    subset = opts.out / "before.tsv"
    subset.write_bytes(b"".join(records))
    require(frozen.digest(subset) == "7dc16dbb193aa36f5a81ef650a31dc1ab3451b558719efed83f440b8cd6ef6ee",
            "wrong dispatch projection")
    before = rows(subset)
    visits = Counter()
    for i, row in enumerate(before):
        if row[3] in MEMBERS:
            require(row in indexed and before[i + 1] == (*row[:2], *probe.NATIVE["Sum"], *row[4:]),
                    "missing or crossed dispatch")
            visits[row] += 1
        if row[2:4] == probe.NATIVE["Sum"]:
            require(i and before[i - 1] in indexed, "unrecognized shared route")
    require(visits == Counter({site: 5 for site in indexed}), "visit counts changed")
    with (opts.out / "sites.tsv").open("x", encoding="utf8", newline="") as stream:
        writer = csv.writer(stream, delimiter="\t", lineterminator="\n")
        writer.writerow((*frozen.priority.TRACE, "module", "definition", "binding", "prior_visits"))
        for site in sorted(static):
            writer.writerow((*site, *MEMBERS[site[3]][:2], static[site], visits[site]))
    for raw, (module, token, count, roots) in MEMBERS.items():
        matching = [s for s in visits if s[3] == raw]
        require(len(matching) == count and len({s[4] for s in matching}) == roots, "entry drift")
        print(module, token, "entries", roots, "sites", count, "P16 native visits", 5 * count)
    print("Not reached", *UNVISITED, flush=True)
    return before, entries


def logs(folder, entries):
    expected = [f"PASS {e} 5" for e in entries]
    expected.append(f"NovaCLR priority methods={len(entries)} rows={5 * len(entries)} exceptions=0")
    for host in ("audit", "plain"):
        require((folder / (host + ".log")).read_text(encoding="utf8").splitlines() == expected and
                not (folder / (host + ".err")).stat().st_size, f"{host} result drift in {folder.name}")


def expected_sites(indexed, promoted):
    options = {s[5] + "/" + s[1]: s for s in indexed if s[3] == SUM}
    if promoted == ["all"]:
        return set(options.values())
    require(len(set(promoted)) == len(promoted) and set(promoted) <= options.keys(),
            "unknown, duplicate or unvisited promotion site")
    return {options[k] for k in promoted}


def align_callbacks(before, after, targets):
    # The native handler is recorded on entry. A linked method records its
    # return/unwind after callbacks. The only deferred callbacks here belong
    # to the same entry and have a different physical caller. Preserve every
    # instruction and require the exit immediately after the *old* sequence.
    require(len(before) == len(after), "dispatch length changed")
    aligned = list(after)
    for i, call in enumerate(before):
        if call not in targets:
            continue
        end = i + 2
        while end < len(before) and before[end][4] == call[4] and before[end][5] != call[5]:
            end += 1
        if end > i + 2:
            require(after[i + 1:end - 1] == before[i + 2:end], f"callback sequence changed at {call}")
            aligned[i + 1:end] = [after[end - 1], *after[i + 1:end - 1]]
    return aligned


def joint_roots(before, aligned, managed, dll, targets):
    """Verify mixed roots in dispatch order before applying the original Sum checks."""
    from list_add_events import ADD, ADD_TOKEN, verify_add

    expected = list(before)
    roots = iter(parse_events(managed))
    sums = []
    visits = Counter()
    for i, call in enumerate(before):
        if call in targets:
            root = next(roots, None)
            require(isinstance(root, public.LinkedFrame) and root.row[5:7] == (LINQ, TARGET),
                    f"expected Sum before next Add at {call}")
            sums.extend(e.row + (e.event,) for e in root.events())
        elif call[3] == LIST_ADD:
            site = (call[5], call[1])
            require(site in ADD_SITES and call[2] == "6F" and
                    before[i + 1] == (*call[:2], *probe.NATIVE["Add"], *call[4:]), "wrong prior Add")
            marker = (ADD, call[1], "20000", ADD_TOKEN, *call[4:])
            require(aligned[i + 1] == marker, f"expected managed Add at {call}")
            root = next(roots, None)
            require(isinstance(root, public.LinkedFrame), f"missing Add at {call}")
            verify_add(root, dll, call, ADD_SITES[site])
            expected[i + 1] = marker
            visits[site] += 1
    require(next(roots, None) is None and visits == Counter({s: 5 for s in ADD_SITES}),
            "wrong joint root coverage")
    return expected, sums


def add_counts(dispatch):
    from list_add_events import ADD_TOKEN

    counts = Counter()
    for i, call in enumerate(dispatch):
        if call[3] not in (LIST_ADD, BUILDER_ADD):
            continue
        marker = dispatch[i + 1][2:4]
        if call[3] == BUILDER_ADD:
            require(marker == probe.NATIVE["Add"], "builder Add changed")
            counts["builder_native"] += 1
        elif marker == probe.NATIVE["Add"]:
            counts["native"] += 1
        else:
            require(marker == ("20000", ADD_TOKEN), "unknown Add marker")
            counts[ADD_SITES[call[5], call[1]]] += 1
    require(counts["builder_native"] == 15 and counts.total() == 45, "missing Add control")
    return dict(counts)


def compare(before, after, managed, dll, targets, list_add=False):
    outcomes = ["unwind" if (row[5], row[1]) == OVERFLOW else "return"
                for row in before if row in targets]
    aligned = align_callbacks(before, after, targets)
    if list_add:
        before, managed = joint_roots(before, aligned, managed, dll, targets)
    transition(before, aligned, managed, dll, outcomes, targets)
    branches = Counter()
    for root in parse_events(managed):
        outcome = root.outcome
        outer, = public.children(root, (public.OUTER, outcome))
        if any(c.row[5:7] == (LINQ, public.SPAN[3]) for c in outer.children):
            attempt, span = public.children(outer, (public.TRY, "return"), (public.SPAN, outcome))
            public.children(span)
            branches["span"] += 1
        else:
            attempt, = public.children(outer, (public.TRY, "return"))
            # Non-contiguous sources cannot be credited by a TryGetSpan attempt
            # alone. The loop and finally belong to Enumerable.Sum<T,TResult>.
            sites = [c.row[3:5] for c in outer.children]
            require(sites.count(("IL_0028", "0A000043")) == 1 and ("IL_0051", "0A000026") in sites and
                    sites.count(("IL_005E", "0A000027")) == 1 and
                    sites.index(("IL_0028", "0A000043")) < sites.index(("IL_0051", "0A000026")) <
                    sites.index(("IL_005E", "0A000027")), "missing enumerator or disposal")
            branches["enumerator"] += 1
        public.children(attempt)
        require(sum(e.event == "throw" for e in root.events()) == int(outcome == "unwind"),
                "Sum throw path changed")
        branches[outcome] += 1
    return dict(branches)


def controls(before, indexed, dll):
    eligible = expected_sites(indexed, ["all"])
    reject(expected_sites, indexed, ["06000C97/IL_0055"])
    reject(compare, before, before, [], dll, eligible)
    reject(compare, before, before[:-1], [], dll, set())
    for raw in MEMBERS:
        i = next(i for i, r in enumerate(before) if r[3] == raw)
        changed = before.copy()
        changed[i + 1] = public.prior.replacement(before[i], "return")
        reject(compare, before, changed, [], dll, set())
    # A single hit with a credible wrapper but no closed child must fail.
    first = next(r for r in before if r in eligible and (r[5], r[1]) != OVERFLOW)
    index = before.index(first)
    changed = [first, public.prior.replacement(first, "return")]
    edge = (first[4], dll, first[5], first[1], first[3], LINQ, TARGET, NAME)
    fake = [(*edge, "enter"), (*edge, "return")]
    pair = before[index:index + 2]
    reject(compare, pair, changed, fake, dll, {first})
    nested = (first[4], LINQ, TARGET, *public.OUTER)
    span = (first[4], LINQ, public.OUTER[3], *public.SPAN)
    attempt = (first[4], LINQ, public.OUTER[3], *public.TRY)
    mock = [fake[0], (*nested, "enter"), (*attempt, "enter"), (*attempt, "return"),
            (*span, "enter"), (*span, "return"), (*nested, "return"), fake[1]]
    require(compare(pair, changed, mock, dll, {first}) == {"span": 1, "return": 1}, "checker fixture")
    reject(compare, pair, changed, mock[:4] + mock[6:], dll, {first})
    # Exercise a real callback window, including a same-length swap and a
    # premature completion. Neither may be hidden by moving the result.
    i = next(i for i, c in enumerate(before) if c in eligible and before[i + 2][5] != c[5])
    old = before[i:i + 4]
    result = public.prior.replacement(old[0], "return")
    valid = [old[0], old[2], old[3], result]
    require(align_callbacks(old, valid, eligible) == [old[0], result, *old[2:]], "callback aligner")
    reject(align_callbacks, old, [old[0], old[3], old[2], result], eligible)
    reject(align_callbacks, old, [old[0], result, *old[2:]], eligible)


def capture(opts, entries, label, images, binaries):
    out = opts.out / label
    out.mkdir()
    args = [part for image in images for part in ("--load", image)]
    args += [opts.inputs / "Priority.dll", opts.out / "cases.tsv"]
    codes = {}
    for host, binary in binaries.items():
        extra = [out / "audit.tsv", out / "managed.tsv"] if host == "audit" else []
        with (out / (host + ".log")).open("xb") as log, (out / (host + ".err")).open("xb") as err:
            codes[host] = subprocess.run([binary, *args, *extra], stdout=log, stderr=err,
                                         timeout=300).returncode
    (out / "capture.json").write_text(json.dumps({"loads": [p.name for p in images], "exit": codes},
                                                  indent=2), encoding="utf8")
    require(not any(codes.values()), f"{label} exits {codes}")
    logs(out, entries)
    return rows(out / "audit.tsv"), rows(out / "managed.tsv")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("inputs", "before", "index", "out", "hosts", "runtime"):
        parser.add_argument("--" + arg, type=lambda v: Path(v).resolve(),
                            required=arg not in ("hosts", "runtime"))
    parser.add_argument("--promote", action="append", default=[])
    parser.add_argument("--list-add", action="store_true", help="expect Add IL in missing/complete")
    opts = parser.parse_args()
    if bool(opts.hosts) != bool(opts.runtime) or ((opts.promote or opts.list_add) and not opts.hosts):
        parser.error("promotions need a new capture and both --hosts and --runtime")
    opts.out.mkdir(parents=True)
    static, indexed, locked = inventory(opts)
    targets = expected_sites(indexed, opts.promote)
    before, entries = project(opts, static, indexed, locked)
    dll = locked["dll_sha256"]
    controls(before, indexed, dll)
    if not opts.hosts:
        print("PASS P16 projection and checker controls only")
        return
    frozen.report.verify_runtime(opts.runtime)
    binaries = {k: opts.hosts / (v + ".exe") for k, v in
                (("plain", "priority_plain"), ("audit", "bcl_audit_host"))}
    images = [opts.runtime / "Microsoft.VisualBasic.Core.dll", *probe.checked_images(opts.runtime)]
    standard = images[:3]
    require([p.stem for p in standard] == ["Microsoft.VisualBasic.Core", "System.Runtime",
                                          "System.Private.CoreLib"], "wrong standard loads")
    missing = [p for p in images if p.name != "System.Linq.dll"]
    files = [*images, *binaries.values(), opts.inputs / "Priority.dll", opts.out / "cases.tsv"]
    hashes = {p.name: frozen.digest(p) for p in files}
    require(hashes["Priority.dll"] == dll, "caller drift")
    (opts.out / "inputs.json").write_text(json.dumps(hashes, indent=2), encoding="utf8")
    results = {}
    results["promote"] = sorted(s[5] + "/" + s[1] for s in targets)
    for label, supplied in (("standard", standard), ("missing", missing), ("complete", images)):
        after, managed = capture(opts, entries, label, supplied, binaries)
        allowed = targets if label == "complete" else set()
        branches = compare(before, after, managed, dll, allowed, opts.list_add and label != "standard")
        actual = sum(1 for r in after if r[2] in ("20000", "20001") and r[3] == TARGET)
        results[label] = dict(original=actual, native=sum(r[3] == SUM for r in after) - actual,
                              branches=branches)
        if opts.list_add:
            results[label]["list_add"] = add_counts(after)
        print(label, results[label], flush=True)
    require(all(frozen.digest(p) == hashes[p.name] for p in files), "capture inputs changed")
    (opts.out / "summary.json").write_text(json.dumps(results, indent=2), encoding="utf8")
    print("PASS selected Priority entries only", len(entries), "rows", 5 * len(entries))


if __name__ == "__main__":
    main()
