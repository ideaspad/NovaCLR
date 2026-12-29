"""Check the Decimal Clamp string observer migration in a removed-phase capture.

python -B test_clamp_observers.py --capture NEW [--previous BEFORE_STRING_LENGTH]
The older capture is optional. Its complete nested trace and all other caller
dispatches must match the reviewed pre-migration evidence even when absent.
"""
import argparse
import hashlib
from pathlib import Path

from decimal_cases import CORE, check_clamp_frames, digest
from math_proof import LinkedFrame, parse_events
from migration import require

# DecimalClient from .NET SDK 10.0.403, win-x64, .NET 10.0.14. The two
# pre-migration traces lock the full Clamp graph including unwind and services.
PREVIOUS = {
    "dispatch": "0cf4195b3384a24c73d487663f1541711fa7c9b16c43b2e05e36b4834dd71caf",
    "managed": "9e62e44d927bd6bea0a56b4e7b36663217f64ee64667967c15698f3851b9b01d",
}


def rows(path):
    return [line.split("\t") for line in path.read_text(encoding="ascii").splitlines()]


def load(folder):
    for file, expected in (
        ("oracle.tsv", "c05819d52eb976255d22e077cd3abd83c79cca326139edac63655329d3ab0353"),
        ("sites.tsv", "da8dd5a207c13b33e9105dc5fda5db628def84c416cf5eec052f4c7177a2287d"),
    ):
        require(digest(folder / file) == expected, file + " drift")
    caller = digest(folder / "caller/bin/Release/net10.0/DecimalClient.dll")
    cases = {name: list(map(int, values)) for _, name, *values in rows(folder / "oracle.tsv")}
    sites = {name: site for name, *site in rows(folder / "sites.tsv")}
    return cases, sites, caller


def verify(events, dispatch, data, linked):
    cases, sites, caller = data
    check_clamp_frames(events, cases, sites, caller, dispatch, linked_length=linked, linked_chars=linked)
    # Step through the raw stream as well as the parsed frames. Every raw row
    # must belong to one of the reviewed roots, even around an exception.
    frames = iter(parse_events(events))
    cursor = 0
    original = []
    lengths = characters = 0
    for name in cases:
        for value in cases[name]:
            frame = next(frames)
            require(isinstance(frame, LinkedFrame), name + " missing typed root")
            body = [[*e.row, e.event] for e in frame.events()]
            require(events[cursor:cursor+len(body)] == body, name + " unaccounted Clamp event")
            original.extend(body)
            cursor += len(body)
            if linked and ("Char" in name or name.endswith("Length")):
                observer = next(frames)
                require(observer.row[5:] == (CORE, "060009E2", "System.String::get_Length")
                        and events[cursor:cursor+2] == [[*observer.row, e] for e in ("enter", "return")],
                        name + " missing length event pair")
                cursor += 2
                lengths += 1
                if "Char" in name and value != -1:
                    indexer = next(frames)
                    body = [[*e.row, e.event] for e in indexer.events()]
                    require(indexer.row[5:] == (CORE, "060009E1", "System.String::get_Chars")
                            and len(body) == 3 and events[cursor:cursor+3] == body,
                            name + " missing character observer")
                    cursor += 3
                    characters += 1
    require(cursor == len(events) and (lengths, characters) == ((110, 76) if linked else (0, 0)),
            "root inventory")

    # Only the already verified observer results may differ. Restore their
    # old binding in a separate list to compare all remaining rows in order.
    previous = []
    replacements = 0
    for row in dispatch:
        if row[0] in ("System.String::get_Length", "System.String::get_Chars"):
            native = "1000D" if row[0] == "System.String::get_Length" else "1000E"
            row = [row[4], row[1], native, "00000000", *row[4:]]
            replacements += 1
        previous.append(row)
    require(replacements == lengths + characters, "length dispatch and frame counts differ")
    for name, stream in (("managed", original), ("dispatch", previous)):
        raw = "".join("\t".join(r) + "\n" for r in stream).encode("ascii")
        require(hashlib.sha256(raw).hexdigest() == PREVIOUS[name], name + " drift in Clamp path")
    return original, previous


def check(capture, previous):
    data = load(capture)
    events = rows(capture / "direct.managed.tsv")
    trace = rows(capture / "direct.dispatch.tsv")
    before = verify(events, trace, data, True)
    if previous:
        old = load(previous)
        require(old == data, "different caller or reference corpus")
        historical = verify(rows(previous / "direct.managed.tsv"),
                            rows(previous / "direct.dispatch.tsv"), old, False)
        require(before == historical, "nested path changed")
    print("PASS 200 Clamp roots, 110 length and 76 character observers, 7376 original events, 2252 dispatches")

    i = next(j for j, row in enumerate(events) if row[6] == "060009E2")
    j = next(j for j, row in enumerate(trace) if row[3] == "060009E2")
    service = next(k for k, row in enumerate(events) if row[-1] == "service")

    def altered(stream, index, field, value):
        row = stream[index].copy()
        row[field] = value
        return stream[:index] + [row] + stream[index+1:]

    changes = [
        ("missing pair", events[:i] + events[i+2:], trace),
        ("extra pair", events[:i+2] + events[i:], trace),
        ("pair before unwind", events[:i-1] + events[i:i+2] + [events[i-1]] + events[i+2:], trace),
        ("missing return", events[:i+1] + events[i+2:], trace),
        ("extra trailing root", events + events[i:i+2], trace),
        ("nested service lost", events[:service] + events[service+1:], trace),
        ("old binding", events, before[1]),
        ("both streams downgraded", *before),
        ("missing dispatch", events, trace[:j] + trace[j+1:]),
        ("wrong site", events, altered(trace, j-1, 1, "IL_0001")),
    ]
    for field, value in enumerate(("Entry::Other", CORE, "06000001", "IL_0001", "0A000001",
                                   data[2], "06000001", "System.String::get_Chars")):
        pair = altered(altered(events, i, field, value), i+1, field, value)
        changes.append((f"observer field {field}", pair, trace))
    k = next(i for i, row in enumerate(events) if row[6] == "060009E1")
    l = next(i for i, row in enumerate(trace) if row[3] == "060009E1")
    changes.extend([
        ("missing character frame", events[:k] + events[k+3:], trace),
        ("wrong character operand", altered(events, k, 4, "0A000013"), trace),
        ("missing character adjustment", events[:k+1] + events[k+2:], trace),
        ("wrong character adjustment", altered(events, k+1, 4, "2B0004B3"), trace),
        ("native character dispatch", events, altered(trace, l, 2, "1000E")),
        ("wrong character dispatch", events, altered(trace, l, 3, "060009E2")),
    ])
    for label, changed, dispatch in changes:
        try:
            verify(changed, dispatch, data, True)
        except ValueError:
            continue
        raise ValueError("accepted mutation " + label)
    print(f"PASS {len(changes)} rejected mutations")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--capture", required=True, type=Path)
    parser.add_argument("--previous", type=Path)
    args = parser.parse_args()
    check(args.capture, args.previous)
