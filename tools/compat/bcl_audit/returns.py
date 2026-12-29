"""Reconcile original returns and typed exceptional exits against pinned MethodDef graphs."""
from collections import Counter, defaultdict

from linked_events import LinkedEvent, LinkedFrame, parse_events, require
from mixed_returns import check_graph as check_mixed_graph, is_mixed_root
from scale_meta import check_graph, is_scale_root
from scale_returns import review_scale
import signed_returns


def reconcile(graph, priority_sha, modules, rows, dispatch):
    """Check a postorder return stream, including frames below the public MemberRef."""
    direct = Counter()
    targets = defaultdict(set)
    nested = set()
    pending = []
    for row in rows:
        require(len(row) == 8, "malformed managed return")
        entry, source, caller, site, operand, target, token, name = row
        require(target in modules and (source in modules or source == priority_sha), "wrong managed image")
        callee = modules[target], token
        require(callee in graph.methods, "missing managed definition")
        method = graph.methods[callee]
        require(name == method[0] + "::" + method[1] and method[4] == "IL", "wrong managed definition")
        require(site.startswith("IL_") and site == f"IL_{int(site[3:], 16):04X}", "invalid managed site")
        # This batch contains linear paths. Each inner return must be followed
        # by the return of the method which issued that exact call.
        if pending:
            require(pending.pop() == (entry, target, token), "orphaned nested return")
        if source == priority_sha:
            require(operand.startswith("0A"), "invalid root MemberRef")
            direct[entry, caller, site, operand, token, name] += 1
            owner = "Priority"
        else:
            owner = modules[source]
            require(source == target and operand == token, "unsupported nested binding")
            nested.add(((owner, caller), int(site[3:], 16), operand, callee))
            pending.append((entry, source, caller))
        targets[callee].add((entry, owner, caller, site))
    require(not pending and direct == dispatch, "incomplete external dispatch evidence")
    # A static edge can only confirm the location of an already observed
    # return. Never infer that an unobserved child ran from reachability.
    parents = {item[0] for item in nested}
    known = {(node, il, raw, (node[0], ref[0])) for node, il, op, raw, instance, *ref in graph.calls
             if node in parents and op == "call" and not instance and len(ref) == 1}
    require(nested <= known, "nested return does not match the IL call site")
    return targets


# The policy below describes the reviewed Windows x64 10.0.14 closure. Expand
# it only after comparing the new Scan.cs output with the actual IL bytes.
_CORE = "System.Private.CoreLib"
_SIGNED = {"SByte", "Int16", "Int32", "Int64", "IntPtr", "Single", "Double"}
_SCALARS = _SIGNED | {"Byte", "UInt16", "UInt32", "UInt64", "UIntPtr"}
# The three straight-line decimal bodies end in a private instance constructor.
# Keep this closure separate from Clamp's generic throw helper and the VM services.
_DECIMAL = f"valuetype [{_CORE}]System.Decimal"
_DECIMAL_ABS = ("System.Decimal", "Abs", f"cc=00 arity=0 required=1 ({_DECIMAL})->{_DECIMAL}")
_DECIMAL_CTOR = ("System.Decimal", ".ctor", f"cc=20 arity=0 required=2 ({_DECIMAL}&,Int32)->Void")
_DECIMAL_CALLS = {
    # Body size, exact call offset, callee. All offsets are from the original PE.
    ("System.Math", "Abs", _DECIMAL_ABS[2]): (7, 1, _DECIMAL_ABS),
    _DECIMAL_ABS: (20, 14, _DECIMAL_CTOR),
    ("System.Decimal", "CopySign", f"cc=00 arity=0 required=2 ({_DECIMAL},{_DECIMAL})->{_DECIMAL}"):
        (33, 27, _DECIMAL_CTOR),
}
_SERVICES = {
    "System.Runtime.Intrinsics.Vector128::get_IsHardwareAccelerated": "cc=00 arity=0 required=0 ()->Boolean",
    "System.Runtime.CompilerServices.Unsafe::BitCast": "cc=10 arity=2 required=1 (!!0)->!!1",
    "System.SR::GetResourceString": "cc=00 arity=0 required=1 (String)->String",
    "System.SR::Format": "cc=00 arity=0 required=3 (String,Object,Object)->String",
    "System.ArgumentException::.ctor": "cc=20 arity=0 required=1 (String)->Void",
    "System.OverflowException::.ctor": "cc=20 arity=0 required=1 (String)->Void",
}
_THROWS = {
    "System.Math::ThrowNegateTwosCompOverflow": ("cc=00 arity=0 required=0 ()->Void", 10),
    "System.Math::ThrowMinMaxException": ("cc=10 arity=1 required=2 (!!0,!!0)->Void", 27),
}


def _scalar_root(method):
    owner, name, sig = method[:3]
    if (owner, name, sig) in _DECIMAL_CALLS or is_scale_root(method) or is_mixed_root(method):
        return True
    count = {"Abs": 1, "CopySign": 2, "Clamp": 3}.get(name)
    tag = sig.split("->")[-1]
    if not count or tag not in (_SCALARS if name == "Clamp" else _SIGNED):
        return False
    if sig != f"cc=00 arity=0 required={count} ({','.join([tag] * count)})->{tag}":
        return False
    if owner == "System.Math":
        return name != "CopySign" or tag == "Double"
    if owner == "System.MathF":
        return tag == "Single" and name != "Clamp"
    return owner == "System." + tag


def _definition(graph, modules, row):
    node = modules.get(row[5]), row[6]
    require(node[0] == _CORE and node in graph.methods, "wrong typed image or MethodDef")
    method = graph.methods[node]
    require(row[7] == method[0] + "::" + method[1] and method[3] == row[6] and method[4] == "IL"
            and method[7] and method[8] == (method[1] != ".ctor"), "wrong typed definition")
    return node, method


def _check_edge(graph, modules, parent, row, service, edge, specs):
    node, method = _definition(graph, modules, row)
    name = row[7]
    require((name in _SERVICES) == service, "wrong service attribution")
    if service:
        require(_SERVICES[name] == method[2], "wrong service signature")
    op, raw, instance, *ref = edge
    require(op == ("newobj" if method[1] == ".ctor" else "call") and raw == row[4]
            and ref == [node[1]], "wrong CoreLib call site or target")
    require((raw.startswith("2B") if instance else raw == node[1])
            and bool(instance) == method[2].startswith("cc=10 "),
            "missing or unexpected MethodSpec")
    if instance:
        # The scanned raw token identifies the closed arguments, not just
        # the MethodDef. Cross-check them against the enclosing signature.
        if name == "System.Runtime.CompilerServices.Unsafe::BitCast":
            src, _, dst = instance.partition(",")
            widths = {"Single": 4, "UInt32": 4, "Int32": 4, "Double": 8, "UInt64": 8, "Int64": 8}
            require(src in widths and widths[src] == widths.get(dst)
                    and parent[2] == f"cc=00 arity=0 required=1 ({src})->{dst}", "wrong bit cast arguments")
        else:
            require(name == "System.Math::ThrowMinMaxException" and instance in _SCALARS
                    and parent[1] == "Clamp" and parent[2].endswith("->" + instance), "wrong helper argument")
        specs[name + "<" + instance + ">"] += 1
    return node


def _check_children(graph, method, frame, calls):
    # Scan.cs retains calls but no branch or throw opcodes. Check the
    # previously reviewed paths of these acyclic, handler-free methods here.
    # math_proof.py independently decodes the pinned PE including throw bytes.
    name = frame.row[7]
    positions = [int(child.row[3][3:], 16) for child in frame.children]
    expected = sorted(calls)
    failed = frame.outcome == "unwind"
    declaration = tuple(method[:3])
    if declaration in _DECIMAL_CALLS:
        size, offset, callee = _DECIMAL_CALLS[declaration]
        require(not failed and method[7] == size and expected == [offset], "incomplete Decimal call graph")
        target = graph.methods.get((_CORE, calls[offset][-1]), ())
        require(tuple(target[:3]) == callee, "wrong Decimal call target")
    elif declaration == _DECIMAL_CTOR:
        require(not failed and method[7] == 20 and not expected, "unexpected Decimal constructor path")
    elif name in _THROWS:
        signature, site = _THROWS[name]
        require(method[2] == signature and method[7] == site + 1 and failed and frame.children
                and isinstance(frame.children[-1], LinkedEvent) and frame.children[-1].event == "throw",
                "wrong exception origin")
        expected.append(site)
    elif name in ("System.Math::CopySign", "System.MathF::CopySign"):
        require(len(expected) >= 2, "missing capability guard or fallback")
        expected = [expected[0], expected[-1]]
    elif name in ("System.Math::Min", "System.Math::Max"):
        require(len(positions) == 1 and positions[0] in calls, "missing floating comparison predicate")
        expected = positions
    elif expected:
        # The reviewed Abs, Clamp and CopySign checks branch to their
        # non-returning helper or continue through the remaining sites.
        first = calls[expected[0]]
        callee = graph.methods.get((_CORE, first[-1]))
        require(len(first) == 4 and callee, "unresolved CoreLib definition")
        if "::".join(callee[:2]) in _THROWS:
            expected = expected[:1] if failed else expected[1:]
    require(positions == expected, "missing or misplaced CoreLib event")


def reconcile_linked(graph, priority_sha, modules, rows, dispatch, unwinds, *, order=None, phase=6):
    """Return direct witnesses, nested typed witnesses and separate outcome counts.

    The direct set keeps both historical witnesses and new typed entries.
    Service calls and throw sites explain the path, never add managed hits.
    """
    require(priority_sha not in modules and list(modules.values()).count(_CORE) == 1,
            "missing or ambiguous CoreLib image")
    legacy, roots = [], []
    actual_order = []
    parents = set()
    for item in parse_events(rows):
        if order is not None:
            row = item.row if isinstance(item, LinkedFrame) else item
            if row[1] == priority_sha:
                outcome = item.outcome if isinstance(item, LinkedFrame) else "return"
                actual_order.append(((row[0], row[2], row[3], row[4], row[6], row[7]), outcome))
        if isinstance(item, LinkedFrame):
            require(not legacy or legacy[-1][1] == priority_sha, "interrupted original return sequence")
            roots.append(item)
            parents.update((modules.get(event.row[5]), event.row[6]) for event in item.events()
                           if event.event == "enter")
        else:
            legacy.append(item)
    require(order is None or actual_order == order, "managed root order differs from dispatch")
    calls = defaultdict(dict)
    for node, offset, *edge in graph.calls:
        if node in parents:
            require(offset not in calls[node], "ambiguous scanned call site")
            calls[node][offset] = edge

    old_dispatch = dispatch.copy()
    forwarded, nested = defaultdict(set), defaultdict(set)
    services, specs, origins = Counter(), Counter(), Counter()
    returned, failed, outcomes = Counter(), Counter(), Counter()
    scale_checked = mixed_checked = False
    if phase == 7:
        signed_returns.check_dispatch(priority_sha, dispatch, unwinds)
    for root in roots:
        entry, source, caller, site, operand, _, token, name = root.row
        node, method = _definition(graph, modules, root.row)
        signed = phase == 7 and token in signed_returns.ROOTS
        require(source == priority_sha and operand.startswith("0A") and (signed or _scalar_root(method)),
                "invalid typed priority root")
        key = entry, caller, site, operand, token, name
        (returned if root.outcome == "return" else failed)[key] += 1
        forwarded[node].add((entry, "Priority", caller, site))
        if signed or is_mixed_root(method):
            require(root.outcome == "return", "unexpected exceptional mixed root")
            if not mixed_checked:
                check_mixed_graph(graph, root.row[5])
                mixed_checked = True
        if is_scale_root(method):
            if not scale_checked:
                check_graph(graph)
                scale_checked = True
            review_scale(root, nested, services, specs, origins, outcomes)
            continue
        pending = [root]
        while pending:
            frame = pending.pop()
            owner, method = _definition(graph, modules, frame.row)
            outcomes[frame.outcome] += 1
            _check_children(graph, method, frame, calls[owner])
            fault = False
            for child in frame.children:
                require(not fault, "continued after exception in a handler-free method")
                row = child.row
                if isinstance(child, LinkedEvent) and child.event == "throw":
                    require(frame.row[7] in _THROWS, "unexpected throw source")
                    origins[row[7] + "@" + row[3]] += 1
                    fault = True
                    continue
                offset = int(row[3][3:], 16)
                require(offset in calls[owner], "missing nested call site")
                service = isinstance(child, LinkedEvent)
                target = _check_edge(graph, modules, method, row, service, calls[owner][offset], specs)
                if service:
                    services[row[7]] += 1
                else:
                    nested[target].add((entry, *owner, row[3]))
                    pending.append(child)
                    fault = child.outcome == "unwind"
            require(fault == (frame.outcome == "unwind"), "wrong propagated outcome")

    require(failed == unwinds and returned <= dispatch, "incomplete typed dispatch evidence")
    old_dispatch.subtract(returned)
    targets = reconcile(graph, priority_sha, modules, legacy, old_dispatch)
    for node in targets:
        require(node[0] != _CORE or (node[1] not in signed_returns.ROOTS and not _scalar_root(graph.methods[node])),
                "missing typed event stream")
    targets.update(forwarded)
    stats = {"legacy_returns": len(legacy), "roots_returned": returned.total(), "roots_unwound": failed.total(),
             "frames_returned": outcomes["return"], "frames_unwound": outcomes["unwind"],
             "services": services.total(), "throws": origins.total(), "method_specs": specs.total(),
             "by_service": dict(services), "by_throw": dict(origins), "by_instance": dict(specs)}
    return targets, nested, stats
