"""Metadata and dispatch evidence specifically for the NY4 -> NY5 Priority comparison."""
from bisect import bisect_right

from priority_joint import CORE_SHA as CORE, check


# (physical caller, callvirt offset, declared slot) -> (implementation, visits)
SITES = {
    ("0600088A", "IL_0001", "06000A9B"): ("06000888", 10),
    ("0600088F", "IL_0006", "06000B0D"): ("060008C0", 10),
    ("0600091E", "IL_0008", "06000A9C"): ("06000889", 5),
    ("06000AA2", "IL_0001", "06000AA3"): ("060008D5", 10),
    ("06000ACC", "IL_0001", "06000ACD"): ("06000880", 24),
    ("06001ADD", "IL_000C", "06000A9B"): ("06000888", 20),
    ("06001ADD", "IL_0014", "06000A9C"): ("06000889", 10),
    ("06001ADD", "IL_001C", "06000AA6"): ("0600088A", 10),
    ("06001ADD", "IL_002E", "06000AA8"): ("0600088F", 10),
    ("060080FA", "IL_001C", "060007C3"): ("060007C5", 30),
    ("0600812F", "IL_000B", "06000B0D"): ("060008C0", 30),
    ("06008170", "IL_000A", "06000B0D"): ("060008C0", 50),
    ("060082BC", "IL_0034", "06000AC7"): ("06000882", 15),
    ("060082BC", "IL_00B8", "060018D5"): ("06001662", 15),
    ("060082BD", "IL_0034", "06000AC7"): ("06000882", 35),
    ("060082BD", "IL_00B2", "060018D5"): ("06001662", 35),
}
NULL = "NullableCases::UnderlyingNull", CORE
FAULT = (*NULL, "06000C99", "IL_0004", "06000C9D", CORE, "06000C9D", "System.ArgumentNullException::Throw")
CTOR = (*NULL, "06000C9D", "IL_0001", "06000C95", CORE, "06000C95", "System.ArgumentNullException::.ctor")


def policy(names):
    return dict(virtual_calls=frozenset((CORE, *key, CORE, token, names[token])
                                       for key, (token, _) in SITES.items()),
                implicit_faults={(FAULT, CTOR)})


def owner(core, method):
    return bisect_right(core.first, int(method[2:], 16))


def verifies_slot(core, slot, token, interfaces, implementations):
    a, b = core.method(slot), core.method(token)
    abstract, concrete = owner(core, slot), owner(core, token)
    check(a.signature == b.signature and a.flags & 0x40 and b.flags & 0x40 and
          not (a.flags | b.flags) & 0x10 and b.ordinary_il(), "mismatched virtual signature")
    if core.row(2, abstract)[0] & 0x20:
        check((concrete, abstract << 2) in interfaces, "missing InterfaceImpl")
        if a.name != b.name:
            check((concrete, int(token[2:], 16) << 1, int(slot[2:], 16) << 1) in implementations,
                  "missing explicit MethodImpl")
            return "MethodImpl"
        check(b.flags & 7 == 6, "inaccessible implicit interface method")
        return "InterfaceImpl"
    check(a.name == b.name and not b.flags & 0x100 and not a.flags & 0x20, "wrong override")
    seen = set()
    while concrete != abstract:
        parent = core.row(2, concrete)[3]
        check(parent and not parent & 3 and concrete not in seen, "wrong override hierarchy")
        seen.add(concrete)
        concrete = parent >> 2
    return "override"


def verified_sites(core):
    check(core.sha == CORE, "wrong virtual call image")
    interfaces = {core.row(9, n + 1) for n in range(core.counts[9])}
    implementations = {core.row(25, n + 1) for n in range(core.counts[25])}
    rows = []
    for (caller, site, slot), (token, count) in sorted(SITES.items()):
        code, _ = core.site(caller, site, slot)
        check(code.startswith("6f"), "wrong callvirt opcode")
        mechanism = verifies_slot(core, slot, token, interfaces, implementations)
        a, b = core.method(slot), core.method(token)
        rows.append((caller, site, code, slot, a.full_name, token, b.full_name, b.signature.hex(), mechanism, count))
    # The original stream has no throw event here. Check the entire short body,
    # including newobj followed immediately by throw, before allowing unwind.
    check(core.method(FAULT[6]).code.hex() == "0273950c00067a" and
          core.method(FAULT[6]).full_name == FAULT[7] and core.method(CTOR[6]).full_name == CTOR[7]
          and core.site(*FAULT[2:5])[0] == "289d0c0006" and core.site(*CTOR[2:5])[0] == "73950c0006",
          "wrong implicit fault evidence")
    return rows
