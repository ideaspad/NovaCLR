"""Bind Priority Create* sites to actual MethodSpecs, including closed interface calls.

Only the CLI shapes in the pinned images are accepted. A signed witness identifies
the original registration. All aliases, including other closed arguments, are
inspected in the actual streams before its native route can be retired.
"""
from collections import Counter
from dataclasses import dataclass
from itertools import zip_longest

from joint_pe import check
from joint_report import records
from joint_stream import fields
from priority import binding, TRACE


BASE = "System.Numerics.INumberBase" + chr(96) + "1"
CORE = "System.Private.CoreLib"
CREATE = {"CreateChecked", "CreateSaturating", "CreateTruncating"}
TAGS = {
    4: "SByte", 5: "Byte", 6: "Int16", 7: "UInt16", 8: "Int32", 9: "UInt32", 10: "Int64",
    11: "UInt64", 12: "Single", 13: "Double", 24: "IntPtr", 25: "UIntPtr",
}
NATIVE = {
    "10052": "TypeGetTypeFromHandle", "10057": "NativeInteger", "100B1": "ComponentEvent",
    "100C7": "Decimal", "100E5": "MathScalar", "100FB": "Complex", "10119": "GenericNumber",
    "1011B": "BigInteger",
}
BITS = {"System." + name: tag for tag, name in TAGS.items()}


@dataclass(frozen=True)
class Call:
    visit: tuple
    pc: str
    owner: str
    name: str
    argument: str
    witness: bool

    @property
    def constrained(self):
        return self.owner == BASE


def referring_type(app, parent):
    """Resolve a TypeRef, or the exact generic INumberBase<!!0> TypeSpec."""
    kind = parent & 7
    rid = parent >> 3
    if kind == 4:
        blob = app.blob(app.row(27, rid)[0])
        check(len(blob) == 7 and blob[:2] == b"\x15\x12" and blob[2] & 0xC0 == 0x80 and
              blob[4:] == b"\x01\x1e\x00", "expected one open self type")
        coded = int.from_bytes(blob[2:4], "big") & 0x3FFF
        check(coded >= 0x80 and coded & 3 == 1, "expected canonical TypeRef encoding")
        rid = coded >> 2
    else:
        check(kind == 1, "unsupported Create owner")
    scope, name, space = app.row(1, rid)
    check(scope & 3 == 2, "expected an AssemblyRef")
    assembly = app.row(35, scope >> 2)
    identity = (app.string(assembly[6]) + ", Version=" + ".".join(map(str, assembly[:4])) +
                ", Culture=" + (app.string(assembly[7]) or "neutral") +
                ", PublicKeyToken=" + app.blob(assembly[5]).hex())
    owner = app.string(space) + "." + app.string(name)
    check((kind == 4) == (owner == BASE), "wrong generic owner")
    return identity, owner


def creator_reference(app, operand):
    check(operand.startswith("2B") and len(operand) == 8, "not a MethodSpec")
    coded, instance = app.row(43, int(operand[2:], 16))
    check(coded & 1, "external Create MethodSpec expected")
    parent, name, signature = app.row(10, coded >> 1)
    identity, owner = referring_type(app, parent)
    method = app.string(name)
    sig = app.blob(signature)
    check(method in CREATE and sig[:3] == b"\x10\x01\x01" and sig[-2:] == b"\x1e\x00",
          "unexpected creator signature")
    template = ""
    if owner == BASE:
        check(sig[3:-2] == b"\x13\x00", "expected self return")
        template = "class [System.Runtime]" + BASE + "<!!0> "
    if owner in BITS:
        check(sig[3:-2] == bytes([BITS[owner]]), "wrong CLI result")
    raw = app.blob(instance)
    if raw == b"\x0a\x01\x1e\x01":
        check(owner == BASE, "open direct argument")
        arg = "!!1"
    else:
        check(len(raw) == 3 and raw[:2] == b"\x0a\x01" and raw[2] in TAGS, "wrong CLI argument")
        arg = TAGS[raw[2]]
    return identity, owner, method, arg, template + "method<" + arg + ">"


def physical_sites(app, creators, inventory):
    claims = {}
    for row in records(inventory.with_name("evidence.csv")):
        owner, name = row["type"], row["name"]
        if (owner, name) not in creators:
            continue
        declaration = creators[owner, name]
        check((owner, name) not in claims and row["source"] == "compat_priority" and
              row["member_ref"] == name and row["opcode"] == "28" and
              all(row[k] == declaration[k] for k in ("assembly_identity", "signature", "task", "kind")) and
              row["signature"] == row["call_signature"], "bad representative witness")
        claims[owner, name] = (row["caller"], row["site"], row["instantiation"])
    check(claims.keys() == creators.keys(), "missing creator witness")
    result = {}
    bound = set()
    references = {}
    for rid in range(1, app.counts[43] + 1):
        operand = f"2B{rid:06X}"
        if app.reference(operand)[0] in CREATE:
            references[operand] = creator_reference(app, operand)
    wrappers = set()
    for row in records(inventory):
        if row["token"] not in references:
            continue
        visit = tuple(row[k] for k in TRACE)
        caller, site, opcode, token, _, method = visit
        identity, owner, name, argument, instance = references[token]
        definition = creators[owner, name]
        check(opcode == "28" and identity == definition["assembly_identity"] and
              app.method(method).full_name == caller and
              row["binding"] == binding(identity, owner, name, definition["signature"], instance),
              f"wrong call binding {method}/{site}")
        offset = int(site[3:], 16) - (6 if owner == BASE else 0)
        pc = f"IL_{offset:04X}"
        code = bytes.fromhex(app.site(method, pc, token)[0])
        if owner == BASE:
            constraint = int.from_bytes(code[2:6], "little")
            check(code[:2] == b"\xfe\x16" and constraint >> 24 == 27 and
                  app.blob(app.row(27, constraint & 0xFFFFFF)[0]) == b"\x1e\x00",
                  "expected constrained. !!0")
            wrappers.add(method)
        check(code[-5] == 0x28 and len(code) == (11 if owner == BASE else 5), "wrong call instruction")
        key = ("\t".join(visit) + "\n").encode()
        representative = claims[owner, name] == (caller + "#" + method, site, instance)
        check(key not in result, "duplicate priority site")
        result[key] = Call(visit, pc, owner, name, argument, representative)
        if representative:
            bound.add((owner, name))
    check(len(result) == 84 and len(references) == 75 and
          {c.visit[3] for c in result.values()} == references.keys() and bound == creators.keys(),
          "incomplete creator inventory")
    return result, wrappers


def closed_wrappers(app, wrappers):
    result = {}
    for rid in range(1, app.counts[43] + 1):
        coded, instance = app.row(43, rid)
        wrapper = f"06{coded >> 1:06X}"
        if coded & 1 or wrapper not in wrappers:
            continue
        raw = app.blob(instance)
        check(raw[0] == 10 and raw[1] == len(raw) - 2 and len(raw) in (3, 4) and
              all(x in TAGS for x in raw[2:]), "not a closed wrapper")
        result[f"2B{rid:06X}"] = (wrapper, tuple(TAGS[x] for x in raw[2:]))
    check({v[0] for v in result.values()} == wrappers, "missing closed wrappers")
    return result


def resolved(call, current):
    if not call.constrained:
        return call.owner, call.argument, ""
    check(current and len(current) == 4, "missing wrapper binding")
    outer, label, method, arguments = current
    check(method == call.visit[5] and label == call.visit[4], "wrong wrapper caller")
    if call.argument == "!!1":
        check(len(arguments) == 2, "missing second method argument")
        argument = arguments[1]
    else:
        argument = call.argument
    return "System." + arguments[0], argument, outer


def check_route(call, closed, old, new, physical, root):
    caller, _, _, _, entry, method = call.visit
    check((old[0], old[1], *old[4:]) == (caller, call.pc, entry, method) and
          old[2] in NATIVE, "missing prior native route")
    if closed not in BITS:
        check(not call.constrained and old == new and root is None, "incorrect native control")
    else:
        check(root is not None and tuple(root[k] for k in
              ("caller", "site", "opcode", "operand", "entry", "caller_method")) == call.visit and
              (root["dispatch_site"], root["old_handler"], root["old_id"]) == old[1:4],
              "unmatched conversion root")
        target = physical[closed, call.name]
        check(root["method"] == target and root["name"] == closed + "::" + call.name and
              root["outcome"] in {"20000", "20001"} and
              new == (root["name"], call.pc, root["outcome"], target, entry, method),
              "wrong concrete return or unwind")
    return NATIVE[old[2]] + "/" + old[3]


def observed(app, creators, inventory, roots, old_path, new_path):
    sites, wrappers = physical_sites(app, creators, inventory)
    outer_specs = closed_wrappers(app, wrappers)
    remaining = {int(row["audit_row"]): row for row in roots}
    check(len(remaining) == len(roots) == 320, "missing or duplicate conversion roots")
    physical = {key: row["tokens"] for key, row in creators.items() if key[0] in BITS}
    current = None
    previous = None
    hits = Counter()
    with old_path.open("rb") as old, new_path.open("rb") as new:
        for i, (left, right) in enumerate(zip_longest(old, new), 1):
            check(left and right, "incomplete dispatch")
            call = sites.get(previous)
            if call:
                label = resolved(call, current)
                old_row, new_row = fields(left, 6), fields(right, 6)
                handler = check_route(call, label[0], old_row, new_row, physical, remaining.pop(i, None))
                hits[call, *label, handler, new_row[2], new_row[3]] += 1
            if b"\t28\t2B" in left:
                row = fields(left, 6)
                if left in sites or row[3] in outer_specs:
                    check(left == right, "raw MethodSpec changed")
                if row[3] in outer_specs:
                    wrapper, args = outer_specs[row[3]]
                    check(row[0] == app.method(row[5]).full_name and
                          app.site(row[5], row[1], row[3])[0].startswith("28"), "wrong outer instruction")
                    current = row[3], row[4], wrapper, args
            previous = left
    check(not remaining and {key[0] for key in hits} == set(sites.values()) and hits.total() == 445,
          "unverified conversion sites")
    return hits
