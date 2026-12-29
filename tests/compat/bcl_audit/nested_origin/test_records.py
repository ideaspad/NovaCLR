"""Reject altered copies of a successful verify.py run. See README.txt."""
import argparse
import shutil
from pathlib import Path

from verify import HOSTS, check_graph, check_leaf, frozen, pins, require


def reject(label, files, before, after, verify):
    saved = {file: file.read_bytes() for file in files}
    try:
        for file, data in saved.items():
            require(before in data, "mutation does not apply: " + label)
            file.write_bytes(data.replace(before, after, 1))
        try:
            verify()
        except ValueError as error:
            print("REJECT", label, error)
        else:
            raise ValueError("accepted mutation: " + label)
    finally:
        for file, data in saved.items():
            file.write_bytes(data)


def check(capture, work):
    records = frozen()
    work.mkdir(parents=True)
    for group in ("minmax", "graph"):
        dest = work / group
        dest.mkdir()
        for item in (capture / group).iterdir():
            if item.is_file():
                shutil.copyfile(item, dest / item.name)

    graph = work / "graph"
    leaf = work / "minmax"
    caller = capture / "graph/caller/bin/Release/net10.0/GraphClient.dll"
    library = capture / "graph/library/bin/Release/net10.0/GraphLibrary.dll"
    origin = (capture / "origin.tsv").read_text("ascii").strip().split("\t")
    require(origin == ["06000083", "IL_0379", "06000080", "Leaf127"], "unexpected graph evidence")

    def verify_leaf():
        check_leaf(leaf, pins(records, "mixed/minmax"))

    def verify_graph():
        check_graph(graph, pins(records, "suite/graph_limits"), caller, library, origin)

    verify_leaf()
    verify_graph()
    leaf_logs = [leaf / f"no-leaf.{name}.log" for name in HOSTS]
    graph_logs = [graph / f"{name}.log" for name in HOSTS]
    for label, before, after in [
        ("stale outer caller", b"0x06000001 IL_0002: assembly: missing identity [Bridge.dll!Bridge.D_Double_Max]",
         b"0x06000009 IL_0080: assembly: missing identity [MinMax.dll!Entry.chain_D_Double_Max_0_Lo]"),
        ("wrong module", b"Bridge.dll!", b"Leaf.dll!"),
        ("wrong method", b"Bridge.D_Double_Max", b"Bridge.D_Double_Min"),
        ("wrong token", b"0x06000001 IL_0002", b"0x06000002 IL_0002"),
        ("wrong IL", b"IL_0002", b"IL_0003"),
        ("wrong reason", b"missing identity", b"ambiguous identity"),
        ("wrong status", b"status=5", b"status=7"),
        ("overwritten result", b"actual=-2147483648", b"actual=0"),
    ]:
        reject(label, leaf_logs, before, after, verify_leaf)
    reject("single host", leaf_logs[:1], b"rows=280", b"rows=279", verify_leaf)
    reject("wrong operand", [leaf / "sites.tsv"], b"0A00000C", b"0A00000D", verify_leaf)
    reject("rejected entry ran", [leaf / "no-leaf.dispatch.tsv"], b"", b"extra\n", verify_leaf)
    reject("unrelated rejection", [leaf / "no-bridge.priority_plain.log"], b"status=5", b"status=0", verify_leaf)
    for label, before, after in [
        ("stale limit", b"0x06000083 IL_0379: typed dependency graph limit [GraphLibrary.dll!Boundary.Count129]",
         b"0x06000002 IL_0001: typed dependency graph limit [GraphClient.dll!Entry.Count129]"),
        ("limit shifted", b"IL_0379", b"IL_0378"),
        ("limit owner", b"Boundary.Count129", b"Boundary.Count128"),
        ("unrelated limit", b"Entry.Bytes4097]", b"Entry.Bytes4096]"),
        ("lost recovery", b"PASS Entry::Count128 5", b"PASS Entry::Count128 4"),
    ]:
        reject(label, graph_logs, before, after, verify_graph)
    verify_leaf()
    verify_graph()
    print("PASS 17 rejections and restored captures")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--capture", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    options = parser.parse_args()
    check(options.capture.resolve(), options.work.resolve())
