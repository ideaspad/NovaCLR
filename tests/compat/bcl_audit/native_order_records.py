"""Closed Int32 binary defaults and their exact, private comparison implementations."""
from collections import defaultdict
from dataclasses import dataclass

from decimal_cases import CORE
from migration import require
from number_order_records import DEFAULTS, line

NUMBER = "System.Numerics.INumber`1"
FACE = "System.Numerics.IComparisonOperators`3"
IMPL = "System.Numerics.IComparisonOperators<System.Int32,System.Int32,System.Boolean>."
# Old adapter, local MemberRef, abstract comparison slot, operation, private implementation.
COMPARISONS = {
    "MaxNative": ("00000048", "0A000F80", "0600321B", "op_GreaterThan", "06001696"),
    "MinNative": ("0000004B", "0A000F7F", "06003219", "op_LessThan", "06001694"),
}


@dataclass(frozen=True)
class NativeSite:
    caller: str
    token: str
    at: str
    member: str
    operation: str

    def call(self, entry):
        at = f"IL_{int(self.at[3:], 16) + 6:04X}"
        return line(self.caller, at, "28", self.member, entry, self.token)

    def service(self, entry):
        return line(self.caller, self.at, "10119", COMPARISONS[self.operation][0], entry, self.token)

    def result(self, entry):
        return line(NUMBER + "::" + self.operation, self.at, "20000", DEFAULTS[self.operation], entry, self.token)

    def events(self, entry, image):
        parent = DEFAULTS[self.operation]
        _, member, _, op, target = COMPARISONS[self.operation]
        root = (entry, image, self.token, self.at, self.member, CORE, parent, NUMBER + "::" + self.operation)
        child = (entry, CORE, parent, "IL_0002", member, CORE, target, "System.Int32::" + IMPL + op)
        return line(*root, "enter"), line(*child, "enter"), line(*child, "return"), line(*root, "return")


def read_maps(folder):
    result = defaultdict(list)
    children, controls = {}, {}
    for name, owner in (("sites.tsv", "Entry"), ("priority-sites.tsv", "NumericWide32Cases")):
        source = (folder / name).read_text(encoding="utf8").splitlines()
        require(source[0].endswith(r"\10.0.14\System.Private.CoreLib.dll"), "wrong reference implementation")
        for row in source[1:]:
            caller, token, prefix, at, member, slot, op, receiver, body, decl, target = row.split("\t")
            if caller in DEFAULTS:
                _, operand, abstract, predicate, actual = COMPARISONS[caller]
                require((token, prefix, at, member, slot, op, receiver, body, decl, target) ==
                        (DEFAULTS[caller], "1B000004", "IL_0002", operand, abstract, predicate, "System.Int32",
                         actual, "Int32", IMPL + predicate) and caller not in children, "wrong concrete comparison")
                children[caller] = actual
            elif receiver == "System.Int32":
                require(op in DEFAULTS and slot == body == DEFAULTS[op] and decl == "INumber`1" and target == op,
                        "not a default implementation")
                expected = {"Right": "1B000004", "Range": "1B0000AD"}.get(caller, "1B000003")
                require(prefix == expected, "unexpected self variable")
                result[caller].append(NativeSite(owner + "::" + caller, token, at, member, op))
            else:
                require(slot == DEFAULTS[op] and slot != body and target == op and op not in controls,
                        "wrong floating control")
                controls[op] = (receiver, body)
    require(len(children) == 2 and controls == {"MaxNative": ("System.Double", "0600128B"),
                                                "MinNative": ("System.Single", "06001E16")},
            "incomplete direct controls")
    require({k: len(v) for k, v in result.items()} ==
            {"High": 1, "Low": 1, "Both": 2, "Twice": 2, "Right": 1, "Range": 2}, "wrong number of callers")
    return dict(result)
