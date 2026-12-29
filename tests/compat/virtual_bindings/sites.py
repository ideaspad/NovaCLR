"""Decode the reference-only instruction listing, then derive isolated IL negatives."""

from collections import defaultdict, namedtuple
from itertools import permutations

Site = namedtuple("Site", "offset operation token image target")
OPS = {"call": b"\x28", "callvirt": b"\x6f", "newobj": b"\x73", "ldftn": b"\xfe\x06",
       "ldvirtftn": b"\xfe\x07"}
ORDERS = {
    "StartDirect": ("call", "callvirt", "ldvirtftn"),
    "StartAddress": ("ldvirtftn", "call", "callvirt"),
    "StartVirtual": ("callvirt", "ldvirtftn", "call"),
    "StartDirectAddress": ("call", "ldvirtftn", "callvirt"),
    "StartAddressVirtual": ("ldvirtftn", "callvirt", "call"),
    "StartVirtualDirect": ("callvirt", "call", "ldvirtftn"),
}
ROOT = ("SlotBase", "Kernel.Score")
TWIN = ("SlotTwin", "Kernel.Score")
HIDDEN = ("SlotBase", "Shadow.Score")
ABSTRACT = ("SlotBase", "TaskBase.Change")


class Sites:
    def __init__(self, image, lines):
        self.image = image
        self.bodies = {}
        self.sites = defaultdict(list)
        self.tokens = {}
        self.local = self.child = 0
        for line in lines:
            fields = line.split()
            if fields[0] == "LOCAL":
                _, parent, child = fields
                self.local, self.child = int(parent, 16), int(child, 16)
                continue
            if fields[0] == "BODY":
                _, name, body = fields
                if name in self.bodies:
                    raise ValueError(f"Duplicate definition {name}")
                self.bodies[name] = bytes.fromhex(body)
                continue
            tag, name, pc, op, token, assembly, target = fields
            site = Site(int(pc), op, int(token, 16), assembly, target)
            expected = OPS[op] + site.token.to_bytes(4, "little")
            if (tag != "SITE" or site.token >> 24 != 10 or
                    not self.bodies[name].startswith(expected, site.offset)):
                raise ValueError(f"Invalid MemberRef site {line}")
            if self.tokens.setdefault((assembly, target), site.token) != site.token:
                raise ValueError(f"Different MemberRef for {line}")
            self.sites[name].append(site)
        if self.local == self.child or self.local >> 24 != 6 or self.child >> 24 != 6:
            raise ValueError("Expected distinct local MethodDefs")
        if len({self.tokens[key] for key in (ROOT, TWIN, HIDDEN, ABSTRACT)}) != 4:
            raise ValueError("Missing independent declaring type identities")
        if set(ORDERS.values()) != set(permutations(("call", "callvirt", "ldvirtftn"))):
            raise ValueError("Incomplete ordering matrix")
        for name, order in ORDERS.items():
            self.check(name, ROOT, order)
        self.check("DirectAddress", ROOT, ("ldftn", "ldvirtftn", "callvirt"))
        self.check("DirectOnly", ROOT, ("call",))
        self.check("RestoreAfterCall", ROOT, ("callvirt",))
        for name in ("Hidden", "Alias"):
            self.check(name, ROOT, ("ldvirtftn", "callvirt"))
        self.check("Hidden", HIDDEN, ("ldvirtftn", "callvirt"))
        self.check("Alias", TWIN, ("ldvirtftn", "callvirt"))
        for left, right, key in (("RebindAfterAddress", "RebindAfterCall", ROOT),
                                 ("AbstractFirst", "AbstractLast", ABSTRACT)):
            self.check(left, key, ("ldvirtftn", "callvirt"))
            self.check(right, key, ("callvirt", "ldvirtftn"))
        self.check("NullRecovery", ABSTRACT, ("ldvirtftn", "ldvirtftn"))

    def check(self, name, key, order):
        actual = tuple(site.operation for site in self.sites[name] if site.token == self.tokens[key])
        if actual != order:
            raise ValueError(f"{name} expected {order}, got {actual}")

    def mutate(self, name, operation, replacement):
        body = self.bodies[name]
        if self.image.count(body) != 1:
            raise ValueError(f"Ambiguous method body {name}")
        site, = (site for site in self.sites[name]
                 if site.operation == operation and site.target != "TaskBase.Walk")
        offset = self.image.index(body) + site.offset
        changed = bytearray(self.image)
        if isinstance(replacement, str):
            width = len(OPS[operation])
            if width != len(OPS[replacement]):
                raise ValueError("Opcode size changed")
            changed[offset:offset + width] = OPS[replacement]
        else:
            offset += len(OPS[operation])
            token = replacement if isinstance(replacement, int) else self.tokens[replacement]
            changed[offset:offset + 4] = token.to_bytes(4, "little")
        if changed == self.image or len(changed) != len(self.image):
            raise ValueError(f"Bad mutation {name}")
        return changed

    def local_targets(self):
        # These sites in Local.StartVirtual use this directly. Naming the
        # overriding MethodDef preserves the receiver type and slot.
        name = "StartVirtual"
        body = self.bodies[name]
        if self.image.count(body) != 1:
            raise ValueError(f"Ambiguous method body {name}")
        for operations in (("callvirt",), ("ldvirtftn",), ("callvirt", "ldvirtftn")):
            data = bytearray(self.image)
            for site in self.sites[name]:
                if site.operation in operations:
                    offset = self.image.index(body) + site.offset + len(OPS[site.operation])
                    data[offset:offset + 4] = self.local.to_bytes(4, "little")
            yield "local-" + "-".join(operations), data

    def variants(self):
        for method, operation, replacement, entry in (
                ("StartAddress", "ldvirtftn", TWIN, "AddressFirst"),
                ("StartVirtual", "callvirt", TWIN, "VirtualFirst"),
                ("StartVirtual", "ldvirtftn", self.child, "VirtualFirst"),
                ("StartDirect", "call", HIDDEN, "DirectFirst"),
                ("AbstractFirst", "ldvirtftn", ROOT, "AbstractFirst"),
                ("AbstractFirst", "ldvirtftn", "ldftn", "AbstractFirst"),
                ("AbstractLast", "callvirt", "call", "AbstractLast")):
            yield method, entry, operation, replacement, self.mutate(method, operation, replacement)
