"""Verify every original IL site and the order of real suspensions and completions."""
from fixture import require, rows

# Each symbol is observed at a verified call or field access. In particular,
# the delegate receiver and the await registration are both mandatory.
BEGIN = "Compute Compute.wait Read Read.wait"
FIRST = "result Compute Invoke Add Compute.ok"
SECOND = "result Read Read.ok"
TIMELINES = {
    "Begin": BEGIN,
    "Publish": FIRST + " " + SECOND,
    "Cancel": "cancel Compute Compute.fault cancel Read Read.fault",
    "Fail": "fault Compute Compute.fault fault Read Read.fault",
    "Zero": "result Compute Compute.fault " + SECOND,
    "StartChain": "Chain Chain.wait Twice Twice.wait",
    "Advance": "result Chain Chain.wait result Chain Chain.ok Twice Twice.ok",
    "FinishOnly": FIRST,
    "FinishOther": SECOND,
    "CompleteAndBlock": FIRST,
    "Drop": "Twice Twice.wait " * 5,
    "Flowing": "Twice Twice.wait " * 5,
}
BUILDERS = {"AwaitUnsafeOnCompleted": ".wait", "SetResult": ".ok", "SetException": ".fault"}
SOURCES = {"SetResult": "result", "SetException": "fault", "SetCanceled": "cancel"}


def timeline(data, records, mode, cases, skipped=None):
    if mode == "plain":
        require(not records, "Plain host emitted trace records")
        return []
    entered = [case[1] for case in cases if case[1] != skipped]
    expected = [(method, symbol) for method in entered for symbol in TIMELINES.get(method, "").split()]
    visible, actual, order = [], [], []
    for row in records:
        require(len(row) == 6, f"Incorrect trace columns {row}")
        owner, offset, opcode, operand, entry, token = row
        op = int(opcode, 16)
        if op >= 0x10000:
            require(mode == "audit" and op < 0x20000 and visible and visible[-1][:2] == row[:2]
                    and visible[-1][4:] == row[4:], f"Unexpected service annotation {row}")
            continue
        visible.append(row)
        name = entry.removeprefix("Deferred::")
        require(entry == "Deferred::" + name and name in entered and data.names.get(token) == owner,
                f"Unknown caller, entry or method {row}")
        site = data.sites.get((token, offset))
        require(site and site[:2] == (op, operand), f"Unknown IL offset or operand {row}")
        target = site[2]
        action = target.split("::")[-1]
        if not order or order[-1] != name:
            order.append(name)
        if token in data.moves:
            machine = data.moves[token]
            if op == 0x7b and action == "<>1__state":
                actual.append((name, machine))
            elif action in BUILDERS:
                actual.append((name, machine + BUILDERS[action]))
            elif action == "Invoke":
                actual.append((name, action))
        elif owner == "Deferred+Transform::Add" and action == "Collect":
            actual.append((name, "Add"))
        elif name in TIMELINES and target.startswith("System.Threading.Tasks.TaskCompletionSource") \
                and action in SOURCES:
            actual.append((name, SOURCES[action]))
    require(actual == expected, f"State machine, receiver or publication sequence {actual} vs {expected}")
    require(order == entered, f"Missing caller or wrong invocation order {order} vs {entered}")
    return visible


def check_trace(data, path, mode, cases, skipped=None):
    return timeline(data, rows(path), mode, cases, skipped)
