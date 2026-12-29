"""Replay the six remaining Char classification predicates, Priority batch 38.

Use Python 3.11+ from the repository root. Supply --input PRIOR
--index Y37/declarations.csv --before Y37c-capture --after Y38c-capture
--out NEW. The two full captures contain the plain and audit host logs,
errors and both trace streams. --verify ARCHIVE only checks compact files.
"""
from collections import Counter

from char_predicates import TARGETS, predicate_events
from priority_replay import Migration, require, run, signed
from priority_whitespace import UNITS


AUDIT = "e012e73f2af6436f44d5e5bd2ee08fdb587d178aa4c61a4baf16a97b1a3c9cb8"
MANAGED = "4b21302e74413298c1b0e7e9824496483f3c6da7913c272b84fb8b3887cc425d"
INDEX = "48589b0ad67d22b4e05deb6d145a8e711b42cc21c837a6cb8b7b417998c2360e"
OUTPUTS = {
    "by-task.csv": "8fd80ca45b06312088170d3025bf22590aa6c71cc149f6c5a3d9dc78f7f1ab57",
    "changes.csv": "65d82ff9784a08d4e8781c0f6d3ad5de2741e4d72300c124187e297c15d8903c",
    "declarations.csv": "cfa7e15db8ee6a312ffa8f70bd57623c3155d282f62b1002a5f590342fa280e8",
}
STRINGS = {op: row[1] for op, row in TARGETS.items()}


def declarations():
    for op, (scalar, control, handler, _) in TARGETS.items():
        for token, signature in ((scalar, "1 (Char)"), (control, "2 (String,Int32)")):
            yield token, dict(signed.DECLARATION, task="TASK-032", type="System.Char", name=op,
                              signature=f"cc=00 arity=0 required={signature}->Boolean",
                              tokens=token, handler_ids="Char/" + handler)


class CharPredicates(Migration):
    def __init__(self):
        super().__init__(dict(declarations()), STRINGS.values(),
                         lambda site: 5 if site.entry == "CharCases::IndexInvalid" else len(UNITS),
                         self.nested, self.details_for_char)
        require(len(UNITS) == 50 and len(self.sites) == 13 and len(self.controls) == 6,
                "wrong character site inventory")
        for site in self.sites:
            if site.entry == "CharCases::IndexInvalid":
                require(site.key == STRINGS["IsLetter"] and site.caller == "06000353" and
                        site.offset == "IL_000C" and site.raw == "0A00096C", "wrong invalid-index control")
            elif site.key in self.controls:
                require((site.entry, site.caller) == ("CharCases::Scalars", "0600034E"), "wrong string control")
            else:
                require((site.entry, site.caller) == ("CharCases::Units", "0600034D"), "wrong character caller")
        require(sum(self.expected[s] for s in self.sites if s.key in self.controls) == 305,
                "wrong string control visits")

    def nested(self, site, visit):
        op = self.declarations[site.key]["name"]
        call = site.caller, site.offset, site.raw
        return predicate_events(site.entry, call, op, UNITS[visit], signed.IMAGE)[1:-1]

    def details_for_char(self, key, counts):
        op = self.declarations[key]["name"]
        site, = (s for s in self.sites if s.key == key)
        events = Counter(e[8] for i in range(counts[site]) for e in self.nested(site, i))
        require(set(events) == {"enter", "return", "service"} and events["enter"] == events["return"],
                "unbalanced classifier events")
        # IsLetter uses the Unicode table for all non-ASCII units, including Latin-1.
        unicode = sum(unit >= (128 if op == "IsLetter" else 256) for unit in UNITS)
        controls = sum(counts[s] for s in self.sites if s.key == STRINGS[op])
        return dict(returns=str(counts[site]), unwinds="0", unicode_lookup=str(unicode),
                    helper_entries=str(events["enter"]), services=str(events["service"]),
                    string_token=STRINGS[op], retained_native=str(controls))


MIGRATION = CharPredicates()


if __name__ == "__main__":
    run(__doc__, MIGRATION, AUDIT, MANAGED, INDEX, OUTPUTS)
