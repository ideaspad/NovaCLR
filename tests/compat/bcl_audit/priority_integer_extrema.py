"""Replay Priority batch 28, integral Max, Min and Sign, from the checkout root.

Use --input PRIOR --index W27/declarations.csv --before W27-capture
--after W28b-capture --out FRESH. PRIOR holds Priority.dll, cases.tsv and
trace.tsv. Both captures must contain the plain and audit host logs, error
streams, audit.tsv and managed.tsv. Any failure leaves FRESH unpublished.
--verify ARCHIVE checks the compact tables only. Neither mode runs a host.
"""

from integer_extrema_cases import INPUTS, OPS, TYPES, children
from priority_replay import CORE_SHA, Migration, require, run, signed


AUDIT = "2f2e972aeae9e96048b54f92ef215a96244cde4bce99649ec450c12ae5b0916b"
MANAGED = "4e802b70d34c5f339cab753b75065334374902b5c86cb7909a66d2aff3153279"
INDEX = "0b70a667f1d7812633874743826491af8e606f0254e49c08a24ea9630aca39e0"
# Projected from the prior index. Only an exact two-capture replay proves
# the visits, including edges to the already managed Math.Sign(Int32).
OUTPUTS = {
    "by-task.csv": "c1b08344d442f480bae67c6591cdd5c95d820d6ca80ecc79b1669d396435e80d",
    "changes.csv": "0e82104bd75e25ce55926168e677d55955362ef4191a6a5831027c1237a5f5d7",
    "declarations.csv": "b3c443f70755d0869800b03d8071c3050b8dce7fefa636dae07411c2e718aa4d",
}


def inventory():
    # Math and the primitive wrappers can share a handler. Only the actual
    # pointer-sized wrappers belong to TASK-026 and NativeInteger.
    for scalar, (tag, wrappers, math) in TYPES.items():
        for owner, methods in ((scalar, wrappers), ("Math", math)):
            for index, rid in enumerate(methods):
                token = f"06{rid:06X}"
                op = OPS[index]
                args = [scalar] if op == "Sign" else [scalar, scalar]
                result = "Int32" if op == "Sign" else scalar
                signature = f"cc=00 arity=0 required={len(args)} ({','.join(args)})->{result}"
                native = owner in ("IntPtr", "UIntPtr")
                if native:
                    handler = f"NativeInteger/{(8, 6, 12)[index] + (tag & 1):08X}"
                else:
                    handler = f"MathScalar/0000{3-index:02X}{tag:02X}"
                yield token, dict(signed.DECLARATION, task="TASK-026" if native else "TASK-034",
                                  type="System." + owner, name=op, signature=signature,
                                  tokens=token, handler_ids=handler), tag


TARGETS = {token: (row, tag) for token, row, tag in inventory()}
# The small signed Math overloads call this already managed declaration.
SIGN32 = dict(signed.DECLARATION, name="Sign", tokens="0600068C",
              signature="cc=00 arity=0 required=1 (Int32)->Int32",
              before="ORIGINAL", after="ORIGINAL", handler_ids="")


def nested(site, _visit):
    row, tag = TARGETS[site.key]
    member = row["type"] + "::" + row["name"]
    chain = []
    for parent, offset, child, method in children(member, site.key, tag):
        # A valid tree still needs the right overload. Only narrow signed
        # Math.Sign may forward to the pre-existing Int32 implementation.
        caller = TARGETS[parent][0]
        if caller["type"] == "System.Math":
            require(caller["name"] == "Sign" and tag in (4, 6) and child == SIGN32["tokens"],
                    f"wrong narrow Sign forwarding from {parent}")
        else:
            require(child in TARGETS and TARGETS[child][0]["type"] == "System.Math" and
                    TARGETS[child][0]["signature"] == caller["signature"] and
                    TARGETS[child][0]["name"] == caller["name"], f"wrong Math overload for {parent}")
        require(method == "System.Math::" + caller["name"], f"wrong Math target for {parent}")
        chain.append((site.entry, CORE_SHA, parent, offset, child, CORE_SHA, child, method))
    for frame in chain:
        yield (*frame, "enter")
    for frame in reversed(chain):
        yield (*frame, "return")


class IntegerExtrema(Migration):
    def __init__(self):
        super().__init__({key: row for key, (row, _) in TARGETS.items()}, set(),
                         lambda site: len(INPUTS), nested, self.outgoing)
        require(len(TARGETS) == 49 and len(self.sites) == 54, "wrong integer extrema inventory")

    def outgoing(self, token, counts):
        # Attribute each nested edge to its immediate caller, including
        # Math.Sign(SByte/Int16) reached through the primitive wrappers.
        edges = sorted((offset, child, n) for (caller, offset, child), n in self.edges(counts).items()
                       if caller == token)
        return {"outgoing": " ".join(f"{offset}/{child}/{n}" for offset, child, n in edges)}

    def classify(self, table, counts):
        control = [row for row in table if row["module"] == SIGN32["module"]
                   and row["tokens"] == SIGN32["tokens"]]
        require(control == [SIGN32], "wrong Math.Sign(Int32) declaration")
        return super().classify(table, counts)


MIGRATION = IntegerExtrema()


if __name__ == "__main__":
    run(__doc__, MIGRATION, AUDIT, MANAGED, INDEX, OUTPUTS)
