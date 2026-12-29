"""Verify the compact CoreLib delta, without host executables or raw captures.

Run at the checkout root. A full trace replay is separate (priority_widths.py).
"""
from collections import Counter
from pathlib import Path
import sys

sys.path.insert(0, str(Path.cwd() / "tests/compat/bcl_audit"))
import priority_widths as widths
from report import digest, require, rows
from test_mixed_delta import reject


def review(changes, current, previous):
    targets = {r["tokens"] for r in changes}
    require(len(changes) == len(targets) and targets == widths.TARGETS, "missing or duplicated declaration")
    totals, promoted = Counter(), Counter()
    for row in changes:
        token = row["tokens"]
        require(row["module"] == "System.Private.CoreLib" and row["static"] == "IL"
                and row["scope"] == "public" and row["prior_handler"]
                and int(row["nested_after"]) >= int(row["nested_before"]) >= 0, "invalid change")
        if token == widths.ITEM:
            require(row["task"] == "TASK-031" and row["after"] == row["before"] == "NATIVE+ORIGINAL"
                    and row["prior_handler"] == widths.ITEMS["Char"]
                    and set(row["handler_ids"].split()) == {v for k, v in widths.ITEMS.items()
                                                             if k not in ("Int32", "Char")}
                    and int(row["retained"]) == 2070, "lost mixed receivers")
        else:
            task = "TASK-032" if token in widths.CHAR | {widths.LENGTH} else "TASK-034"
            require(row["task"] == task
                    and row["before"] == "NATIVE" and row["after"] == "ORIGINAL"
                    and not row["handler_ids"] and int(row["retained"]) == 0, "wrong promotion")
            promoted[row["task"]] += 1
        group = next(i for i, group in enumerate((widths.INTEGER, widths.DECIMAL, widths.CHAR,
                                                    {widths.LENGTH}, {widths.ITEM})) if token in group)
        require(int(row["direct"]) > 0, "unobserved declaration")
        totals[group] += int(row["direct"])
    require([totals[i] for i in range(5)] == [120, 70, 553, 283371, 1843], "wrong direct counts")

    expected = {}
    for row in previous:
        task, mixed = row["task"], int(row["overlap"])
        expected[task] = Counter(declared=int(row["declared"]), UNKNOWN=int(row["UNKNOWN"]),
                                 NATIVE=int(row["NATIVE"]) - mixed - promoted[task],
                                 ORIGINAL=int(row["ORIGINAL"]) - mixed + promoted[task],
                                 **{"NATIVE+ORIGINAL": mixed})
    expected["TOTAL"] = sum(expected.values(), Counter())
    require(len(expected) == len(current), "wrong task count")
    for row in current:
        task = row["task"]
        require(task in expected and {k: int(v) for k, v in row.items() if k != "task"} ==
                dict(expected.pop(task)), "mismatched task " + task)


def main(evidence):
    store = evidence / "bcl-widths"
    hashes = {name: sha for sha, name in map(str.split, (store / "outputs.sha256").read_text().splitlines())}
    for name in "changes.csv", "by-task.csv":
        require(digest(store / name) == hashes[name], "wrong " + name)
    changes = list(rows(store / "changes.csv"))
    tasks = list(rows(store / "by-task.csv"))
    before = list(rows(evidence / "bcl-transitions/by-task.csv"))
    review(changes, tasks, before)
    reject(review, changes[:-1], tasks, before)
    reject(review, [dict(r, retained="0") if r["tokens"] == widths.ITEM else r for r in changes], tasks, before)
    reject(review, [dict(changes[0], direct="0"), *changes[1:]], tasks, before)
    reject(review, changes, [dict(tasks[0], ORIGINAL="1"), *tasks[1:]], before)
    print("PASS compact evidence, 44 declarations, 4 rejected mutations")


if __name__ == "__main__":
    main(Path("docs/evidence"))

