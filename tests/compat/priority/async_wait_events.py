"""Check complete ValidateEnd slow paths against the pinned .NET 10.0.14 IL."""
from collections import Counter
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/compat/bcl_audit"))
from linked_events import parse_events

CORE = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28"
TA = "System.Runtime.CompilerServices.TaskAwaiter::"
T = "System.Threading.Tasks.Task::"
HOLDER = "System.Threading.Tasks.TaskExceptionHolder::"
COMPILER = "System.Runtime.CompilerServices."
NAMES = {
    0x833D: TA + "ValidateEnd", 0x833E: TA + "HandleNonSuccessAndDebuggerNotification",
    0x833F: TA + "ThrowForNonSuccess",
    0x450F: T + "get_IsWaitNotificationEnabledOrNotRanToCompletion",
    0x452A: T + "get_IsCompleted", 0x452B: T + "IsCompletedMethod",
    0x4569: T + "InternalWait", 0x456A: T + "InternalWaitCore",
    0x450D: T + "NotifyDebuggerOfWaitCompletionIfNecessary", 0x4511: T + "get_IsWaitNotificationEnabled",
    0x452C: T + "get_IsCompletedSuccessfully", 0x4523: T + "get_Status",
    0x4540: T + "GetExceptionDispatchInfos", 0x4541: T + "GetCancellationExceptionDispatchInfo",
    0x46B0: HOLDER + "GetExceptionDispatchInfos", 0x46B1: HOLDER + "GetCancellationExceptionDispatchInfo",
    0x46AE: HOLDER + "MarkAsHandled", 0x05E8: "System.GC::SuppressFinalize",
    0x0C99: "System.ArgumentNullException::ThrowIfNull", 0x811B: COMPILER + "RuntimeHelpers::GetMethodTable",
    0x8146: COMPILER + "MethodTable::get_HasFinalizer", 0x05E7: "System.GC::SuppressFinalizeInternal",
    0xA445: "System.Collections.Generic.List`1::get_Count", 0xA44B: "System.Collections.Generic.List`1::get_Item",
    0x8081: "System.Runtime.ExceptionServices.ExceptionDispatchInfo::Throw",
    0x05A1: "System.Exception::RestoreDispatchState", 0x42DB: "System.Threading.Volatile::Read",
    0x8380: COMPILER + "Unsafe::AsRef", 0x8362: COMPILER + "Unsafe::As", 0x8361: COMPILER + "Unsafe::As",
    0x4653: "System.Threading.Tasks.TaskCanceledException::.ctor",
}


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def wait_path(entry, kind):
    """Include every edge between ValueTask<T>.Result entering and leaving ValidateEnd."""
    def call(caller, offset, target, *children, end="return", operand=None):
        method = f"0600{target:04X}"
        row = [entry, CORE, f"0600{caller:04X}", f"IL_{offset:04X}", operand or method,
               CORE, method, NAMES[target]]
        if end in ("service", "throw"):
            return [row + [end]]
        return [row + ["enter"], *(item for child in children for item in child), row + [end]]

    def service(caller, offset, target, operand=None):
        return call(caller, offset, target, end="service", operand=operand)

    def dispatch(offset):
        return call(0x833F, offset, 0x8081, service(0x8081, 12, 0x05A1),
                    call(0x8081, 0x17, 0x8081, end="throw", operand="00000000"), end="unwind")

    def failure():
        if kind in ("fault", "observed"):
            suppress = call(0x46AE, 14, 0x05E8, call(0x05E8, 6, 0x0C99), service(0x05E8, 12, 0x811B),
                            call(0x05E8, 17, 0x8146), service(0x05E8, 25, 0x05E7))
            mark = call(0x46B0, 10, 0x46AE, suppress if kind == "fault" else [])
            infos = call(0x833F, 0x28, 0x4540, call(0x4540, 13, 0x46B0, mark))
            return [infos, call(0x833F, 0x2F, 0xA445, operand="0A000227"),
                    call(0x833F, 0x39, 0xA44B, operand="0A000228"), dispatch(0x3E)]
        require(kind in ("canceled", "cause"), "unknown task completion")
        read = call(0x4541, 6, 0x42DB, service(0x42DB, 1, 0x8380, "2B000715"),
                    service(0x42DB, 6, 0x8362, "2B000AB6"), service(0x42DB, 18, 0x8361, "2B000096"),
                    operand="2B000ADC")
        if kind == "cause":
            return [call(0x833F, 17, 0x4541, read, call(0x4541, 30, 0x46B1)), dispatch(0x1B)]
        return [call(0x833F, 17, 0x4541, read), service(0x833F, 0x21, 0x4653),
                call(0x833F, 0x26, 0x833F, end="throw", operand="00000000")]

    completed = call(0x833E, 1, 0x452A, call(0x452A, 8, 0x452B))
    if kind == "pending":
        slow = [call(0x833E, 0x13, 0x4569, service(0x4569, 3, 0x456A), end="unwind")]
    else:
        slow = [call(0x833E, 0x1A, 0x450D, call(0x450D, 1, 0x4511)), call(0x833E, 0x21, 0x452C),
                call(0x833E, 0x2E, 0x833F, call(0x833F, 1, 0x4523), *failure(), end="unwind")]
    return call(0x47A3, 0x1D, 0x833D, call(0x833D, 1, 0x450F),
                call(0x833D, 10, 0x833E, completed, *slow, end="unwind"), end="unwind")


def verify_waits(events, expected, virtual_calls=()):
    """Return the row indices validated here, inside the existing readers' ValidateEnd frame."""
    pending = all(kind == "pending" for sequence in expected.values() for kind in sequence)
    if not pending:
        # A status-5 unpumpable wait has no managed throw. For normal executions
        # independently require the standard parser to accept every original row.
        list(parse_events(events, virtual_calls=virtual_calls))
    found = Counter()
    checked = set()
    for index, row in enumerate(events):
        if row[6] != "0600833E" or row[8] != "enter":
            continue
        entry = row[0]
        require(entry in expected and found[entry] < len(expected[entry]), f"unexpected slow path {entry}")
        kind = expected[entry][found[entry]]
        path = wait_path(entry, kind)
        start = index - 3
        require(start >= 0 and events[start:start + len(path)] == path,
                f"incorrect {kind} path at {entry}, row {index+1}")
        # The outer reader still checks the ValidateEnd enter/exit and its
        # notification predicate, including the original call operand.
        checked.update(range(index, start + len(path) - 1))
        found[entry] += 1
    require(found == {entry: len(sequence) for entry, sequence in expected.items()},
            f"missing slow path, observed {found}")
    return checked
