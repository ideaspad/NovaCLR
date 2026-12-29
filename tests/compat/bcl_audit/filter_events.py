"""Validate managed calls issued by array-backed Where and Where.Select iterators."""
from linked_events import LinkedEvent
from migration import require
from sum_int64 import CORE, LINQ
from sum_nullable import SELECT_ROOT, check_call, check_service

WHERE = LINQ, "06000145", "System.Linq.Enumerable::Where"
ANY = LINQ, "0600001E", "System.Linq.Enumerable::Any"


def constructor(item, fused, clone=False):
    if fused:
        site, operand = ("0012", "0A000396") if clone else ("000D", "0A00038A")
    else:
        site, operand = ("000C", "0A000389") if clone else ("0055", "0A000195")
    base, = check_call(item, site, operand, LINQ, "0600038E" if fused else "06000373")
    thread, obj = check_call(base, "0001", "0A00030B" if fused else "0A0001C0", LINQ, "060001DE")
    check_service(thread, "0001", "0A000254", "06000548")
    require(not check_call(obj, "000C", "0A00025E", CORE, "060006ED"), "wrong object constructor")


def producer(frame, name, dll, counts, select=False):
    expected = SELECT_ROOT if select else WHERE
    require(frame.row[:2] == ("SumCases::" + name, dll) and frame.row[4].startswith("2B") and
            frame.row[5:] == expected, "wrong linked producer")
    counts["select" if select else "where"] += 1
    if name.startswith("Null") and (name == "NullSelector") == select:
        require(frame.outcome == "unwind", "accepted null argument")
        site = "0005" if name in ("NullSource", "NullBoth") else "000F"
        helper, = frame.children
        arg, ctor, event = check_call(helper, site, "06000555", LINQ, "06000555", "unwind")
        require(arg.row[5:7] == (LINQ, "0600055E") and arg.outcome == "return", "wrong parameter lookup")
        check_service(ctor, "0006", "0A000657", "06000C95")
        require(isinstance(event, LinkedEvent) and event.event == "throw" and event.row[3] == "IL_000B",
                "expected null argument throw")
        counts["null"] += 1
        return
    require(frame.outcome == "return", "producer unwound")
    empty = name.endswith("Empty")
    flag, item = frame.children
    site = ("0066" if empty else "001E") if select else "0026"
    init = check_call(flag, site, "0600005D", LINQ, "0600005D")
    require(len(init) == int(counts["where"] == 1 and not select), "wrong static initialization")
    for cctor in init:
        lookup, = check_call(cctor, "0000", "0400000B", LINQ, "0600014E")
        check_service(lookup, "0007", "0A000001", "06000C0E")
        counts["switch"] += 1
    if empty:
        site, operand = ("0086", "2B0000B4") if select else ("004D", "2B000035")
        initializers = check_call(item, site, operand, CORE, "060002BC")
        key = "empty_" + (name[:-5] if select and name != "AnyEmpty" else "Int")
        require(len(initializers) == int(not counts[key]), "wrong closed empty array initialization")
        for cctor in initializers:
            require(not check_call(cctor, "0000", "0A00006D", CORE, "060002F9"), "wrong array initializer")
        counts[key] += 1
    elif select:
        ctor, = check_call(item, "0056", "2B0000B3", LINQ, "06000376")
        constructor(ctor, True)
        counts["override"] += 1
    else:
        constructor(item, False)


def acquire(frame, site, operand, fused, clone, counts):
    action, = check_call(frame, site, operand, LINQ, "060001CD")
    if clone:
        ctor, = check_call(action, "0016", "0A000255", LINQ, "0600038F" if fused else "06000374")
        constructor(ctor, fused, True)
        counts["clone"] += 1
    else:
        check_service(action, "000E", "0A000254", "06000548")
    counts["open"] += 1


def listener(items, site, operand, name, dll, role, fault, counts, nested=False):
    invoke, enter, leave = next(items), next(items), next(items)
    check_service(invoke, site, operand, "06001322")
    outcome = "callback-unwind" if fault else "callback-return"
    method = enter.row[7]
    index = {"predicate": 0, "projection": 2 if name.startswith("Any") else 1, "match": 1}[role]
    marker = "::<" + name + ">b__"
    if name == "Deferred":
        expected = method == "SumCases::Positive"
    elif nested:
        expected = marker in method and method.endswith("_2")
    else:
        expected = method.endswith(marker + str(index))
    require(isinstance(enter, LinkedEvent) and enter.event == "callback" and enter.row[5] == dll and expected and
            enter.row[1:5] == invoke.row[1:5] and leave == LinkedEvent(enter.row, outcome), "wrong " + role)
    counts[role] += 1
    if fault:
        counts[role + "_fault"] += 1


def move(frame, site, name, dll, attempts, counts, *, fused=True, fault=None, end=False, nested=False):
    events = check_call(frame, site, "0A000026", LINQ, "06000390" if fused else "06000375",
                        "unwind" if fault else "return")
    items = iter(events)
    for i in range(attempts):
        failure = fault == "predicate" and i == attempts - 1
        listener(items, "0033", "0A00027F", name, dll, "predicate", failure, counts)
    if end:
        offset, operand = ("0055", "0A000310") if fused else ("004A", "0A0001C4")
        require(not check_call(next(items), offset, operand, LINQ, "060001CC"), "missing end cleanup")
        counts["end_dispose"] += 1
    elif fused and fault != "predicate":
        listener(items, "0042", "0A000298", name, dll, "projection", fault == "selector", counts, nested)
    require(next(items, None) is None, "extra work inside MoveNext")
    counts["move"] += 1


def dispose(frame, site, counts):
    require(not check_call(frame, site, "0A000027", LINQ, "060001CC"), "unexpected iterator cleanup")
    counts["finally_dispose"] += 1
