"""Exercise the concrete List<Int32> value iterator and validate its physical call sites."""
import argparse
from pathlib import Path

from decimal_cases import CORE, IMAGES, INPUTS, digest
from list_add import COLLECTIONS
from migration import require


LIST = "System.Collections.Generic.List`1"
CURSOR = LIST + "+Enumerator::"
OPEN = "0600A46F"
MOVE = "0600A48F"
METHODS = {
    "E": (OPEN, LIST + "::GetEnumerator"),
    "M": (MOVE, CURSOR + "MoveNext"),
    "C": ("0600A490", CURSOR + "get_Current"),
    "D": ("0600A48E", CURSOR + "Dispose"),
}
TOKENS = {token for token, _ in METHODS.values()}
NATIVE = {f"{op:08X}" for op in range(29, 33)}
FACTORY = [(OPEN, "IL_0001", "0A00205C", "0600A48D", event) for event in ("enter", "return")]
VERSION = [
    (MOVE, "IL_001A", "06002495", "06002495", "enter"),
    ("06002495", "IL_0000", "06002240", "06002240", "enter"),
    ("06002240", "IL_0005", "06001F56", "06001F56", "service"),
    ("06002495", "IL_0000", "06002240", "06002240", "return"),
    ("06002495", "IL_0005", "060018C5", "060018C5", "service"),
    ("06002495", "IL_000A", "00000000", "06002495", "throw"),
    (MOVE, "IL_001A", "06002495", "06002495", "unwind"),
]
DEFAULT = [(MOVE, "IL_0013", "00000000", MOVE, "throw")]


def checked_cursors(frames, trace, caller, paths):
    """E/e are virtual/direct GetEnumerator. V/D are constrained/direct Dispose.
    M/C succeed. m and n unwind MoveNext on mutation and a null owner respectively.
    """
    require(not any(r[2] == "100B8" and r[3] in NATIVE for r in trace), "native List cursor replay")
    selected = [f for f in frames if f.row[6] in TOKENS]
    edges = [(trace[i - 1], r) for i, r in enumerate(trace)
             if r[2] in ("20000", "20001") and r[3] in TOKENS]
    expected = [(name, step) for name, path in paths.items() for _ in INPUTS for step in path]
    caller_hash = digest(caller)
    for frame, (site, event), (name, step) in zip(selected, edges, expected, strict=True):
        token, method = METHODS[{"n": "M", "V": "D"}.get(step, step.upper())]
        root, pc, op, operand, owner, body = site
        failed = step in ("m", "n")
        require(root == owner == "Entry::" + name and op == ("6F" if step in "EV" else "28")
                and operand.startswith("0A"), "invalid cursor instruction " + name)
        require(event[1:] == [pc, "20001" if failed else "20000", token, owner, body] and
                frame.row == (root, caller_hash, body, pc, operand, CORE, token, method) and
                frame.outcome == ("unwind" if failed else "return"), "wrong cursor entry " + name)
        nested = list(frame.events())[1:-1]
        require(all(e.row[1] == e.row[5] == CORE for e in nested), "wrong cursor dependency image")
        wanted = {"E": FACTORY, "e": FACTORY, "m": VERSION, "n": DEFAULT}.get(step, [])
        require([(*e.row[2:5], e.row[6], e.event) for e in nested] == wanted,
                "wrong cursor body " + name)
    return [f for f in frames if f.row[6] not in TOKENS]


PATHS = {
    "CopyAndFinish": "ECMMDCCMMMDCC",
    "Changed": "EMmCD",
    "Early": "EMCMCV",
    "Empty": "eMDMC",
    "DefaultCursor": "DnC",
}


def verify(hosts, runtime, out, source):
    from decimal_scale import capture
    from list_add_linked import reference, run

    out.mkdir(parents=True)
    images = {**IMAGES, "System.Collections.dll": COLLECTIONS}
    loads = [runtime / name for name in images]
    require(all(digest(p) == images[p.name] for p in loads), "unexpected framework")
    caller, rows = reference(out, "ListValueCursor", source.read_text(encoding="utf-8"), tuple(PATHS))
    for label, fx in (("forward", loads), ("reverse", loads[::-1])):
        trace, frames = run(hosts, fx, out, caller, label, rows)
        checked_cursors(frames, trace, caller, PATHS)
        require(sum(r[2] == "10079" for r in trace) == 4 * len(INPUTS), "missing cursor collections")
    # The incomplete registration preserves the earlier VM path. The
    # historical exception message differs, so use non-versioned cases.
    legacy = {k: rows[k] for k in ("Empty", "DefaultCursor")}
    trace, frames = run(hosts, [], out, caller, "legacy", legacy)
    require(not frames and sum(r[2] == "100B8" and r[3] in NATIVE for r in trace) ==
            sum(len(PATHS[k]) for k in legacy) * len(INPUTS), "missing legacy cursor operations")
    # An identity-compatible but unapproved implementation must fail before
    # the caller executes even a constructor. Only a private copy is changed.
    altered = out / "System.Private.CoreLib.dll"
    altered.write_bytes((runtime / altered.name).read_bytes() + bytes(1))
    changed = [altered if p.name == altered.name else p for p in loads]
    actual, trace, frames = capture(hosts, changed, out, caller, "altered", ("Empty",), rows)
    details = (out / "altered.priority_plain.log").read_text(encoding="utf-8")
    require(not trace and not frames and all(actual["Empty", x][1] == 5 for x in INPUTS)
            and details.count("unverified list cursor implementation") == len(INPUTS),
            "unverified package reached a cursor")
    print("PASS direct cursor values=25 per order, entries=160 per order, legacy=10, rejected=5")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("ListValueCursor.cs.in"))
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(), args.source.resolve())
