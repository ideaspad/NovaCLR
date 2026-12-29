"""Reject in-memory corruptions of a real DecimalScale capture without changing its files."""
from collections import Counter
from pathlib import Path
import argparse
import tempfile

import scale_proof as p


def children_end(rows, first):
    depth = 0
    for idx in range(first, len(rows)):
        event = rows[idx][-1]
        depth += (event == "enter") - (event in ("return", "unwind"))
        if not depth:
            return idx + 1
    raise ValueError("unclosed frame in source")


def mutation(rows, token, event, mode):
    changed = [r.copy() for r in rows]
    i = next(i for i, r in enumerate(changed) if (r[6], r[-1]) == (token, event))
    end = children_end(changed, i)
    if mode == "service":
        changed[i:end] = [changed[i][:-1] + ["service"]]
    elif mode == "frame":
        changed[i:end] = [changed[i][:-1] + ["enter"], changed[i][:-1] + ["return"]]
    elif mode == "delete":
        del changed[i:end]
    elif mode == "offset":
        for j in {i, end-1}:
            changed[j][3] = "IL_001A"
    elif mode == "spec":
        for j in {i, end-1}:
            changed[j][4] = "2B00017B"  # int rather than decimal
    elif mode == "swap_type":
        changed[i][4] = "2B0004B3" if token == "0600812F" else "2B0000AF"
    else:
        raise ValueError(mode)
    return changed


def require_rejection(check, diagnostic):
    try:
        check()
    except ValueError as error:
        if diagnostic not in str(error):
            raise
    else:
        raise AssertionError(f"accepted invalid evidence: {diagnostic}")


def check_inventory(opt):
    lines = (opt.out / "inputs.sha256").read_text(encoding="utf-8").splitlines()
    source = next(i for i, line in enumerate(lines) if line.endswith("decimal_scale.py"))
    missing = lines[:source] + lines[source + 1:]
    modified = [*missing, "0" * 64 + lines[source][64:]]
    extra = [*lines, "0" * 64 + "  unknown.txt"]
    for changed, reason in ((missing, "unexpected input inventory"), (extra, "unexpected input inventory"),
                            (modified, "manifest drift decimal_scale.py"), (lines * 2, "bad input manifest")):
        require_rejection(lambda: p.manifest_inputs(changed, opt.hosts), reason)
    with tempfile.TemporaryDirectory(prefix="decimal-headers-") as temporary:
        directory = Path(temporary)
        for name in p.HEADERS:
            target = directory / f"{name}.tsv"
            rows = (opt.out / target.name).read_bytes().splitlines(keepends=True)
            target.write_bytes(b"incorrect header\n" + b"".join(rows[1:]))
            require_rejection(lambda: p.report_rows(directory, name), "wrong header " + name)
    print(f"PASS four manifest controls and {len(p.HEADERS)} independent header checks")


def run(opt):
    p.imports(opt.root)
    core, _, sites, plans, groups = p.input_files(opt.out, opt.runtime, opt.hosts)
    p.check_reports(opt.out, sites, groups)
    check_inventory(opt)
    meta = p.metadata(opt.out / "caller/bin/Release/net10.0/DecimalScale.dll", core)
    reverse = groups["reverse"]
    wrong = dict(reverse, linked_length=not reverse["linked_length"])
    require_rejection(lambda: p.check_group(opt.out, "reverse", wrong, sites, plans, meta), "top-level frames")
    if reverse["linked_length"]:
        changed = [list(row) for row in reverse["managed"]]
        for row in changed:
            if row[6] == "060009E2":
                row[4] = "0A000016"
        require_rejection(lambda: p.check_group(opt.out, "reverse", dict(reverse, managed=changed),
                                                sites, plans, meta), "wrong length observer")
    wrong = dict(reverse, linked_chars=not reverse["linked_chars"])
    require_rejection(lambda: p.check_group(opt.out, "reverse", wrong, sites, plans, meta), "top-level frames")
    if reverse["linked_chars"]:
        for target, substitute, reason in (("060009E1", "0A000016", "wrong char observer"),
                                           ("06008364", "2B0004B3", "wrong char service")):
            altered = [list(row) for row in reverse["managed"]]
            for row in altered:
                if row[6] == target and (target == "060009E1" or row[2] == "060009E1"):
                    row[4] = substitute
            require_rejection(lambda: p.check_group(opt.out, "reverse", dict(reverse, managed=altered),
                                                    sites, plans, meta), reason)
    counts = Counter()
    tests = {
        ("scale", "decimalD10PosLWord0"): [
            ("060003F3", "enter", "service"), ("06000473", "enter", "service"),
            ("06000474", "enter", "service"), ("0600045C", "enter", "service"),
            ("06001CD9", "enter", "service"), ("0600063A", "enter", "service"),
            ("0600063C", "enter", "service"), ("0600063E", "enter", "service"),
            ("06000699", "enter", "service"), ("06000699", "enter", "delete"),
            ("060077FE", "service", "delete"), ("0600812F", "service", "swap_type"),
            ("06008364", "service", "swap_type"), ("060077FE", "service", "frame"),
            ("0600812F", "service", "frame"), ("06008364", "service", "frame"),
        ],
        ("reverse", "MathScaledHResult"): [
            ("06000693", "enter", "spec"), ("06000693", "throw", "offset"),
            ("060020DB", "enter", "service"), ("06001F56", "service", "delete"),
            ("06001F58", "service", "delete"), ("06000C87", "service", "delete"),
        ],
    }
    for (group, name), mutations in tests.items():
        entry = "Entry::" + name
        raw = [r for r in groups[group]["managed"] if r[0] == entry]
        raw = raw[:children_end(raw, 0)]
        expected = p.route(group, name, p.operands(group, name, 0, plans), Counter())
        frame, = list(p.parse_events(raw))
        p.require(frame.row == (entry, p.CLIENT, *sites[name][:3], p.CORE, *sites[name][3:]), "wrong root")
        p.inspect_node(meta, frame, expected, entry, "original", Counter(), root=True)
        for token, event, mode in mutations:
            # Every altered tree must remain structurally parseable. Only the
            # input-specific verifier is allowed to reject it at this stage.
            malformed, = list(p.parse_events(mutation(raw, token, event, mode)))
            try:
                p.inspect_node(meta, malformed, expected, entry, "mutation", Counter(), root=True)
            except ValueError as err:
                print("REJECT", name, token, mode, err)
                counts[mode] += 1
            else:
                raise AssertionError(f"accepted {token}/{event}/{mode}")
    # Valid events from an earlier overflow input cannot replace an ordinary
    # four-iteration comparison at a different input of the same method.
    name = "MathD28NegRWord0"
    entry = "Entry::" + name
    samples = list(p.parse_events(r for r in groups["scale"]["managed"] if r[0] == entry))
    expected = p.route("scale", name, p.operands("scale", name, 0, plans), Counter())
    p.inspect_node(meta, samples[0], expected, entry, "original", Counter(), root=True)
    try:
        p.inspect_node(meta, samples[3], expected, entry, "same method wrong input", Counter(), root=True)
    except ValueError as err:
        print("REJECT", name, "input substitution", err)
        counts["input substitution"] += 1
    else:
        raise AssertionError("short comparison accepted in place of complete alignment")
    print("PASS", sum(counts.values()), "rejected structurally valid mutations", dict(counts))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--root", type=Path, default=p.DEFAULT_ROOT)
    parser.add_argument("--runtime", type=Path, required=True)
    parser.add_argument("--hosts", type=Path)
    run(parser.parse_args())

