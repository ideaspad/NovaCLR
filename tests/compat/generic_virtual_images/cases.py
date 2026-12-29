"""Validate original .NET call sites before changing one operand or metadata row."""

from collections import defaultdict, namedtuple

Site = namedtuple("Site", "offset op token image owner name method argument")
Spec = namedtuple("Spec", "offset member tag")
OPS = {"callvirt": b"\x6f", "call": b"\x28", "ldftn": b"\xfe\x06", "ldvirtftn": b"\xfe\x07"}


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def replace(image, offset, before, after):
    require(len(before) == len(after) and before != after, "unexpected replacement")
    require(image[offset:offset + len(before)] == before, f"unexpected bytes at {offset}")
    return image[:offset] + after + image[offset + len(before):]


class Listing:
    def __init__(self, lines, entries):
        self.bodies = {}
        self.sites = defaultdict(list)
        self.params = {}
        self.specs = {}
        self.identities = {}
        for line in lines:
            fields = line.split()
            if fields[0] == "BODY":
                _, name, il = fields
                require(name not in self.bodies, f"duplicate method {name}")
                self.bodies[name] = bytes.fromhex(il)
            elif fields[0] == "SITE":
                _, name, pos, op, token, image, owner, method, target, arg = fields
                site = Site(int(pos), op, int(token, 16), image, owner, method, int(target, 16), arg)
                self.sites[name].append(site)
                identity = (image, owner, method, site.method, arg)
                existing = self.identities.setdefault(site.token, identity)
                require(existing == identity and site.method >> 24 == 6, f"wrong owner {line}")
                raw = OPS[op] + site.token.to_bytes(4, "little")
                require(self.bodies[name][site.offset:].startswith(raw), f"wrong source bytes {line}")
            elif fields[0] == "SPEC":
                _, token, offset, member, blob = fields
                self.specs[int(token, 16)] = Spec(int(offset), int(member, 16), bytes.fromhex(blob))
            elif fields[0] == "PARAM":
                _, owner, name, token, offset, flags = fields
                self.params[int(token, 16)] = (int(offset), int(flags), owner, name)
            else:
                raise ValueError(f"invalid listing {line}")
        require(tuple(k for k in self.bodies if k.startswith("RouterApp.")) ==
                tuple("RouterApp." + k for k in entries), "entry set changed")
        for token, (_, _, name, method, argument) in self.identities.items():
            if argument == "-":
                require(token >> 24 == 10, "unexpected non-generic source")
                continue
            spec = self.specs[token]
            tag = {"System.Private.CoreLib!Int32": 8, "System.Private.CoreLib!String": 14}[argument]
            require(token >> 24 == 43 and spec.member >> 24 == 10 and spec.tag == bytes([10, 1, tag]),
                    f"unexpected generic instantiation {token:08X}")
            require(self.params[method][3] == name, "different open definitions")
        self.check_sites()

    def at(self, entry, index=0):
        return self.sites[entry if "." in entry else "RouterApp." + entry][index]

    def check_sites(self):
        sources = [self.at(key) for key in ("Local.Direct", "Local.Address", "Override", "ClassDelegate")]
        require(len({site.token for site in sources}) == 1 and {site.op for site in sources} == set(OPS),
                "class declaration must have direct, virtual and both address uses")
        for key in ("AddressFirst", "CallFirst", "InterfaceFirst", "Abstract"):
            first, second = self.at(key), self.at(key, 1)
            require(first.token == second.token and {first.op, second.op} == {"callvirt", "ldvirtftn"},
                    f"requires two uses of one MethodSpec {key}")
        require(self.at("AddressFirst").op != self.at("CallFirst").op, "address ordering")
        left, right = self.at("Alias"), self.at("Alias", 1)
        require(left.method == right.method and left.image != right.image and left.token != right.token,
                "same-RID cross-assembly fixture lost")
        left, right = self.at("Different"), self.at("Different", 1)
        require(left.method == right.method and left.token != right.token and left.argument != right.argument and
                self.specs[left.token].member == self.specs[right.token].member, "class closures conflated")
        same = [self.at("SameArity", i) for i in range(4)]
        require(same[0].method == same[3].method != same[2].method and same[1].owner.startswith("IRoute") and
                same[0].argument == same[1].argument and same[2].argument == same[3].argument and
                same[0].argument != same[2].argument and len({s.token for s in same}) == 4, "overloads lost")
        for key in ("Override", "Interface", "ClassDelegate", "InterfaceDelegate"):
            require(self.at(key).token >> 24 == 43 and self.at(key, 1).token >> 24 == 10,
                    f"wrong generic/non-generic pair {key}")
        require(self.at("Narrow", 2).owner.endswith("!String>") and
                self.at("Narrow", 2).argument.endswith("!Int32"), "declaring and method arguments merged")

    def bad_sites(self, image):
        mismatch = "operand type mismatch"
        for label, entry, index, replacement, reason in (
            ("class-twin", "Generic", 0, self.at("Alias", 1), mismatch),
            ("interface-twin", "Interface", 0, self.at("TwinOnly"), mismatch),
            ("wrong-interface", "Interface", 0, self.at("Narrow"), mismatch),
            ("method-argument", "Mixed", 0, self.at("Mixed", 1), mismatch),
            ("wrong-class-address", "ClassDelegate", 0, self.at("Alias", 1), mismatch),
            ("interface-direct", "Interface", 0, "call", "direct imported interface call"),
            ("interface-address", "InterfaceDelegate", 0, "ldftn", "direct imported interface call"),
            ("cached-interface-address", "InterfaceFirst", 1, "ldftn", "direct imported interface call"),
            ("abstract-direct", "Abstract", 1, "call", "direct imported generic abstract call"),
            ("abstract-address", "Abstract", 0, "ldftn", "direct imported generic abstract call"),
        ):
            site = self.at(entry, index)
            body = self.bodies["RouterApp." + entry]
            require(image.count(body) == 1, f"ambiguous body {entry}")
            start = image.index(body) + site.offset
            if isinstance(replacement, str):
                data = replace(image, start, OPS[site.op], OPS[replacement])
            else:
                data = replace(image, start + len(OPS[site.op]), site.token.to_bytes(4, "little"),
                               replacement.token.to_bytes(4, "little"))
            yield label, entry, data, 3, reason

        # Keep the method argument Int32 fixed, but redirect the MemberRef
        # to a different construction of the same interface declaration.
        first = self.at("Interface")
        second = self.at("Narrow")
        require(first.method == second.method and first.owner != second.owner, "different interface slot")
        left, right = self.specs[first.token], self.specs[second.token]
        coded = lambda spec: ((spec.member & 0xffffff) * 2 + 1).to_bytes(2, "little")
        data = replace(image, left.offset, coded(left), coded(right))
        yield "wrong-closed-receiver", "Interface", data, 3, mismatch

        # Swap blob handles without modifying other users of the original #Blob.
        complex_tag = next(spec.tag for spec in self.specs.values() if spec.tag.startswith(b"\x0a\x01\x15"))
        for label, entry, index, tag, status, reason in (
            ("unsupported-argument", "Generic", 0, complex_tag, 5, "unsupported imported method argument"),
            ("reference", "Multiple", 2, b"\x0a\x01\x08", 5, "generic special constraint failed"),
            ("arity", "Generic", 0, b"\x0a\x02\x08\x08", 3, "MethodSpec and declaration arity mismatch"),
        ):
            spec = self.specs[self.at(entry, index).token]
            other = next(item for item in self.specs.values() if item.tag == tag)
            offset = spec.offset + 2
            replacement = image[other.offset + 2:other.offset + 4]
            yield label, entry, replace(image, offset, image[offset:offset + 2], replacement), status, reason

    def bad_metadata(self, image):
        for label, entry, owner, method, flags, status, reason in (
            ("class-constraint", "Multiple", "Revised", "Stamp", 4, 3, "generic class override constraint mismatch"),
            ("argument-valid", "Reenter", "Revised", "Stamp", 4, 3, "generic class override constraint mismatch"),
            ("interface-constraint", "Interface", "IRoute`1", "Route", 4, 5, "generic special constraint failed"),
            ("body-constraint", "Mixed", "Revised", "Join", 4, 3, "generic interface constraint mismatch"),
            ("unsupported-bound", "Generic", "Worker", "Route", 8, 5, "unsupported imported generic parameter"),
        ):
            [(offset, old)] = [(offset, old) for offset, old, kind, name in self.params.values()
                               if (kind, name) == (owner, method)]
            data = replace(image, offset, old.to_bytes(2, "little"), flags.to_bytes(2, "little"))
            yield label, entry, data, status, reason
