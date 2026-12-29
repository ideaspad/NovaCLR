"""Check an MSVC x64 Release map and dumpbin /disasm listing against emitted C++."""

import argparse
import re
from pathlib import Path


def check(condition, message):
    if not condition:
        raise ValueError(message)


def verify(source, link_map, listing):
    symbols = {}
    for name, address in re.findall(r"^\s+0001:\w+\s+(\S+)\s+([0-9a-fA-F]+)\s+f\b",
                                    link_map, re.MULTILINE):
        symbols[name] = int(address, 16)
    addresses = sorted(set(symbols.values()))
    calls = {}
    for address, operand in re.findall(r"^\s*([0-9A-F]{16}):[^\n]*?\bcall\s+([^\n]+)",
                                       listing, re.MULTILINE):
        target = re.search(r"\b([0-9A-F]{16})\b", operand)
        calls[int(address, 16)] = int(target[1], 16) if target else None

    def find(prefix):
        found = [value for name, value in symbols.items() if name.startswith(prefix)]
        check(len(found) == 1, f"missing or ambiguous symbol {prefix}")
        return found[0]

    def within(start):
        end = next(address for address in addresses if address > start)
        return [target for pc, target in calls.items() if start <= pc < end]

    frame = find("?call@Frame@interp@novaclr@@")
    enter = find("?enter@Execution@interp@novaclr@@")
    check(enter in within(frame), "missing Frame::call -> Execution::enter")
    check(None in within(enter), "missing indirect call in Execution::enter")
    entries = re.findall(r"static int32_t entry_(\d+)\(.*?\{(.*?)\n\}", source, re.DOTALL)
    check(entries, "missing emitted entries")
    linked = {token: find(f"?entry_{token}@aot@novaclr@@") for token, _ in entries}
    check(len(set(linked.values())) == len(entries), "folded or duplicate entry")
    for token, body in entries:
        targets = within(linked[token])
        check(not set(targets).intersection(linked.values()), f"{token}: direct business edge")
        sites = re.findall(r"f\.call\((\d+)\)", body)
        check(targets.count(frame) == len(sites), f"{token}: lost Frame::call")
        print(f"MethodDef {int(token):08x}: linked, Frame::call sites {sites}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("source", "link_map", "listing"):
        parser.add_argument(name, type=Path)
    args = parser.parse_args()
    verify(*(file.read_text(encoding="utf-8", errors="replace")
             for file in (args.source, args.link_map, args.listing)))


if __name__ == "__main__":
    main()
