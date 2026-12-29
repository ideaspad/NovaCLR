"""Validate nested CoreLib string calls in the foreign exception fixtures."""
from collections import Counter
import sys

from decimal_cases import CORE, digest
from migration import ROOT, require
from span_order_cases import SERVICES

sys.path.insert(0, str(ROOT / "tools/compat/bcl_audit"))
from joint_pe import Image
sys.path.pop(0)


CONTAINS = "06000A5C"
EQUAL = "06000989"
UNEQUAL = "0600098A"
METHODS = {CONTAINS: "System.String::Contains", EQUAL: "System.String::op_Equality",
           UNEQUAL: "System.String::op_Inequality"}


def checked_events(out, application, core, counts, *, retain=False):
    """Keep every exception row in order. Validate each string subtree before separating it."""
    app = Image(application, digest(application))
    framework = Image(core, CORE)
    try:
        rows = (out / "managed.tsv").read_text(encoding="utf-8").splitlines()
        remaining, stack, calls = [], [], []
        hits = Counter()
        children = Counter()
        for line in rows:
            row = tuple(line.split("\t"))
            entry, source, caller, il, member, image, target, name, event = row
            if image != CORE:
                require(not stack and source != CORE, "unexpected cross-image call inside string IL")
                remaining.append(row)
                continue
            if event == "return":
                require(stack and stack.pop() == row[:-1], row)
                if not stack:
                    if retain:
                        remaining.append(row)
                    if target == CONTAINS:
                        require(children["06008131"] == children["06001EAE"] == 1, "missing string search")
                    else:
                        require(children["06000987"] == 1, "missing string equality")
                continue

            method = framework.method(target)
            require(method.full_name == name, row)
            if not stack:
                require(source == app.sha and METHODS.get(target) == name and event == "enter", row)
                code, ref = app.site(caller, il, member)
                require(ref[:2] == (method.name, method.signature.hex()), row)
                require(code[:2] == ("6f" if target == CONTAINS else "28"), row)
                calls.append((app.method(caller).full_name, il, code[:2].upper(), member, entry, caller,
                              name, target))
                hits[entry, target] += 1
                children.clear()
                if retain:
                    remaining.append(row)
            else:
                require((entry, source, caller) == (stack[-1][0], CORE, stack[-1][6]), row)
                _, ref = framework.site(caller, il, member)
                require(method.name == ref[0] or method.name.endswith("." + ref[0]), row)
                if member.startswith("06"):
                    require(member == target, row)
                if event == "service":
                    require(target in SERVICES and name == "System.Runtime." + SERVICES[target], row)
                    continue
                children[target] += 1
            require(event == "enter" and method.ordinary_il() and target not in SERVICES, row)
            stack.append(row[:-1])
        require(not stack and hits == counts, ("unexpected string roots", hits))
        # Check the raw entry stream independently of the nested call tree.
        dispatch = (out / "dispatch.tsv").read_text(encoding="utf-8").splitlines()
        actual = []
        for i, line in enumerate(dispatch):
            name, site, kind, target, entry, caller = line.split("\t")
            if name not in METHODS.values() or kind not in ("20000", "20001"):
                continue
            previous = tuple(dispatch[i - 1].split("\t"))
            require(i > 0 and kind == "20000" and previous[1] == site and previous[4:] == (entry, caller), line)
            actual.append((*previous, name, target))
        require(actual == calls, "managed String dispatch did not match physical sites")
        return remaining
    finally:
        framework.close()
        app.close()
