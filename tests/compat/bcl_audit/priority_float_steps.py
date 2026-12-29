"""Replay batch 27 of the fixed .NET 10.0.14 Priority audit on Python 3.11+.

From the checkout root supply --input PRIOR --index BATCH26/declarations.csv
--before CAPTURE26 --after CAPTURE27 --out FRESH. PRIOR holds Priority.dll,
cases.tsv and trace.tsv. Each capture includes both host logs and errors,
audit.tsv and managed.tsv. --verify DIRECTORY checks compact tables only.
Requires float_steps.py and the checkout's Priority site inventory.
Failures exit nonzero without publishing a new directory.
"""
from struct import pack

from float_steps import CONTROLS, INPUTS, STEPS, shape, step_children
from priority_replay import Migration, require, run, signed


# The projected output hashes constrain the tables. Only both full captures
# can establish actual roots and the forwarding paths between declarations.
AUDIT = "c10eb42829dfe0adb2544d3746e199b100f1e71197586eb0023ffa949ea1e1dc"
MANAGED = "72dda8b6160047c445291cec96acd6f1f1c1741628faa8dd5e9751c912494406"
INDEX = "18973299e16456ceb68fa8daf25a55d8f5c830e3c1b10675851e5f9da0b7d86e"
OUTPUTS = {
    "by-task.csv": "ca90c66975aa0525f31d516b4c6d9ee551924ab16b00e5273f1b70c94e722ce4",
    "changes.csv": "05a3a27dbae1e54a6ae86f0716bce57d099192c6145392028287b59feb3a2c8a",
    "declarations.csv": "0b70a667f1d7812633874743826491af8e606f0254e49c08a24ea9630aca39e0",
}


def declaration(key, token, handler):
    owner, name = key.split("_")
    kind = shape(key)[0]
    result = "Boolean" if name == "IsEvenInteger" else kind
    return dict(signed.DECLARATION, type="System." + owner, name=name, tokens=token,
                signature=f"cc=00 arity=0 required=1 ({kind})->{result}",
                handler_ids="MathScalar/" + handler)


def visits(site):
    return len(INPUTS) * (10 if site.key.endswith("_IsEvenInteger") else 1)


def sample(site, visit):
    """Reconstruct argument bits, never return values, for the pinned five inputs."""
    owner, name = site.key.split("_")
    if not name.startswith("Bit"):
        return None
    kind, width, _ = shape(site.key)
    value = INPUTS[visit]
    if owner == kind:
        require(site.entry == f"Math21Cases::{kind}Bounds", "unexpected floating wrapper")
        value = (value & 7) * 0.03125 + 0.125
    else:
        # The repeated Math/MathF MemberRefs use +0 for decrement and -0
        # for increment. Their early returns omit the IsNegative subtree.
        require(site.entry == f"Decimal20Cases::{kind}Next", "unexpected floating step")
        offsets = ("IL_0025", "IL_003B") if width == 32 else ("IL_0029", "IL_0047")
        if site.offset in offsets:
            value = 0.0 if site.offset == offsets[0] else -0.0
        else:
            require(site.offset in ("IL_0004", "IL_0013"), "unknown floating step offset")
    return int.from_bytes(pack("<f" if width == 32 else "<d", value), "little")


def children(site, visit):
    return step_children(site.entry, site.key, sample(site, visit))


def details(key, counts):
    # Count only IL forwarding between migrated declarations. Abs, bit casts
    # and predicates are checked in the tree but do not acquire new identities.
    token = STEPS[key][0]
    moved = {target for target, _ in STEPS.values()}
    links = [(offset, target, n) for (caller, offset, target), n in migration.edges(counts).items()
             if caller == token and target in moved]
    require(len(links) <= 1, "unexpected floating step forwarding")
    offset, target, count = links[0] if links else ("", "", 0)
    return dict(nested_target=target, nested_site=offset, nested_count=str(count))


DECLARATIONS = {key: declaration(key, *pair) for key, pair in (STEPS | CONTROLS).items()}
migration = Migration(DECLARATIONS, CONTROLS, visits, children, details)


if __name__ == "__main__":
    run(__doc__, migration, AUDIT, MANAGED, INDEX, OUTPUTS)
