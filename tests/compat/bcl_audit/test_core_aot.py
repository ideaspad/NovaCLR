"""Replay TEST-054 frame evidence from an existing CoreLib AOT capture, then mutate one field at a time."""
import argparse
from core_aot import checked_rows
from pathlib import Path


def archived_plan(capture):
    # Keep the two images separate, including when a MethodDef number is shared.
    compiled = {}
    for package in ("original", "wrapper"):
        command = (capture / (package + ".cmd.txt")).read_text(encoding="utf-8")
        _, separator, entries = command.rpartition(" native ")
        tokens = entries.split()
        if not separator or not tokens or len(set(tokens)) != len(tokens):
            raise ValueError("bad compiler entry list")
        compiled[package] = set(tokens)

    methods, expected = {}, {}
    for line in (capture / "reference.stdout").read_text().splitlines():
        group, token, operand, target, arity, x, y, value = line.split()
        method = token, operand, target, int(arity)
        if method != methods.setdefault(group, method):
            raise ValueError("oracle changed within group")
        # The oracle uses MethodDef hex for CoreLib groups and names for wrappers.
        package = "original" if group == token else "wrapper"
        if token in compiled[package]:
            modes = ["compiled", "interpreted"]
            if package == "original" and int(target, 16):
                if target not in compiled[package]:
                    raise ValueError("missing compiled child")
                modes.extend(("root_interpreted", "child_interpreted"))
        elif package == "wrapper" and target in compiled["original"]:
            modes = ["linked"]
        else:
            raise ValueError("unexpected oracle method")
        for mode in modes:
            key = group, x, y, mode
            if key in expected:
                raise ValueError("duplicate oracle input")
            expected[key] = value
    return methods, expected


def reconcile(rows, expected):
    pending, steps = expected.copy(), {}
    for row in rows:
        args = row["group"], row["x"], row["y"]
        key = (*args, row["mode"])
        if pending.pop(key, None) != row["observed"]:
            raise ValueError(f"unexpected execution or result {key}")
        if steps.setdefault(args, row["steps"]) != row["steps"]:
            raise ValueError(f"divergent step count {key}")
    if pending:
        raise ValueError("missing execution")


def reject_mismatches(rows, expected):
    index = next(i for i, row in enumerate(rows) if row["mode"] == "interpreted")
    sample = rows[index]
    inputs = {row["x"] for row in rows}
    unused = next(str(x) for x in range(len(inputs) + 1) if str(x) not in inputs)
    for label, changed in [
        ("duplicate receipt", rows[index - 1]),
        ("unknown mode", dict(sample, mode="unknown")),
        ("wrong result", dict(sample, observed=str(int(sample["observed"]) ^ 1))),
        ("wrong input", dict(sample, x=unused)),
        ("divergent steps", dict(sample, steps=str(int(sample["steps"]) + 1))),
    ]:
        mutated = rows.copy()
        mutated[index] = changed
        try:
            reconcile(mutated, expected)
        except ValueError:
            print("PASS rejected", label)
        else:
            raise ValueError("mutation accepted " + label)


def verify(capture, receipt_controls=False):
    methods, expected_values = archived_plan(capture)
    count = 0
    runs = {}
    for label, expected in (("original", 342), ("wrapper", 15)):
        data = (capture / ("run-" + label + ".stdout")).read_bytes()
        rows = list(checked_rows(label, data, methods))
        if len(rows) != expected:
            raise ValueError("incomplete run")
        runs[label] = rows
        count += len(rows)
    receipts = runs["original"] + runs["wrapper"]
    reconcile(receipts, expected_values)
    if receipt_controls:
        reject_mismatches(receipts, expected_values)
        return
    print("PASS parsed", count, "archived receipts")

    def reject(package, data, description):
        try:
            list(checked_rows(package, data, methods))
        except ValueError:
            print("PASS rejected", description)
            return
        raise ValueError("mutation accepted " + description)

    for label, group, mode, field, wrong in [
        ("original", "0600068C", "compiled", "aot_hits", "0"),
        ("original", "0600068C", "interpreted", "aot_hits", "1"),
        ("original", "0600068C", "interpreted", "root_aot", "0600068C"),
        ("original", "060016AB", "root_interpreted", "child_aot", "060016AB"),
        ("original", "060016AB", "child_interpreted", "root_aot", "0600068C"),
        ("original", "060016AB", "compiled", "root", "0600068C"),
        ("original", "060016AB", "compiled", "frames", "1"),
        ("original", "060016AB", "compiled", "site", "IL_0002"),
        ("original", "060016AB", "compiled", "operand", "06000667"),
        ("original", "060016AB", "compiled", "managed_target", "06000667"),
        ("original", "060016AB", "compiled", "steps", "0"),
        ("wrapper", "IntPopCount", "compiled", "intrinsic_id", "0"),
        ("wrapper", "IntPopCount", "interpreted", "managed_target", "06001683"),
        ("wrapper", "MathSign", "linked", "child_aot", "0600068C"),
        ("wrapper", "MathSign", "linked", "intrinsic_id", "9"),
    ]:
        row = next(r.copy() for r in runs[label] if r["group"] == group and r["mode"] == mode)
        if row[field] == wrong:
            raise ValueError("no change")
        row[field] = wrong
        data = ("\t".join(row) + "\n" + "\t".join(row.values()) + "\n").encode()
        reject(label, data, f"{group} {mode} {field}")
    original = (capture / "run-original.stdout").read_bytes()
    reject("wrapper", original, "wrong package")
    reject("original", original.replace(b"steps", b"frames", 1), "duplicate column")
    reject("original", original.replace(b"2147483591", b"2147483591\t2", 1), "trailing field")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--receipt-controls", action="store_true",
                        help="Run the five whole-run controls separately from the frame mutations.")
    args = parser.parse_args()
    verify(args.capture, args.receipt_controls)

