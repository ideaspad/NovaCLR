"""Show the C++ dispatch sites for the frozen TASK-054 migration candidates."""
import argparse
from collections import defaultdict
import csv
import hashlib
from frozen import snapshot
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[3]


def render(table):
    summary = snapshot(table)
    ledger = table.with_name("ledger.csv")
    for path in (table, ledger):
        if hashlib.sha256(path.read_bytes()).hexdigest() != summary["hashes"][path.name]:
            raise ValueError(f"expected the frozen {path.name}")
    sites = defaultdict(list)
    typed = ROOT / "src/vm/typed"
    for source in [typed / "execute.cpp", *sorted(typed.glob("*_execute.inc"))]:
        for number, line in enumerate(source.read_text(encoding="utf-8").splitlines(), 1):
            for name in re.findall(r"case Builtin::(\w+):", line):
                sites[name].append(f"{source.name}:{number}")
    groups = defaultdict(list)
    with table.open(encoding="utf-8", newline="") as stream:
        for row in csv.DictReader(stream):
            for name in {item.split("/")[0] for item in row["handler_ids"].split()}:
                groups[name].append(row)
    if {name: len(rows) for name, rows in groups.items()} != summary["handlers"]:
        raise ValueError("candidate counts differ")
    others = defaultdict(int)
    with ledger.open(encoding="utf-8", newline="") as stream:
        for row in csv.DictReader(stream):
            if row["candidate"] == "review_boundary":
                for name in {item.split("/")[0] for item in row["handler_ids"].split()}:
                    others[name] += 1
    print("| Builtin | src/vm/typed 中的分支 | 候选声明 | 模块可加载 | 其中无显式调用 | 另需复核 |")
    print("| --- | --- | ---: | ---: | ---: | ---: |")
    for name in sorted(set(groups) | set(others), key=lambda n: (-len(groups[n]), n)):
        ready = [r for r in groups[name] if r["load"] == "LOADED"]
        leaves = sum(r["has_call_site"] == "0" for r in ready)
        lines = ", ".join(sites[name]) or "需另查分派"
        print(f"| {name} | {lines} | {len(groups[name])} | {len(ready)} | {leaves} | {others[name]} |")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("table", type=Path)
    render(parser.parse_args().table)
