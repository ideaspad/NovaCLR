"""Verify observed Decimal.Clamp paths, including intra-CoreLib branches and software BigMul."""
from collections import Counter, defaultdict
from linked_events import LinkedEvent, LinkedFrame, require
from scale_meta import CORE, CORE_SHA, DEFINITIONS, _IL, _ROOTS, _SITES, _SPECS, _VM, _edge


_THROWS = {"06000693": 27, "06002449": 5}


def _check_sites(token, positions, failed):
    # Locations come from the reviewed handler-free IL, not a host-generated trace.
    if token == "06000653":
        # Check bounds, then short-circuit on low comparison or check the high bound.
        # A failed comparison can also propagate a checked span fault at any prefix.
        allowed = ((2,), (2, 11), (2, 18), (2, 18, 29)) if failed else ((2, 18), (2, 18, 29))
    elif token == "06000473":
        # Right zero, left zero/opposite signs, or both nonzero with the same sign.
        allowed = ((1, 7, 17, 23), (1, 7, 47, 53), (1, 7, 47, 53, 102))
    elif token == "06000474":
        # At most 28 decimal digits. Full nine-digit rounds need no span.
        # A remaining 1..8 digits uses the table once, in the last round.
        prefix = (22, 29, 36, 44)
        pair = (116, 128)
        allowed = []
        for full in range(4):
            body = prefix + pair * full
            if failed:
                allowed.append(body + (86, 96))
            else:
                allowed.extend((body, body + (86, 96) + pair))
    elif token == "06001CD9":
        allowed = ((9,),) if failed else ((22,),)
    elif token == "0600063E":
        # A false capability must still be reported. Never interpret MultiplyNoFlags.
        allowed = ((0, 27),)
    elif token in _THROWS:
        require(failed, "Decimal.Clamp throw helper returned")
        allowed = (tuple(_SITES[token]) + (_THROWS[token],),)
    else:
        allowed = (tuple(_SITES.get(token, ())),)
    require(positions in allowed, f"invalid Decimal.Clamp path {token} {positions}")


def review_scale(root, nested, services, specs, origins, outcomes):
    require(root.row[5] == CORE_SHA and root.row[6] in _ROOTS, "wrong Decimal.Clamp root")
    _review_tree(root, nested, services, specs, origins, outcomes)


def review_scale_direct(root):
    """Apply the same checks to a directly called comparison, wide multiply or I4 indexer."""
    require(root.row[6] in {"060003F1", "060003F3", "0600063E", "06001CD9"} and root.outcome == "return",
            "unexpected direct scale root")
    _review_tree(root, defaultdict(set), Counter(), Counter(), Counter(), Counter())


def _review_tree(root, nested, services, specs, origins, outcomes):
    pending = [root]
    while pending:
        frame = pending.pop()
        entry, _, _, _, _, image, token, name = frame.row
        require(image == CORE_SHA and token in _IL and name == "::".join(DEFINITIONS[token][:2]),
                "wrong Decimal.Clamp IL frame")
        failed = frame.outcome == "unwind"
        outcomes[frame.outcome] += 1
        positions = tuple(int(child.row[3][3:], 16) for child in frame.children)
        _check_sites(token, positions, failed)
        fault = False
        for offset, child in zip(positions, frame.children, strict=True):
            require(not fault, "continued after Decimal.Clamp fault")
            row = child.row
            require(row[:3] == (entry, image, token) and row[5] == image, "wrong Decimal.Clamp caller")
            if offset == _THROWS.get(token):
                require(isinstance(child, LinkedEvent) and child.event == "throw"
                        and row[4] == "00000000" and row[6:] == (token, name), "invalid Decimal.Clamp throw")
                origins[name + "@" + row[3]] += 1
                fault = True
                continue
            target = _SITES[token][offset]
            require(row[4] == _edge(target)[1] and row[6] == target
                    and row[7] == "::".join(DEFINITIONS[target][:2]), "wrong Decimal.Clamp edge or target")
            if target in _SPECS:
                specs[f"{row[7]}<{_SPECS[target][2]}>"] += 1
            if target in _VM:
                require(isinstance(child, LinkedEvent) and child.event == "service",
                        "missing or reclassified Decimal.Clamp service")
                services[row[7]] += 1
            else:
                require(target in _IL and isinstance(child, LinkedFrame), "missing Decimal.Clamp original IL")
                nested[CORE, target].add((entry, CORE, token, row[3]))
                pending.append(child)
                fault = child.outcome == "unwind"
        require(fault == failed, "wrong Decimal.Clamp propagated outcome")

