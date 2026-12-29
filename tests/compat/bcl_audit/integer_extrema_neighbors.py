"""Replay the frozen MinMax caller before and after integer Min/Max migration.

python -B tests/compat/bcl_audit/integer_extrema_neighbors.py --runtime FX --out NEW
    --baseline OLD --prefer LINKED --removed FINAL
Use the post-floating-Min/Max hosts for all phases. Keep minmax_cases.py
unchanged because nested_origin verifies its historical SHA-256.
"""
import argparse
from pathlib import Path

from decimal_cases import CORE, INPUTS, answers, digest, invoke
import minmax_cases as history
from migration import require
from scalar_cases import framework


CHANGED = {
    "I_Byte_Min": ("06000671", "00000205"),
    "I_Byte_Max": ("06000663", "00000305"),
    "I_Long_Min": ("06000676", "0000020A"),
    "I_Long_Max": ("06000668", "0000030A"),
}


def expected(rows, specs, sites, hashes, linked):
    dispatch, managed = [], []
    for name in rows:
        entry = "Entry::" + name
        original, events = history.expected([name], "managed", specs, sites, hashes)
        if name in CHANGED:
            token, legacy = CHANGED[name]
            (caller, site, operand, method, member, sig), = sites[entry]
            require((method, member, sig) == (token, "System.Math::" + name[-3:], "0002" + legacy[-2:] * 3),
                    "wrong control signature " + name)
            call = [entry, site, "28", operand, entry, caller]
            native = [entry, site, "100E5", legacy, entry, caller]
            require(original == [call, native] * len(INPUTS) and not events, "historical route changed " + name)
            if linked:
                original = [call, [member, site, "20000", token, entry, caller]] * len(INPUTS)
                frame = [entry, hashes[0], caller, site, operand, CORE, token, member]
                events = [frame + ["enter"], frame + ["return"]] * len(INPUTS)
        dispatch.extend(original)
        managed.extend(events)
    return dispatch, managed


def run(options):
    out = options.out.resolve()
    out.mkdir(parents=True)
    fx = framework(options.runtime.resolve())
    dlls, specs, sites, rows = history.prepare(out)
    history.bits(out, specs, rows)
    require(len(rows) == 148 and set(CHANGED) <= rows.keys(), "MinMax inventory")
    hashes = [digest(dll) for dll in dlls]
    caller, bridge, leaf = dlls
    builds = {name: getattr(options, name).resolve() for name in ("baseline", "prefer", "removed")}
    inputs = [Path(__file__), Path(history.__file__), *dlls, *fx, out / "sites.tsv", out / "oracle.tsv"]
    inputs.extend(path / host for path in builds.values() for host in ("priority_plain.exe", "bcl_audit_host.exe"))
    pins = {p: digest(p) for p in inputs}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p}\n" for p, h in pins.items()), encoding="utf-8")
    summary = ["phase\trows\tdispatch\tmanaged"]
    for phase, hosts in builds.items():
        values, dispatch, path = invoke(hosts, out, phase, [*fx, bridge, leaf], caller, rows)
        for name, wanted in rows.items():
            require([values[name, x] for x in INPUTS] == answers(name, wanted, "managed"),
                    phase + " wrong value " + name)
        reference, managed = expected(rows, specs, sites, hashes, phase != "baseline")
        require(dispatch == reference, phase + " wrong MinMax dispatch")
        require([s.split("\t") for s in path.read_text().splitlines()] == managed, phase + " wrong MinMax calls")
        summary.append(f"{phase}\t{len(values)}\t{len(dispatch)}\t{len(managed)}")
        print("PASS", summary[-1], flush=True)
    require(all(digest(p) == h for p, h in pins.items()), "input drift")
    (out / "summary.tsv").write_text("\n".join(summary) + "\n", encoding="ascii")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("runtime", "out", "baseline", "prefer", "removed"):
        parser.add_argument("--" + key, type=Path, required=True)
    run(parser.parse_args())
