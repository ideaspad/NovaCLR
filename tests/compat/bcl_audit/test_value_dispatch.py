"""Reject substitutions in existing scalar, identity and sign dispatch streams, without running hosts."""
import argparse
from pathlib import Path

import decimal_cases as sign
import decimal_identity as identity
import scalar_identity as ordinary
from migration import require


def rows(path):
    return [s.split("\t") for s in path.read_text(encoding="utf-8").splitlines()]


def reject(label, check, trace):
    try:
        check(trace)
    except ValueError as error:
        require("dispatch sequence" in str(error), f"{label}: unexpected rejection {error}")
        print("REJECT", label, error)
    else:
        raise AssertionError("accepted " + label)


def verify(ordinary_dir, identity_dir, sign_dir, phase):
    for index, case in enumerate(("first", "second")):
        sites = {n: s for n, *s in rows(ordinary_dir / case / "sites.tsv")[1:]}
        names = ("Direct", "Pair", "Nested", "Getter", "Item")
        for prefix in ("forward", "reverse"):
            label = prefix + str(index)
            trace = rows(ordinary_dir / (label + ".dispatch.tsv"))
            ordinary.check_dispatch(label, trace, names, sites)

    def scalar_check(trace):
        ordinary.check_dispatch(label, trace, names, sites)

    reject("empty scalar", scalar_check, [])
    require(trace[1][0] == trace[11][0] and trace[1][3] != trace[11][3], "expected two overloads")
    trace[1][3] = trace[11][3]
    reject("other BigMul overload", scalar_check, trace)

    metadata = rows(identity_dir / "metadata.tsv")
    info = {key: s for kind, key, *s in metadata if kind == "site"}
    client = sign.digest(identity_dir / "caller/bin/Release/net10.0/Identity.dll")
    library = sign.digest(identity_dir / "bridge/bin/Release/net10.0/Bridge.dll")
    direct = "legacy" if phase == "baseline" else "managed"
    bridge = "reject" if phase == "baseline" else "managed"
    for group, name, route in [("foreign", "Foreign", bridge), ("mixed", "Mixed", bridge),
                               ("restored", "Mixed", bridge), ("direct", "Direct", direct)]:
        calls = rows(identity_dir / (group + ".dispatch.tsv"))
        events = rows(identity_dir / (group + ".managed.tsv"))
        identity.check_path(name, route, calls, events, info, client, library)

    def identity_check(trace):
        identity.check_path("Direct", direct, trace, events, info, client, library)

    reject("extra linked or legacy pair", identity_check, calls[:4] + calls[2:4] + calls[4:])
    reject("missing GetBits", identity_check, calls[:4] + calls[6:])
    calls[5][3] = sign.TARGETS["DecimalCopySign"][3]
    reject("unexpected CopySign", identity_check, calls)

    sites = {key: s for key, *s in rows(sign_dir / "sites.tsv")}
    methods = {n: key for n, key, _ in sign.entries(False)}
    for label, route, prefix in (("foreign", bridge, "Foreign"),
                                 ("absent", "reject" if phase == "removed" else "legacy", "Direct"),
                                 ("direct", direct, "Direct")):
        names = [n for n in methods if n.startswith(prefix)]
        trace = rows(sign_dir / (label + ".dispatch.tsv"))
        if route == "reject":
            require(not trace, label + " ran before rejection")
        else:
            sign.check_dispatch(trace, names, methods, sites, route)

    def sign_check(trace):
        sign.check_dispatch(trace, names, methods, sites, direct)

    # Replace one complete valid constructor pair by the next input's pair.
    reject("wrong constructor input", sign_check, trace[6:8] + trace[2:])
    reject("swapped methods", sign_check, trace[30:60] + trace[:30] + trace[60:])
    reject("missing CopySign argument", sign_check, trace[:-6] + trace[-4:])
    print("PASS", phase, "scalar orders, identity wrappers and sign call sequences")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for opt in ("ordinary", "identity", "sign"):
        parser.add_argument("--" + opt, type=Path, required=True)
    parser.add_argument("--phase", choices=("baseline", "prefer", "removed"), required=True)
    args = parser.parse_args()
    verify(args.ordinary, args.identity, args.sign, args.phase)
