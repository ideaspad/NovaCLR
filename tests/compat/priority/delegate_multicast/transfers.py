"""Compare ordinary call sites, then require complete typed audit events if requested."""
from collections import Counter, defaultdict

from fixture import IMAGES, METHODS, INPUTS, require, rows

# Only the calls crossing an imported frame appear in managed.tsv. The local
# Observe on Publish is checked by its visible side effect and the IL trace.
CALLBACKS = {
    "Baseline": "East.Step West.Step",
    "Identity": "West.Step",
    "Immediate": "East.Step West.Step",
    "Alternate": "East.Step West.Compute East.Compute West.Step",
    "Local": "Client.Observe West.Step Client.Observe West.Step",
    "Instance": "East.Compute West.Step",
    "NullAndDuplicate": "West.Step",
    "Sequence": "East.Step West.Step East.Step East.Step",
    "Nested": "Client.Observe West.Step Client.Observe",
    "Interrupt": "Client.Observe West.Divide Client.Observe West.Step",
    "StopNested": "West.Step East.Divide West.Step",
    "Notify": "East.Append Client.Noted West.Append",
    "ObjectLast": ("East.ReturnThis West.ReturnThis East.ReturnThis West.ReturnThis "
                   "East.Echo East.ReturnThis West.ReturnThis West.Empty"),
    "ClosedFirst": "West.Step East.Bound East.Bound West.Step East.Bound",
    "Reentrant": "Client.Change East.Step Client.Change",
    "Publish": "West.Step",
    "Restore": "Client.Observe West.Step West.Step",
    "MissingAndNull": "East.Compute",
    "Mismatch": "Client.Observe West.Compute",
    "StopAction": "Client.Noted Client.Fall Client.Noted East.Append",
    "Captured": "West.Step Client.<Captured>b__0 West.Step Client.<Captured>b__0",
    "Recovery": "Client.Observe East.Compute",
}
UNWINDS = {
    "Interrupt": "West.Divide East.Run",
    "StopNested": "East.Divide West.Apply West.Nested",
    "MissingAndNull": "East.Run",
    "Mismatch": "East.Different",
    "StopAction": "Client.Fall East.Notify",
}
FAULTS = {
    "Interrupt": ("West", "Shared.Emitter::Divide", 0x5b),
    "StopNested": ("East", "Shared.Emitter::Divide", 0x5b),
    "MissingAndNull": ("East", "Shared.Mixer::Run", 0x6f),
    "Mismatch": ("East", "Shared.Mixer::Different", 0x28),
    "StopAction": ("Client", "Client::Fall", 0x5b),
}


def trace(data, path, mode):
    ordinary = []
    calls = Counter()
    for row in rows(path):
        require(len(row) == 6, f"Malformed trace event {row}")
        name, label, opcode, operand, entry, token = row
        op = int(opcode, 16)
        if op >= 0x10000:
            require(mode == "audit" and op < 0x20000 and ordinary and
                    ordinary[-1][:2] == row[:2] and ordinary[-1][4:] == row[4:],
                    f"Unexpected builtin event {row}")
            continue
        ordinary.append(row)
        if not name.startswith("Shared."):
            continue
        offset = int(label[3:], 16)
        require(op in (0x28, 0x6f, 0x7b, 0x7d), f"Unexpected imported opcode {row}")
        original = bytes([op]) + int(operand, 16).to_bytes(4, "little")
        require(any(data.names.get((image, token)) == name and
                    data.code[image, token][offset:offset + 5] == original for image in ("East", "West")),
                f"Imported event does not name its original IL {row}")
        if op in (0x28, 0x6f):
            calls[entry, name, op] += 1
    require(bool(ordinary) == (mode != "plain"), f"Wrong trace mode {mode}")
    if mode != "plain":
        for entry, method, op, times in (
                ("Alternate", "Join", 0x28, 3), ("Reentrant", "Cut", 0x28, 2),
                ("Sequence", "Clean", 0x28, 1), ("Local", "Twice", 0x6f, 2),
                ("StopNested", "Cut", 0x28, 0), ("StopNested", "Apply", 0x6f, 1),
                ("Nested", "Cut", 0x28, 1), ("Nested", "Apply", 0x6f, 2),
                ("StopAction", "Notify", 0x6f, 2), ("Interrupt", "Run", 0x6f, 2),
                ("Mismatch", "Different", 0x28, 1)):
            require(calls["Client::" + entry, "Shared.Mixer::" + method, op] == times * len(INPUTS),
                    f"Wrong operation count in {entry} for {method}")
    return ordinary


def direct_trace(data, ordinary):
    # Tracing carries the original caller and operand, but no assembly hash.
    # Count a shared site once even when both DLLs have identical method IL.
    result = Counter()
    for name, label, opcode, operand, entry, token in ordinary:
        if int(opcode, 16) not in (0x28, 0x6f, 0x73):
            continue
        for image in IMAGES:
            if data.names.get((image, token)) != name:
                continue
            call = data.calls.get((image, token, label, operand))
            if call and call[1] in ("East", "West"):
                result[entry, name, token, label, operand] += 1
                break
    return result


def audit(data, path, parse_events, ordinary):
    events = rows(path)
    roots = list(parse_events(events))
    require(roots and tuple(CALLBACKS) == METHODS, "Incomplete managed call expectations")
    callbacks = defaultdict(list)
    unwinds = defaultdict(list)
    faults = Counter()
    transfers = Counter()
    direct = Counter()
    targets = {(image, token) for op, image, token, _ in data.calls.values() if op == "ldftn"}
    for row in events:
        require(len(row) == 9, f"Unexpected non-typed transfer {row}")
        entry, source, caller, label, operand, target, token, name, event = row
        src, dst = data.images[source], data.images[target]
        key = entry.removeprefix("Client::")
        require(key in CALLBACKS and data.names[dst, token] == name, f"Wrong callee identity {row}")
        if event in ("throw", "suspend", "resume"):
            code = data.code[src, caller]
            offset = int(label[3:], 16)
            require(offset < len(code) and (src, name, code[offset]) == FAULTS.get(key),
                    f"Wrong fault site {row}")
            if event == "throw":
                faults[key] += 1
            continue
        require(event in ("enter", "return", "unwind"), f"Unexpected audit event {row}")
        call = data.calls.get((src, caller, label, operand))
        require(call is not None, f"Unknown source method, IL site or original operand {row}")
        op, library, definition, member = call
        invoke = library == "System.Private.CoreLib" and op == "callvirt" and member.endswith("::Invoke")
        if invoke:
            require((dst, token) in targets, f"Receiver is not a bound delegate target {row}")
        else:
            require(library in IMAGES and op in ("call", "callvirt", "newobj") and
                    (library, definition) == (dst, token), f"Wrong direct target {row}")
        listener = dst + "." + name.split("::")[-1]
        if event == "enter":
            transfers[key, src, data.names[src, caller], dst, name] += 1
            if invoke:
                callbacks[key].append(listener)
            else:
                direct[entry, data.names[src, caller], caller, label, operand] += 1
        elif event == "unwind":
            unwinds[key].append(listener)
    require(direct == direct_trace(data, ordinary), "Direct transfers differ from the executed call sites")
    for entry in METHODS:
        require(callbacks[entry] == CALLBACKS[entry].split() * len(INPUTS),
                f"Wrong multicast order for {entry} {callbacks[entry]}")
        require(unwinds[entry] == UNWINDS.get(entry, "").split() * len(INPUTS),
                f"Wrong exception propagation for {entry} {unwinds[entry]}")
    require(faults == {entry: len(INPUTS) for entry in FAULTS}, f"Missing or duplicate faults {faults}")
    for entry, src, caller, dst, name, count in (
            ("Nested", "East", "Shared.Mixer::Nested", "East", "Shared.Mixer::Apply", 2),
            ("StopNested", "West", "Shared.Mixer::Nested", "West", "Shared.Mixer::Apply", 1),
            ("StopNested", "West", "Shared.Mixer::Nested", "West", "Shared.Mixer::Cut", 0),
            ("Reentrant", "Client", "Client::Change", "East", "Shared.Mixer::Cut", 2),
            ("Interrupt", "East", "Shared.Mixer::Run", "West", "Shared.Emitter::Step", 0),
            ("StopAction", "East", "Shared.Mixer::Notify", "East", "Shared.Emitter::Append", 0)):
        require(transfers[entry, src, caller, dst, name] == count * len(INPUTS),
                f"Invocation crossed an incorrect frame in {entry} {caller} -> {name}")
    return events, len(roots)
