"""Check the original IL sites, suspension and listener order, including failure and recovery."""
from collections import Counter, defaultdict

from fixture import INPUTS, PENDING, POSITIVE, require, rows

# Method names denote MoveNext entries. 'gate' is the synchronous owner
# completing its TaskCompletionSource. Other names denote the actual target
# writing its field or the builder completing the output.
EXPECTED = {
    "Control": "Plain gate Plain SetResult",
    "Suspended": "Run gate Run Invoke Begin Add SetResult",
    "SuspendedValue": "RunValue gate RunValue Invoke Begin Add SetResult",
    "Synchronous": "Immediate Invoke Begin End SetResult",
    "Inside": "Catch gate Catch Invoke Begin Fail Invoke Begin End SetResult",
    "InsideValue": "CatchValue gate CatchValue Invoke Begin Fail Invoke Begin End SetResult",
    "Outside": "Run gate Run Invoke Begin Fail SetException Run Invoke End SetResult",
    "OutsideValue": "RunValue gate RunValue Invoke Begin Fail SetException RunValue Invoke End SetResult",
    "VoidListener": "Notify gate Notify Invoke Append Stop Invoke Append Append SetResult",
    "Canceled": "Run gate Run Invoke Cancel SetException",
    "InputFault": "Run gate Run SetException",
    "NullListener": "RunValue gate RunValue Invoke SetException Run Invoke Begin SetResult",
    "PrivateSpill": "Spilled gate Spilled Invoke Add End SetResult",
    "Interleave": "Run Run gate Run Invoke Begin Fail SetException gate Run Invoke Add SetResult",
    "Ambient": "Carry gate Carry Invoke Add SetResult",
    "Nested": ("Outer RunValue gate RunValue Invoke Begin Fail SetException Outer "
               "Run Invoke Begin End SetResult SetResult"),
    "Closure": "RunValue gate RunValue Invoke Closure SetResult",
    "TwoDelegates": "Pair Invoke Append Invoke Add SetResult",
    "DifferentResult": "ObjectCallback gate ObjectCallback Invoke SetResult",
    "Recovery": "Run Invoke End SetResult",
    "AbandonTask": "Run",
    "AbandonValue": "RunValue",
}


def check_trace(data, path, mode, entries):
    records = rows(path)
    if mode == "plain":
        require(not records, "Plain host emitted an execution trace")
        return []
    require(tuple(EXPECTED) == POSITIVE + PENDING, "Missing listener expectations")
    move_names = {token: name.split("::")[1] for name, token in data.moves.items()}
    require(len(move_names) == 12, f"Wrong number of generated state machines {move_names}")
    timeline = defaultdict(list)
    suspended = Counter()
    visible = []
    for row in records:
        require(len(row) == 6, f"Bad trace columns {row}")
        caller, label, opcode, operand, current, token = row
        op = int(opcode, 16)
        if op >= 0x10000:
            require(mode == "audit" and op < 0x20000 and visible and
                    visible[-1][:2] == row[:2] and visible[-1][4:] == row[4:],
                    f"Unexpected service annotation {row}")
            continue
        visible.append(row)
        entry = current.removeprefix("Listeners::")
        site = data.sites.get((token, label))
        require(current == "Listeners::" + entry and entry in entries and data.names.get(token) == caller and
                site is not None and (site.opcode, site.operand) == (op, operand), f"Unknown original site {row}")
        steps = timeline[entry]
        if token in move_names:
            if op == 0x7b and site.target.endswith("::<>1__state"):
                steps.append(move_names[token])
            if site.target.endswith("::AwaitUnsafeOnCompleted"):
                suspended[entry] += 1
            if site.target.endswith(("::Invoke", "::SetResult", "::SetException")):
                steps.append(site.target.rsplit("::", 1)[1])
        elif op == 0x80 and caller.startswith("Listeners::") and caller != current:
            steps.append(caller.split("::")[1])
        elif op == 0x7d and caller.startswith("Target::") and not caller.endswith("::.ctor"):
            steps.append(caller.split("::")[1])
        elif op == 0x7d and "DisplayClass" in caller:
            steps.append("Closure")
        elif caller == current and site.target.endswith(("::SetResult", "::SetException")):
            steps.append("gate")
    require(tuple(timeline) == entries, f"Wrong execution order {tuple(timeline)}")
    for entry in entries:
        expected = EXPECTED[entry].split()
        require(timeline[entry] == expected * len(INPUTS), f"Unexpected {entry} execution {timeline[entry]}")
        waits = 1 if entry in PENDING else 2 if entry == "Nested" else expected.count("gate")
        require(suspended[entry] == waits * len(INPUTS), f"Incorrect suspension count for {entry}")
    return visible
