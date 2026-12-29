"""Negative inputs are derived only from the already verified release image."""

from dataclasses import dataclass
from pathlib import Path
import re
import shutil

from fixture import INPUTS, IMAGES, require, rows, run


@dataclass(frozen=True)
class Rejection:
    label: str
    entry: str
    status: int
    reason: str
    image: str
    replacement: bytes | None
    location: tuple[str, str, int]


def variants(data):
    publish = data.method("Client", "Client::Publish")
    code = data.code["Client", publish]
    offset, operand = data.call("Client", "Client::Publish", "East", "Mixer::Join")
    require(code[offset] == 0x28, "Publish no longer calls the factory directly")
    for label, entry, name in (("wrong-family", "Notify", "Merge"), ("wrong-element", "ObjectLast", "Select")):
        _, other = data.call("Client", "Client::" + entry, "East", "Mixer::" + name)
        replacement = data.change("Client", code, offset + 1, operand.to_bytes(4, "little"),
                                  other.to_bytes(4, "little"))
        yield Rejection(label, "Publish", 3, "operand type mismatch", "Client", replacement,
                        ("Client", "Client::Publish", offset))

    run_code = data.code["East", data.method("East", "Shared.Mixer::Run")]
    merge_code = data.code["East", data.method("East", "Shared.Mixer::Merge")]
    require(run_code[7] == merge_code[7] == 0x74, "Expected checked delegate casts")
    wrong = data.change("East", run_code, 8, run_code[8:12], merge_code[8:12])
    yield Rejection("wrong-cast", "Immediate", 3, "invalid imported delegate cast", "East", wrong,
                    ("East", "Shared.Mixer::Run", 7))

    nested = data.code["East", data.method("East", "Shared.Mixer::Nested")]
    offset, operand = data.call("East", "Shared.Mixer::Nested", "East", "Mixer::Join")
    other = int(data.method("East", "Shared.Mixer::Merge"), 16)
    replacement = data.change("East", nested, offset + 1, operand.to_bytes(4, "little"),
                              other.to_bytes(4, "little"))
    yield Rejection("wrong-forward", "Nested", 3, "invalid forwarded delegate type", "East", replacement,
                    ("East", "Shared.Mixer::Nested", offset))

    # Leave the sole parameter intact, changing only the result generic type
    # from Func<Int32,Int32> to Func<Int32,Object> on the definition.
    sig = data.signatures["East", data.method("East", "Shared.Mixer::Pass")]
    middle = 2 + (len(sig) - 2) // 2
    require(sig[:2] == b"\x00\x01" and sig[2:middle] == sig[middle:] and sig[-2:] == b"\x08\x08",
            "Unexpected identity callback signature")
    replacement = data.change("East", sig, middle - 1, b"\x08", b"\x1c")
    offset, _ = data.call("Client", "Client::Identity", "East", "Mixer::Pass")
    yield Rejection("wrong-result", "Identity", 4, "missing imported method", "East", replacement,
                    ("Client", "Client::Identity", offset))
    offset, _ = data.call("Client", "Client::Reentrant", "West", "Mixer::Join")
    yield Rejection("missing-library", "Reentrant", 5, "unbound external method", "West", None,
                    ("Client", "Client::Reentrant", offset))


def make_case(data, case):
    folder = data.work / case.label
    folder.mkdir()
    for name in IMAGES:
        file = folder / (name + ".dll")
        if name != case.image:
            shutil.copyfile(data.work / file.name, file)
        elif case.replacement is not None:
            file.write_bytes(case.replacement)
    # Invalid foreign bodies leave Publish/Restore usable. Keep the delegate
    # and its receiver live across all five failed compilations in this context.
    if case.image == "East":
        entries = ("Publish", case.entry, "Restore")
    else:
        entries = (case.entry, "Recovery" if case.replacement is None else "Baseline")
    (folder / "cases.tsv").write_text("".join(data.cases[name] + "\n" for name in entries),
                                      encoding="utf-8")
    return folder, entries


def check_negative(data, folder: Path, entries, case, hosts, parse_events):
    library, method, offset = case.location
    valid = ["Client::" + name for name in entries if name != case.entry]
    total = len(entries) * len(INPUTS)
    diagnostic = (f"  invoke: 0x{data.method(library, method)} IL_{offset:04X}: {case.reason} "
                  f"[{library}.dll!{method.replace('::', '.')}]")
    for mode, exe in hosts.items():
        command = [exe, "--load", "East.dll"]
        if case.replacement is not None:
            command += ["--load", "West.dll"]
        command += ["Client.dll", "cases.tsv", mode + "-trace.tsv"]
        if mode == "audit":
            command += [mode + "-managed.tsv"]
        log = run(folder, mode, *command, status=1)
        failures = re.findall(rf"^Client::{case.entry} input=(-?\d+) expected=(-?\d+) actual=(-?\d+) status=(\d+)$",
                              log, re.MULTILINE)
        require(tuple(int(row[0]) for row in failures) == INPUTS and log.count(diagnostic) == 5 and
                log.count("  invoke: ") == 5 and "sentinel overwritten" not in log and
                [line for line in log.splitlines() if line.startswith("PASS ")] ==
                [f"PASS {name} {len(INPUTS)}" for name in valid] and
                f"methods={len(entries)} rows={total} exceptions=0" in log,
                f"Unexpected rejection {mode}/{case.label}\n{log}")
        for _, expected, actual, status in failures:
            sentinel = 2147483647 if int(expected) == -2147483648 else -2147483648
            require(int(actual) == sentinel and int(status) == case.status,
                    f"Bad rejection status or sentinel {mode}/{case.label}")
        trace = rows(folder / (mode + "-trace.tsv"))
        require(list(dict.fromkeys(row[4] for row in trace)) == ([] if mode == "plain" else valid),
                f"Rejected body executed {mode}/{case.label}")
        if mode == "audit":
            events = rows(folder / (mode + "-managed.tsv"))
            require(list(parse_events(events)) and list(dict.fromkeys(row[0] for row in events)) == valid,
                    f"Rejected managed invocation {case.label}")
