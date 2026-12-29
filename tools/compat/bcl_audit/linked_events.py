"""Validate typed call nesting in the mixed managed.tsv stream before joining metadata."""
from collections import Counter
from dataclasses import dataclass
import re

from paths import require


@dataclass(frozen=True)
class LinkedEvent:
    row: tuple[str, ...]  # Original eight columns, shared by all event kinds.
    event: str


@dataclass(frozen=True)
class LinkedFrame:
    row: tuple[str, ...]
    outcome: str
    children: tuple["LinkedFrame | LinkedEvent", ...]

    def events(self):
        """Replay all events in their original order, including this frame's pair."""
        pending = [self]
        while pending:
            item = pending.pop()
            if isinstance(item, LinkedFrame):
                yield LinkedEvent(item.row, "enter")
                pending.append(LinkedEvent(item.row, item.outcome))
                pending.extend(reversed(item.children))
            else:
                yield item


PROPAGATING = ("throw", "callback-unwind", "iterator-unwind")
DIGEST = re.compile("[0-9a-f]{64}")
METHOD = re.compile("06[0-9A-F]{6}")
CALL = re.compile("(?:06|0A|2B)[0-9A-F]{6}")
SITE = re.compile("IL_(?:[0-9A-F]{4}|[1-9A-F][0-9A-F]{4,7})")
NAME = re.compile(r"[^:\x00-\x1f\x7f]+::[^:\x00-\x1f\x7f]+")


def _validate(row, event, names, virtual_calls, activations, constrained_calls):
    entry, source, caller, site, operand, target, token, name = row
    require(DIGEST.fullmatch(source) and DIGEST.fullmatch(target), "invalid image digest")
    require(NAME.fullmatch(entry) and NAME.fullmatch(name), "invalid managed name")
    require(SITE.fullmatch(site), "invalid managed site")
    for method in (caller, token):
        require(METHOD.fullmatch(method) and method != "06000000", "invalid MethodDef")
    require(names.setdefault((target, token), name) == name, "inconsistent MethodDef name")
    if event in ("throw", "rethrow", "suspend", "resume"):
        require(operand == "00000000" and (target, token) == (source, caller), "wrong throw site")
    elif operand.startswith("04"):
        # ldsfld can trigger the declaring type's initializer implicitly.
        # Preserve the actual FieldDef. It is never a callable service.
        require(re.fullmatch("04[0-9A-F]{6}", operand) and operand != "04000000" and
                event in ("enter", "return", "unwind") and source == target and
                name.endswith("::.cctor"), "invalid field initialization")
    else:
        require(CALL.fullmatch(operand) and operand[2:] != "000000", "invalid call operand")
        # A callvirt using a local interface MethodDef first records a service
        # in that same image. Its paired callback runs the user's implementation.
        if operand.startswith("06") and event not in ("callback", "callback-return", "callback-unwind"):
            if source != target and row[1:] in constrained_calls:
                require(event in ("enter", "return", "unwind") and not name.endswith(("::.ctor", "::.cctor")),
                        "invalid constrained dispatch")
                return
            # Some runtimes enter a same-image override directly. A different
            # MethodDef requires an independently checked slot binding or an
            # exact QCall activation. Neither authorizes service or legacy rows.
            require(source == target and (operand == token or
                    (event in ("enter", "return", "unwind") and
                     (row[1:] in virtual_calls or
                      (row[1:] in activations and name.endswith("::.ctor"))))),
                    "invalid local MethodDef call")


def _implicit_fault(row, children, allowed):
    return (len(children) == 1 and isinstance(children[0], LinkedFrame)
            and children[0].outcome == "return" and children[0].row[7].endswith("::.ctor")
            and (row, children[0].row) in allowed)


def parse_events(rows, *, imported_cursors=(), virtual_calls=(), implicit_faults=(), activations=(),
                 constrained_calls=(), deferred_calls=()):
    """Yield each historical eight-column tuple or complete typed root in stream order.

    Exhaust the iterator before publishing evidence. Structural checks cannot establish
    that an instruction exists in the pinned image or that a given catch ran.
    For imported iterators supply independently verified pairs of application
    method, framework method, service slot and concrete implementation. Each
    includes its defining image digest. The default admits no foreign cursor.
    An optional virtual binding is the exact seven non-entry columns of a
    PE-verified local callvirt. An implicit fault requires two complete rows
    for a verified straight-line newobj/throw helper and its sole constructor.
    An activation binds a PE-verified CreateInstanceForAnotherGenericParameter
    QCall to its closed class constructor using all seven non-entry columns.
    The service must also be observed immediately before that constructor.
    A constrained call can dispatch a MethodDef to the wrapper's requesting
    image. Its seven non-entry columns must match the independently checked
    prefix, declaration, closed type and application override.
    A deferred call pairs an exact ldftn or verified interface-dispatch row
    with the queue service row inside its successful creator. Both bindings
    omit only the entry column. When the deferred row's operand differs from
    its target MethodDef token, the row must also appear in virtual_calls.
    Each scheduling event permits at most one later callback in the same
    entry. Cancellation can leave an event without a matching invocation.
    No option synthesizes or rewrites any event.
    """
    imported_cursors = frozenset(imported_cursors)
    virtual_calls = frozenset(virtual_calls)
    implicit_faults = frozenset(implicit_faults)
    activations = frozenset(activations)
    constrained_calls = frozenset(constrained_calls)
    deferred_calls = frozenset(deferred_calls)
    creators = {binding[:2] for binding, _ in deferred_calls}
    deferred = {binding for binding, _ in deferred_calls}
    queued = Counter()
    imported_sites = {binding[:2] for binding in imported_cursors}
    stack = []
    suspended = []
    next_listener = None
    names = {}
    for number, fields in enumerate(rows, 1):
        try:
            # Only an immediately preceding, successful delegate listener
            # permits another callback without a new service instruction.
            continuation, next_listener = next_listener, None
            require(len(fields) in (8, 9), "malformed managed evidence")
            row = tuple(fields[:8])
            event = fields[8] if len(fields) == 9 else None
            _validate(row, event, names, virtual_calls, activations, constrained_calls)
            # A first-chance handler or a filter runs before unwinding the
            # throwing frame. Its calls form independent, fully checked roots.
            linked_filter = False
            if suspended:
                site, paused, reason, _ = suspended[-1]
                require(row[0] == site[0], "wrong reentrant entry")
                if not stack and reason == "iterator" and event in (None, "enter"):
                    # The managed predicate belongs to the originating application.
                    require(row[1] == paused[0][0][1], "wrong iterator reentry source")
                elif not stack and reason == "callback" and event in (None, "enter"):
                    root, _ = paused[0]
                    if site[5] != root[1]:
                        # The current cursor may construct its successor in the
                        # same module. A first-pass filter can also read the
                        # foreign object while its throwing call is suspended.
                        direct = row[1:3] == site[5:7]
                        outer = (row[1:3] == root[1:3] and row[5] == site[5] and
                                 row[7].split("::")[0] == site[7].split("::")[0])
                        require(direct or outer, "wrong imported callback source")
                        linked_filter = direct
                    else:
                        require(row[1] == site[5], "wrong callback source")
                elif not stack and event == "enter":
                    # A foreign filter executes in a specific suspended frame.
                    # An image alone is insufficient, especially for local calls.
                    root, _ = paused[0]
                    linked_filter = any(row[1:3] == frame[5:7] for frame, _ in paused)
                    require(row[1] == root[1] or linked_filter, "wrong reentrant source")
            if event == "suspend":
                require(stack, "suspension outside a typed call")
                parent, children = stack[-1]
                require(row[:3] == (parent[0], parent[5], parent[6]) and children,
                        "wrong suspended frame")
                previous = children[-1]
                # select() searches before any unwind. A parent at a call
                # site cannot start another search just because a child exited.
                require(isinstance(previous, LinkedEvent) and previous.event in ("throw", "rethrow")
                        and previous.row == row,
                        "suspension without fault")
                suspended.append((row, stack, "fault", None))
                stack = []
                continue
            if event == "resume":
                require(not stack and suspended and row == suspended[-1][0]
                        and suspended[-1][2] == "fault", "mismatched resumption")
                _, stack, _, _ = suspended.pop()
                continue
            # A deferred query can call zero or more predicates during one
            # MoveNext. They are not implementations of the interface slot.
            # Suspend exactly that service and validate any nested roots.
            if event == "iterator":
                require(stack and stack[-1][1], "iterator outside a service")
                parent, children = stack[-1]
                previous = children[-1]
                root = stack[0][0]
                require(isinstance(previous, LinkedEvent) and previous.event == "service" and
                        previous.row == row and row[7] == "System.Collections.IEnumerator::MoveNext" and
                        (row[1], row[4]) == (row[5], row[6]) and
                        parent[7] in ("System.Collections.Generic.List`1::AddRange",
                                      "System.Collections.Generic.List`1::InsertRange") and
                        (root[1:3], root[5:7]) not in imported_sites, "wrong iterator service")
                children.append(LinkedEvent(row, event))
                suspended.append((row, stack, event, None))
                stack = []
                continue
            if event in ("iterator-return", "iterator-unwind"):
                require(not stack and suspended and row == suspended[-1][0]
                        and suspended[-1][2] == "iterator", "mismatched iterator exit")
                _, stack, _, _ = suspended.pop()
                stack[-1][1].append(LinkedEvent(row, event))
                continue
            # A framework service can call an implementation on a user object.
            # Its typed calls are complete roots, just as in exception filters.
            # Bind the callback to the exact service instruction and image.
            if event == "callback":
                require(stack and stack[-1][1], "callback outside a service")
                previous = continuation or stack[-1][1][-1]
                require(isinstance(previous, LinkedEvent) and previous.event == "service"
                        and previous.row[:5] == row[:5], "wrong callback service")
                if row[4].startswith("06"):
                    method = row[7].split("::")[1]
                    explicit = previous.row[7] == "System.IDisposable::Dispose" and method == "System.IDisposable.Dispose"
                    require(previous.row[1] == previous.row[5] and previous.row[4] == previous.row[6] and
                            (explicit or previous.row[7].split("::")[1] == method), "wrong local callback slot")
                root = stack[0][0]
                if row[5] != root[1] or (root[1:3], root[5:7]) in imported_sites:
                    binding = (root[1:3], root[5:7], previous.row[5:8], row[5:8])
                    require(binding in imported_cursors, "unregistered imported cursor")
                require(row[5] != previous.row[5], "wrong callback image")
                stack[-1][1].append(LinkedEvent(row, event))
                suspended.append((row, stack, "callback", previous))
                stack = []
                continue
            if event in ("callback-return", "callback-unwind"):
                require(not stack and suspended and row == suspended[-1][0]
                        and suspended[-1][2] == "callback", "mismatched callback exit")
                _, stack, _, service = suspended.pop()
                if event == "callback-return" and service.row[7] in (
                        "System.Func`2::Invoke", "System.Predicate`1::Invoke", "System.Comparison`1::Invoke"):
                    next_listener = service
                stack[-1][1].append(LinkedEvent(row, event))
                continue
            if event is None:
                require(not stack, "legacy return inside typed frame")
                yield row
                continue
            if event in ("return", "unwind"):
                require(stack and stack[-1][0] == row, "unmatched typed exit")
                _, children = stack.pop()
                if event == "unwind" and not _implicit_fault(row, children, implicit_faults):
                    # A throw in a child that returned normally never left that child.
                    # A caller may catch, run more calls and only then rethrow.
                    require(any(child.outcome == "unwind" if isinstance(child, LinkedFrame)
                                else child.event in PROPAGATING for child in children),
                            "unwind without a propagating throw")
                frame = LinkedFrame(row, event, tuple(children))
                if event == "return" and row[5:7] in creators:
                    for child in frame.events():
                        if child.event != "service":
                            continue
                        for binding, service in deferred_calls:
                            if (row[5:7] == binding[:2] and child.row[1:] == service and
                                    child.row[1] == child.row[5] == row[5]):
                                queued[row[0], binding] += 1
                if stack:
                    stack[-1][1].append(frame)
                else:
                    yield frame
                continue
            require(event in ("enter", "service", "throw", "rethrow"), "unknown typed event")
            if row[1:] in deferred:
                key = row[0], row[1:]
                pumped = (
                    bool(stack) and not suspended and bool(stack[-1][1]) and
                    any(isinstance(c, LinkedEvent) and c.event == "service" and
                        c.row[1] == c.row[5] == row[1] and
                        c.row[7] == "System.Threading.Tasks.Task::InternalWaitCore"
                        for c in stack[-1][1])
                )
                require(event == "enter" and (not stack or pumped) and not suspended and queued[key] > 0 and
                        row[1] == row[5] and row[4].startswith("06") and
                        (row[4] == row[6] or row[1:] in virtual_calls),
                        "invalid deferred callback")
                queued[key] -= 1
            elif stack:
                parent = stack[-1][0]
                require(row[:3] == (parent[0], parent[5], parent[6]), "wrong typed caller")
            else:
                require(event == "enter" and (linked_filter or row[4].startswith(("0A", "2B"))),
                        "invalid typed root")
            if event == "enter":
                if row[1:] in constrained_calls:
                    require(stack and stack[-1][0][1] == row[5] and row[1] != row[5] and
                            row[4].startswith("06"), "wrong constrained dispatch image")
                if row[1:] in activations:
                    require(stack and stack[-1][1], "activation outside a service")
                    previous = stack[-1][1][-1]
                    require(isinstance(previous, LinkedEvent) and previous.event == "service" and
                            previous.row[:6] == row[:6] and previous.row[6] == row[4] and
                            row[1] == row[5] and row[4].startswith("06") and row[7].endswith("::.ctor") and
                            previous.row[7] == "System.RuntimeTypeHandle::CreateInstanceForAnotherGenericParameter",
                            "wrong generic activation service")
                stack.append((row, []))
            else:
                if event == "rethrow":
                    require(any(child.outcome == "unwind" if isinstance(child, LinkedFrame)
                                else child.event in PROPAGATING for child in stack[-1][1]),
                            "rethrow without prior fault")
                stack[-1][1].append(LinkedEvent(row, event))
        except ValueError as error:
            raise ValueError(f"managed.tsv row {number}: {error}") from error
    require(not stack and not suspended, "truncated typed frame")
