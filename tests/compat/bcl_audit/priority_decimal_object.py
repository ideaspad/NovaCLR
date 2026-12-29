"""Replay Priority batch 37 for direct Decimal.Scale, Equals(object) and CompareTo(object).

Use --input PRIOR --index Y36/declarations.csv --before Y36-capture
--after Y37c-capture --out FRESH at the checkout root. --verify ARCHIVE
checks the compact tables only. Both captured dispatch streams and both
managed streams are required for execution evidence.
"""
from collections import Counter

from priority_decimal_sign import NAMES, OPERANDS
from priority_replay import CORE_SHA, Migration, Site, parse_events, physical, require, run, signed
from scale_proof import INPUTS, call, comparison, number


AUDIT = "6843f1f560d36927d5f0d78e82c7d4b5c6f119a267271b89d377f86dd7397dcf"
MANAGED = "ffceedaea22e4406b5be57abc1871921217418fc6a341863b7b8a6d7c1240365"
INDEX = "f30090368aae44373083bb3b277b6edcc93f18106308288401a7930bee7898b3"
OUTPUTS = {
    "by-task.csv": "fa2f54100605529c2eb655abc9bd90e1f1b0ded347ff64b32dd571205e6bcb35",
    "changes.csv": "19b8053b77572f7b480b0bb72d654d59cea241f47bc984c2ea950e4a034ac680",
    "declarations.csv": "48589b0ad67d22b4e05deb6d145a8e711b42cc21c837a6cb8b7b417998c2360e",
}
OPS = {
    "Scale": ("06000399", "00000008", "cc=28 arity=0 required=0 ()->Byte"),
    "Equals": ("060003A1", "0000003C", "cc=20 arity=0 required=1 (Object)->Boolean"),
    "CompareTo": ("0600039E", "0000003D", "cc=20 arity=0 required=1 (Object)->Int32"),
}
SITES = (
    Site("Scale", "Decimal16Cases::ArrayCopy", "060006B9", "IL_0056", "0A0015B6"),
    Site("Scale", "Decimal16Cases::EqualScales", "060006BC", "IL_004B", "0A0015B6"),
    Site("Scale", "Decimal16Cases::EqualScales", "060006BC", "IL_005D", "0A0015B6"),
    Site("Equals", "Decimal19Cases::ObjectMembers", "060006E6", "IL_001C", "0A001618"),
    Site("Equals", "Decimal19Cases::ObjectMembers", "060006E6", "IL_0031", "0A001618"),
    Site("Equals", "Decimal19Cases::ObjectMembers", "060006E6", "IL_003B", "0A001618"),
    Site("CompareTo", "Decimal19Cases::ObjectMembers", "060006E6", "IL_004D", "0A001619"),
    Site("CompareTo", "Decimal19Cases::ObjectMembers", "060006E6", "IL_0058", "0A001619"),
    Site("CompareTo", "Decimal19Cases::OtherBox", "060006E7", "IL_000F", "0A001619"),
)


def declaration(name):
    token, handler, signature = OPS[name]
    return dict(signed.DECLARATION, type="System.Decimal", kind="property" if name == "Scale" else "method",
                name=name, tokens=token, signature=signature, handler_ids="Decimal/" + handler)


def children(site, visit):
    require(0 <= visit < len(INPUTS), "invalid Decimal receiver visit")
    root = OPS[site.key][0]

    def frame(caller, offset, target, name, operand=None):
        return (site.entry, CORE_SHA, caller, f"IL_{offset:04X}", operand or target, CORE_SHA, target, name)

    if site.entry == "Decimal19Cases::OtherBox":
        # The original CompareTo constructs an ArgumentException with SR's
        # resource string. The application catches it after the root unwinds.
        getter = frame(root, 0x0D, "06001FDE", "System.SR::get_Arg_MustBeDecimal")
        yield (*getter, "enter")
        yield (*frame("06001FDE", 5, "06001F56", "System.SR::GetResourceString"), "service")
        yield (*getter, "return")
        yield (*frame(root, 0x12, "06000C87", "System.ArgumentException::.ctor"), "service")
        yield (*frame(root, 0x17, root, "System.Decimal::CompareTo", "00000000"), "throw")
    elif site.entry == "Decimal19Cases::ObjectMembers" and site.offset in ("IL_001C", "IL_004D"):
        # Both sites compare the signed input with negative zero at scale 3.
        left, right = number(f"{INPUTS[visit]}m"), number("new decimal(0,0,0,true,3)")
        offset = 0x12 if site.key == "Equals" else 0x22
        cmp = comparison(0, left, right, Counter()).children[0]

        def emit(caller, edge):
            target = edge.target
            node = frame(caller, edge.offset, target, NAMES[target], OPERANDS.get(target))
            yield (*node, "enter")
            for child in edge.children:
                yield from emit(target, child)
            yield (*node, "return")

        yield from emit(root, call(offset, 0x473, *cmp.children))


def details(name, counts):
    matched = {s: n for s, n in counts.items() if s.key == name}
    nested = Counter((row[6], row[8]) for site, count in matched.items() for visit in range(count)
                     for row in children(site, visit))
    throws = nested[OPS[name][0], "throw"]
    return dict(returns=str(sum(matched.values()) - throws), unwinds=str(throws),
                comparisons=str(nested["06000473", "enter"]), resource_getters=str(nested["06001FDE", "enter"]),
                services=str(sum(n for (_, kind), n in nested.items() if kind == "service")),
                events=str(nested.total() + 2 * sum(matched.values())))


class DecimalObject(Migration):
    def __init__(self):
        rows = {key: declaration(key) for key in OPS}
        # Bind the property through its accessor's actual MethodRef. The
        # evidence index retains the declaring Property signature.
        prop = rows["Scale"]
        rows["Scale"] = dict(prop, name="get_Scale", signature=prop["signature"].replace("cc=28", "cc=20"))
        super().__init__(rows, set(), lambda site: len(INPUTS), children, details)
        self.declarations["Scale"] = prop
        require(set(self.sites) == set(SITES), "wrong Decimal receiver call sites")

    def routes(self, site):
        token, handler, _ = OPS[site.key]
        code = "20001" if site.entry == "Decimal19Cases::OtherBox" else "20000"
        method = "get_Scale" if site.key == "Scale" else site.key
        return site.dispatch("100C7", handler), site.dispatch(code, token, "System.Decimal::" + method)

    def events(self, site, visit):
        op = "get_Scale" if site.key == "Scale" else site.key
        frame = (site.entry, signed.IMAGE, site.caller, site.offset, site.raw,
                 CORE_SHA, OPS[site.key][0], "System.Decimal::" + op)
        result = "unwind" if site.entry == "Decimal19Cases::OtherBox" else "return"
        events = [(*frame, "enter"), *children(site, visit), (*frame, result)]
        require(len(list(parse_events(events))) == 1, "invalid Decimal receiver event tree")
        yield from map(physical, events)


migration = DecimalObject()


if __name__ == "__main__":
    run(__doc__, migration, AUDIT, MANAGED, INDEX, OUTPUTS)
