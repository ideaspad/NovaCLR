"""Identity checks and bounded mutations at decoded call sites and metadata rows."""

from collections import defaultdict, namedtuple

Site = namedtuple("Site", "offset op member image owner name definition")
OPS = {"callvirt": b"\x6f", "ldvirtftn": b"\xfe\x07", "call": b"\x28", "ldftn": b"\xfe\x06"}


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


class Listing:
    def __init__(self, lines, entries):
        self.bodies = {}
        self.sites = defaultdict(list)
        self.params = {}
        self.implementations = []
        self.identities = {}
        for line in lines:
            fields = line.split()
            if fields[0] == "BODY":
                _, name, il = fields
                require(name not in self.bodies, f"duplicate method {name}")
                self.bodies[name] = bytes.fromhex(il)
            elif fields[0] == "SITE":
                _, name, pos, opcode, token, image, owner, method, definition = fields
                site = Site(int(pos), opcode, int(token, 16), image, owner, method, int(definition, 16))
                require(site.member >> 24 == 10 and site.definition >> 24 == 6, f"invalid slot {line}")
                encoded = OPS[opcode] + site.member.to_bytes(4, "little")
                require(self.bodies[name].startswith(encoded, site.offset), f"wrong IL site {line}")
                identity = (image, owner, method, site.definition)
                require(self.identities.setdefault(site.member, identity) == identity, f"alias {line}")
                self.sites[name].append(site)
            elif fields[0] == "VAR":
                _, name, index, flags, pos = fields
                self.params[name.split(chr(96))[0], int(index)] = (int(flags), int(pos))
            elif fields[0] == "IMPL":
                _, name, pos, body, member = fields
                require(name == "ExplicitSource", f"unexpected implementation {line}")
                self.implementations.append((int(pos), int(body, 16), int(member, 16)))
            else:
                raise ValueError(f"unexpected listing {line}")
        require(tuple(self.bodies) == entries, "changed entry list")
        expected = {("ISource", 0): 1, ("ISink", 0): 2, ("IConversion", 0): 2,
                    ("IConversion", 1): 1, ("IMeasure", 0): 1, ("IFixed", 0): 0}
        require({key: value[0] for key, value in self.params.items()} == expected, "variance flags")
        require(len(self.implementations) == 4 and
                len({member for _, _, member in self.implementations}) == 4 and
                len({body for _, body, _ in self.implementations}) == 4, "MethodImpl map")
        self.check_views()

    def one(self, name, method, arg=None, image="VarianceLib", op="callvirt"):
        items = [site for site in self.sites[name] if site.name == method and site.op == op
                 and site.image == image and (arg is None or site.owner.endswith("!" + arg + ">"))]
        require(items and len({item.member for item in items}) == 1, f"unexpected sites {name}.{method}")
        return items[0]

    def check_views(self):
        for name, method in (("TwoClosures", "Read"), ("TwoClosures", "Sample"),
                             ("PreferExact", "Submit"), ("ExplicitClosures", "Read"),
                             ("ExplicitClosures", "Sample")):
            left = self.one(name, method, "String")
            right = self.one(name, method, "Object")
            require(left.definition == right.definition and left.member != right.member,
                    f"unequal open slots or conflated requests {name} {method}")
        a = self.one("Alias", "Sample")
        b = self.one("Alias", "Sample", image="VarianceTwin")
        require(a.member != b.member and a.definition == b.definition, "same-RID alias lost")
        for name in ("Save", "SaveOverride", "SaveThird", "SaveExplicit", "ThirdCallback"):
            view = self.one(name, "Sample", op="ldvirtftn")
            require(view.member == a.member, f"different delegate closure in {name}")
        require(self.one("ThirdCallback", "Sample").member == a.member, "mixed dispatch")
        child = self.one("ClassInput", "Submit")
        parent = self.one("ExactLater", "Submit")
        require(child.owner.endswith("VarianceLib!Child>") and parent.owner.endswith("VarianceLib!Parent>"),
                "named arguments")
        require(self.one("VariantOrder", "Submit") == self.sites["VariantOrder"][0] and
                self.sites["VariantOrder"][0].member == child.member and
                child.member != parent.member and child.definition == parent.definition, "named closures")
        require(self.one("ClassOutput", "Convert").owner.endswith("VarianceLib!Child,VarianceLib!Parent>"),
                "named return")
        require(self.one("Both", "Convert").owner.endswith("!String,System.Private.CoreLib!Object>"),
                "mixed variance")

    def bad_sites(self, image):
        for label, entry, site, replacement in (
                ("wrong-image", "Widen", self.one("Widen", "Sample"),
                 self.one("Alias", "Sample", image="VarianceTwin")),
                ("wrong-output", "WrongOutput", self.one("WrongOutput", "Sample", "Object"),
                 self.one("Exact", "Sample")),
                ("wrong-input", "Narrow", self.one("Narrow", "Submit"),
                 self.one("PreferExact", "Submit", "Object")),
                ("wrong-value", "ClassArgument", self.one("ClassArgument", "Measure"),
                 self.one("Number", "Measure")),
                ("direct", "Widen", self.one("Widen", "Read"), "call"),
                ("direct-pointer", "Save", self.one("Save", "Sample", op="ldvirtftn"), "ldftn")):
            body = self.bodies[entry]
            require(image.count(body) == 1, f"ambiguous body for {entry}")
            offset = image.index(body) + site.offset
            variant = bytearray(image)
            if isinstance(replacement, str):
                variant[offset:offset + len(OPS[site.op])] = OPS[replacement]
                reason = "direct imported interface call"
            else:
                offset += len(OPS[site.op])
                variant[offset:offset + 4] = replacement.member.to_bytes(4, "little")
                reason = "operand type mismatch"
            require(len(variant) == len(image) and variant != image, label)
            yield label, entry, variant, 3, reason

    def bad_metadata(self, image):
        for pos, body, member in self.implementations:
            require(int.from_bytes(image[pos + 2:pos + 4], "little") == (body & 0xffffff) * 2 and
                    int.from_bytes(image[pos + 4:pos + 6], "little") == (member & 0xffffff) * 2 + 1,
                    "MethodImpl location")
        first, other = self.implementations[0][0], self.implementations[2][0]
        variant = bytearray(image)
        variant[first + 2:first + 4] = image[other + 2:other + 4]
        require(variant != image, "unchanged MethodImpl")
        yield "wrong-body", "ExplicitClosures", variant, 3, "invalid imported MethodImpl signature"
        for owner, flags, entry in (("ISink", 0, "Narrow"), ("ISource", 2, "Widen")):
            old, pos = self.params[owner, 0]
            require(int.from_bytes(image[pos:pos + 2], "little") == old, "GenericParam location")
            variant = bytearray(image)
            variant[pos:pos + 2] = flags.to_bytes(2, "little")
            reason = "operand type mismatch" if owner == "ISink" else "illegal variant parameter position"
            yield "flags-" + owner, entry, variant, 3, reason
