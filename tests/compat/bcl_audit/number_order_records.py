"""Exact three-frame Int32 INumber<T>.MaxNumber and MinNumber records."""
from dataclasses import dataclass
from pathlib import Path

from decimal_cases import CORE, digest
from migration import require


# Slot, explicit implementation, normal Int32 method, Math helper, old I4 service.
TARGETS = {
    "MaxNumber": ("06003273", "060016A8", "060016A7", "06000667", "00000049"),
    "MinNumber": ("06003276", "060016AA", "060016A9", "06000675", "0000004C"),
}
DEFAULTS = {"MaxNative": "06003272", "MinNative": "06003275"}


def line(*parts):
    return ("\t".join(parts) + "\n").encode("ascii")


@dataclass(frozen=True)
class Binding:
    caller: str
    token: str
    at: str
    member: str
    operation: str

    @property
    def target(self):
        return "System.Int32::System.Numerics.INumber<System.Int32>." + self.operation

    def call(self, entry):
        return line(self.caller, self.at, "28", self.member, entry, self.token)

    def service(self, entry, tag="00"):
        prefix = f"IL_{int(self.at[3:], 16) - 6:04X}"
        return line(self.caller, prefix, "10119", tag + TARGETS[self.operation][-1][2:], entry, self.token)

    def result(self, entry):
        return line(self.target, self.at, "20000", TARGETS[self.operation][1], entry, self.token)

    def returns(self, entry, image):
        # Scalar IR reports completed calls from the leaf upwards.
        _, root, inner, helper, _ = TARGETS[self.operation]
        op = self.operation[:3]
        return (
            line(entry, CORE, inner, "IL_0002", helper, CORE, helper, "System.Math::" + op),
            line(entry, CORE, root, "IL_0002", inner, CORE, inner, "System.Int32::" + op),
            line(entry, image, self.token, self.at, self.member, CORE, root, self.target),
        )


def read_maps(folder):
    result = {}
    for label, size in (("sites.tsv", 12), ("priority-sites.tsv", 6)):
        first, *records = (folder / label).read_text(encoding="utf8").splitlines()
        require(digest(Path(first)) == CORE and len(records) == size, "wrong reference mapping")
        for record in records:
            name, caller, constraint, at, member, slot, op, receiver, target, owner, body, inner, helper = (
                record.split("\t"))
            require(constraint.startswith("1B") and member.startswith("0A"), "wrong constrained call")
            if op in DEFAULTS:
                require(target == slot == DEFAULTS[op] and owner == "INumber`1", "wrong default")
                continue
            if op not in TARGETS or receiver != "System.Int32":
                continue
            prefix = "NumericWide32Cases::" if label == "priority-sites.tsv" else "Entry::"
            binding = Binding(prefix + name, caller, at, member, op)
            require((slot, target, inner, helper) == TARGETS[op][:4] and owner == "Int32" and
                    binding.target == "System.Int32::" + body, "wrong concrete mapping")
            result.setdefault(name, []).append(binding)
    require({key: len(values) for key, values in result.items()} ==
            dict(High=1, Low=1, Both=2, Twice=2, Right=1, Range=2), "missing order call")
    return result
