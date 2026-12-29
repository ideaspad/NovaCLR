"""Verify closed structs constrained by a local, non-generic interface."""

import argparse
import json
from pathlib import Path
import tempfile

from inherited_operators import DOTNET, INPUTS, run

SOURCE = Path(__file__).with_name("closed_struct_defaults.cs.in")
ENTRIES = ("Root", "Derived", "Constructed", "OtherSlot", "Diamond", "Reabstract",
           "PreferImplicit", "PreferExplicit", "PreferUnsigned", "OtherContract", "DefaultRank",
           "ImplicitRank", "ExplicitRank", "TwoBoxes", "Ordinary", "FixedImplicit", "FixedDefault", "Shared", "SeparateState")


def require(ok, detail):
    if not ok:
        raise ValueError(detail)


def generate(folder, source):
    compiler = DOTNET.parent / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    refs = DOTNET.parent / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    build = [DOTNET, compiler, "-nologo", "-langversion:14", "-warnaserror+", "-nostdlib+",
             "-deterministic+", "-optimize+", "-checked-", *["-r:" + str(p) for p in sorted(refs.glob("*.dll"))]]
    run(folder, "build", [*build, "-out:StructDefaults.dll", source])
    runtime = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                                  "framework": {"name": "Microsoft.NETCore.App", "version": "10.0.14"}}}
    (folder / "StructDefaults.runtimeconfig.json").write_text(json.dumps(runtime), encoding="utf-8")
    output, errors = run(folder, "reference", [DOTNET, "StructDefaults.dll"])
    require(not errors, errors)
    rows = {}
    for name, line in zip(ENTRIES, output, strict=True):
        owner, method, *values = line.split("\t")
        require(owner == "Calls" and method == name and len(values) == len(INPUTS)
                and all(-(2**31) <= int(v) < 2**31 for v in values), line)
        rows[name] = line
    sites, errors = run(folder, "sites", [DOTNET, "StructDefaults.dll", "sites"])
    require(not errors, errors)
    return rows, sites


def variants(data, sites):
    il, slots, maps = {}, {}, {}
    for line in sites:
        kind, name, *fields = line.split()
        if kind == "IL":
            il[name] = bytes.fromhex(fields[0])
        elif kind == "SLOT":
            slots[name, fields[0], fields[1]] = int(fields[2])
        else:
            require(kind == "MAP", line)
            position, body, declaration = map(int, fields)
            maps[name, declaration] = (position, body)

    def replace(offset, original, new):
        require(original != new and len(original) == len(new) and data[offset:offset + len(original)] == original,
                f"unexpected input at {offset}")
        return data[:offset] + new + data[offset + len(original):]

    def coded(rid):
        return (rid << 1).to_bytes(2, "little")

    signed = slots["IRoot", "Read", "20010808"]
    unsigned = slots["IRoot", "Read", "20010809"]
    other = slots["IShadow", "Read", "20010808"]
    spare = slots["IRoot", "Spare", "20010808"]
    helper = il["Read"]
    require(data.count(helper) == 1 and helper[3:5] == b"\xfe\x16" and helper[9] == 0x6f
            and il["Rank"][4:6] == b"\xfe\x16" and il["Rank"][-2] == 0x2b
            and il["Snapshots"].count(b"\xfe\x16") == 2, "unexpected constrained call sites")
    # Same signature and name, different interface.
    wrong = replace(data.index(helper) + 10, (0x06000000 | signed).to_bytes(4, "little"),
                    (0x06000000 | other).to_bytes(4, "little"))
    yield "wrong-slot", wrong, "Root", 3, "dispatch: invalid closed value interface", "OtherContract"

    # I4 and U4 share a stack representation. They must retain distinct MethodDefs.
    at, body = maps["Explicit`1", signed]
    _, replacement = maps["Explicit`1", unsigned]
    yield ("wrong-body", replace(at + 2, coded(body), coded(replacement)), "PreferExplicit",
           3, "dispatch: invalid value interface body", "PreferUnsigned")
    at, body = maps["ILeft`1", signed]
    _, replacement = maps["IRight`1", signed]
    yield ("wrong-owner", replace(at + 2, coded(body), coded(replacement)), "Constructed",
           3, "dispatch: invalid closed interface body", "Root")

    # Keep the whole graph. Redirect only the final resolving override.
    for owner, entry, reason in (("IJoin`1", "Diamond", "System.Runtime.AmbiguousImplementationException"),
                                 ("IRestored`1", "Reabstract", "System.EntryPointNotFoundException")):
        at, _ = maps[owner, signed]
        yield owner, replace(at + 4, coded(signed), coded(spare)), entry, 6, reason, "PreferImplicit"


def verify(folder, host, rows, label, data, entries, rejection=None):
    work = folder / label
    work.mkdir()
    (work / "StructDefaults.dll").write_bytes(data)
    cases = "".join(rows[name] + "\n" for name in entries)
    (work / "cases.tsv").write_text(cases, encoding="utf-8", newline="\n")
    output, errors = run(work, "native", [host, "StructDefaults.dll", "cases.tsv"], expected=int(bool(rejection)))
    count = len(INPUTS)
    expected = [f"PASS Calls::{name} {count}" for name in entries[int(bool(rejection)):]]
    faults = count if rejection and rejection[0] == 6 else 0
    expected.append(f"NovaCLR priority methods={len(entries)} rows={count * len(entries)} exceptions={faults}")
    require(output == expected, (label, output, errors))
    if not rejection:
        require(not errors, errors)
        return
    status, reason = rejection
    marks = []
    for n, value in zip(INPUTS, rows[entries[0]].split("\t")[2:], strict=True):
        sentinel = 2147483647 if int(value) == -2147483648 else -2147483648
        marks.append(f"Calls::{entries[0]} input={n} expected={value} actual={sentinel} status={status}")
    require(errors[::2] == marks and len(errors) == 2 * count and
            all(f"IL_0003: {reason} [StructDefaults.dll!Calls.Read]" in line for line in errors[1::2]),
            (label, errors))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", required=True, type=Path)
    parser.add_argument("--source", default=SOURCE, type=Path)
    options = parser.parse_args()
    host = options.native.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="closed-struct-defaults-") as tmp:
        folder = Path(tmp)
        rows, sites = generate(folder, options.source.resolve(strict=True))
        image = (folder / "StructDefaults.dll").read_bytes()
        verify(folder, host, rows, "original", image, ENTRIES)
        count = 0
        for label, data, method, status, reason, recovery in variants(image, sites):
            verify(folder, host, rows, label, data, (method, recovery), (status, reason))
            count += len(INPUTS)
        print(f"PASS closed struct defaults {len(ENTRIES) * len(INPUTS)} comparisons, "
              f"{count} faults, {count} recoveries")


if __name__ == "__main__":
    main()
