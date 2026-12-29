"""Cross-check saved literal reflection, protected loads and legacy diagnostics."""
import argparse
import json
from pathlib import Path
import shutil
import tempfile

from verify import FIELDS, HERE, IMAGE, INPUTS, digest, inventory, rejection_oracle


def legacy(run, report):
    if (report["assembly_sha256"] != IMAGE or digest(run / "LiteralAccess.dll") != IMAGE
            or report["fields_sha256_lf"] != FIELDS or report["direct_credits_added"] != 0):
        raise ValueError("literal input or coverage claim changed")
    for name in ("oracle.out", "cases.tsv", "raw.tsv", "native.out", "native.err", "plain.out", "plain.err"):
        if report["artifacts"][name] != digest(run / name):
            raise ValueError(f"unexpected artifact hash for {name}")
    rows = (run / "oracle.out").read_text(encoding="ascii").splitlines()
    cases, errors = rejection_oracle(rows)
    if cases != (run / "cases.tsv").read_bytes():
        raise ValueError("unexpected host inputs")
    if report["hosts"]["native"]["sha256"] == report["hosts"]["plain"]["sha256"]:
        raise ValueError("duplicate host")
    for label in ("native", "plain"):
        expected = ["PASS LiteralAccess::Control 5", "NovaCLR priority methods=94 rows=470 exceptions=0"]
        if ((run / (label + ".err")).read_text(encoding="ascii").splitlines() != errors or
                (run / (label + ".out")).read_text(encoding="ascii").splitlines() != expected):
            raise ValueError(f"rejection or control changed for {label}")
    control = "LiteralAccess::Control\tIL_0000\t7E\t0A000032\tLiteralAccess::Control\t0600005E"
    if (run / "raw.tsv").read_text(encoding="ascii").splitlines() != [control] * 5:
        raise ValueError("unexpected field access")
    return rows


def check(run, inline, worklist):
    inventory(worklist / "TASK-024-033.csv")
    report = json.loads((run / "summary.json").read_bytes())
    if "images" in report:
        from accept import summary
        if report != summary(run, report["hosts"]):
            raise ValueError("positive summary differs from raw evidence")
        rows = (run / "reflection/oracle.out").read_text(encoding="ascii").splitlines()
    else:
        rows = legacy(run, report)
    manifest = json.loads((inline / "summary.json").read_bytes())
    for name in ("Inline.dll", "cases.tsv", "fields.tsv"):
        if digest(inline / name) != manifest["files"][name]:
            raise ValueError("inline input changed")
    table = {}
    names = (inline / "fields.tsv").read_text(encoding="utf8").splitlines()
    values = (inline / "cases.tsv").read_text(encoding="ascii").splitlines()
    for index, (name, line) in enumerate(zip(names, values, strict=True)):
        entry, assembly, owner, field = name.split("\t")
        group, method, *observed = line.split("\t")
        key = assembly, owner, field
        if key in table or group != "InlineCases" or method != entry or entry != f"F{index:05d}":
            raise ValueError("ambiguous inline field")
        table[key] = list(map(int, observed))
    fields = (HERE / "fields.tsv").read_text(encoding="utf8").splitlines()
    for index, spec in enumerate(fields):
        _, identity, owner, field, _ = spec.split("\t")
        raw = int(rows[2 * index].split("\t")[3])
        # The inline test probes the low word once, then the signed high word.
        expected = [raw if x == 0 else (raw >> 32) ^ x for x in INPUTS]
        if table[(identity.split(",")[0], owner, field)] != expected:
            raise ValueError(f"reference mismatch for {owner}.{field}")
    print(f"Cross-checked {len(fields)} constants, 230 reflection results and 230 missing-field exceptions.")
    if "images" in report:
        print("Both hosts matched reflection and caught the field-load exceptions.")
    else:
        print("Both hosts rejected the accesses. No direct credits.")


def mutations(source, inline, worklist):
    """A changed artifact must fail even if its recorded checksum is updated."""
    report = json.loads((source / "summary.json").read_bytes())
    if "images" not in report:
        raise ValueError("mutation checks require the positive run")
    with tempfile.TemporaryDirectory(prefix="literal-mutants-") as temp:
        copy = Path(temp)
        for kind in ("reflection", "loads"):
            shutil.copytree(source / kind, copy / kind)
        for kind in ("reflection", "loads"):
            for name in ("raw.tsv", "native.out", "plain.out", "plain.err",
                         "sites.tsv", "cases.tsv", "oracle.out"):
                path = copy / kind / name
                original = path.read_bytes()
                path.write_bytes(b"".join(original.splitlines(keepends=True)[1:])
                                 if original else b"unexpected diagnostic\n")
                changed = json.loads((source / "summary.json").read_bytes())
                changed["images"][kind]["files"][name] = digest(path)
                (copy / "summary.json").write_text(json.dumps(changed), encoding="ascii")
                try:
                    check(copy, inline, worklist)
                except ValueError:
                    pass
                else:
                    raise ValueError(f"accepted altered {kind}/{name}")
                path.write_bytes(original)
    print("Rejected 14 corrupted artifacts with updated checksums.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for parameter in ("run", "inline", "worklist"):
        parser.add_argument("--" + parameter, type=Path, required=True)
    parser.add_argument("--mutations", action="store_true", help="also run negative replay tests")
    args = parser.parse_args()
    check(args.run, args.inline, args.worklist)
    if args.mutations:
        mutations(args.run, args.inline, args.worklist)
