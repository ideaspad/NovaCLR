"""Check original IL identities and suspension, collection, dispatch and publication order."""
from reference import require, rows

BUILDER = {"AwaitUnsafeOnCompleted": "await", "SetException": "fault", "SetResult": "ok"}
SET = {"Publish": "SetResult", "Escape": "SetResult", "Reject": "SetException", "Cancel": "SetCanceled",
       "Finish": "SetResult", "ThrowInFinally": "SetResult", "CleanupFault": "SetException",
       "CleanupCancel": "SetCanceled"}


def expected(entries):
    current = primary = None
    for method in entries:
        sequence = []
        if method in ("Start", "Control"):
            current = "AwaitFinally" if method == "Start" else "SynchronousFinally"
            sequence += [current]
            if method == "Start":
                sequence += ["spill.write"]
            sequence += [current + ".await", "Observe", "Observe.await"]
        elif method in SET:
            sequence += [SET[method]]
            if method in ("Publish", "Escape", "Reject", "Cancel"):
                primary = method
                sequence += [current]
                if primary in ("Publish", "Escape"):
                    sequence += ["Invoke", "Stamp.gc"]
                if current == "AwaitFinally" and primary != "Publish":
                    sequence += ["spill.write"]
                sequence += [current + ".gc"]
                if current == "AwaitFinally":
                    sequence += [current + ".await"]
                    yield from ((method, symbol) for symbol in sequence)
                    continue
                success = primary == "Publish"
            elif current == "AwaitFinally":
                sequence += [current]
                if method in ("Finish", "ThrowInFinally"):
                    sequence += [current + ".gc"]
                if method == "Finish":
                    sequence += ["spill.read"]
                    if primary != "Publish":
                        sequence += ["Capture", "Throw"]
                success = primary == "Publish" and method == "Finish"
            else:
                yield from ((method, symbol) for symbol in sequence)
                continue
            sequence += [current + (".ok" if success else ".fault"),
                         "Observe", "Invoke", "Note.gc", "Observe.gc", "Observe.ok"]
        yield from ((method, symbol) for symbol in sequence)


def check(data, path, mode, cases, skipped=None):
    records = rows(path)
    if mode == "plain":
        require(not records, "Plain host emitted a trace")
        return []
    entries = [row[1] for row in cases if row[1] != skipped]
    visible, order, actual = [], [], []
    for row in records:
        require(len(row) == 6, f"Invalid trace {row}")
        owner, offset, opcode, operand, entry, token = row
        op = int(opcode, 16)
        if op >= 0x10000:
            require(mode == "audit" and op < 0x20000 and visible and visible[-1][:2] == row[:2]
                    and visible[-1][4:] == row[4:], f"Invalid service annotation {row}")
            continue
        visible.append(row)
        name = entry.removeprefix("Resume::")
        require(entry == "Resume::" + name and name in entries and data.names.get(token) == owner,
                f"Wrong entry or MethodDef {row}")
        site = data.sites.get((token, offset))
        require(site and site[:2] == (op, operand), f"Invalid IL offset or operand {row}")
        if not order or name != order[-1]:
            order.append(name)
        target = site[2]
        action = target.split("::")[-1]
        symbol = None
        if token in data.moves:
            machine = data.moves[token]
            if op == 0x7b and action == "<>1__state":
                symbol = machine
            elif operand == data.spills[0][0]:
                require(op in (0x7b, 0x7d), f"Invalid exception spill access {row}")
                symbol = "spill.read" if op == 0x7b else "spill.write"
            elif action in BUILDER and target.startswith("System.Runtime.CompilerServices.Async"):
                symbol = machine + "." + BUILDER[action]
            elif action == "Invoke" and target.startswith("System.Func"):
                symbol = action
            elif target == "System.GC::Collect":
                symbol = machine + ".gc"
            elif target.startswith("System.Runtime.ExceptionServices.ExceptionDispatchInfo::"):
                symbol = action
        elif target == "System.GC::Collect" and owner.startswith("Resume+Marker::"):
            symbol = owner.split("::")[-1] + ".gc"
        elif target.startswith("System.Threading.Tasks.TaskCompletionSource") and action in SET.values():
            symbol = action
        if symbol:
            actual.append((name, symbol))
    wanted = list(expected(entries))
    for i, pair in enumerate(zip(actual, wanted)):
        require(pair[0] == pair[1], f"Suspension, GC or cleanup at {i}: {actual[i:i+5]} vs {wanted[i:i+5]}")
    require(len(wanted) == len(actual), f"Missing or duplicated continuation {len(actual)} vs {len(wanted)}")
    require(order == entries, f"Entry order {order} vs {entries}")
    return visible
