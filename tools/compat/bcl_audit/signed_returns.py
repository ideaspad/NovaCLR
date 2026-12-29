"""Direct signed floating-point roots in the reviewed phase 7 Priority.dll only."""
import csv
from functools import lru_cache

from linked_events import require
from mixed_returns import DEFINITIONS, NESTED_ONLY
from paths import ROOT, digest


# Keep these declarations nested-only in the historical bcl-mixed review. The
# MemberRefs below belong to one caller PE and are never runtime routing rules.
ROOTS = NESTED_ONLY
PRIORITY = "c024e216bd3dc56da2ff72e0b3be0b71fa6f367485f1f0c565cc342ab7153fc0"
SITES = "ac7bd97c28f51a9a451bcc0b860579723fc031409c405fca745a5c630acfc068"
RUNTIME = "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a"


@lru_cache(maxsize=1)
def _reviewed_sites(path, actual_sha):
    """Resolve the four full signatures at each observed external call site."""
    import priority

    require(actual_sha == SITES, "wrong signed priority sites")
    bindings = {priority.binding(RUNTIME, *DEFINITIONS[token][:3], ""): token for token in ROOTS}
    sites = {}
    with path.open(encoding="utf-8", newline="") as stream:
        for row in csv.DictReader(stream):
            target = bindings.get(row["binding"])
            if target:
                key = row["entry"], row["method"], row["site"]
                require(row["opcode"] == "28" and row["token"].startswith("0A") and key not in sites,
                        "ambiguous signed priority site")
                sites[key] = row["token"], target
    require(len(sites) == 372 and {target for _, target in sites.values()} == ROOTS,
            "incomplete signed priority sites")
    return sites, {raw for raw, _ in sites.values()}


def check_dispatch(priority_sha, dispatch, unwinds):
    """Bind both directions. Replacing the entire trace by a valid unsigned
    conversion must still fail at the original signed MemberRef.
    """
    require(priority_sha == PRIORITY, "wrong signed priority image")
    path = ROOT / "tests/compat/coverage/priority-sites.csv"
    sites, refs = _reviewed_sites(path, digest(path))
    for events in (dispatch, unwinds):
        for (entry, caller, site, raw, token, name), count in events.items():
            expected = sites.get((entry, caller, site))
            if expected is not None or raw in refs or token in ROOTS:
                require(expected == (raw, token) and token in ROOTS and count > 0 and events is dispatch
                        and name == "::".join(DEFINITIONS[token][:2]), "wrong signed priority site")
