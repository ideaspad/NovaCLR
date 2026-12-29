"""Verify nested calls inside default interface implementations on closed structs and classes."""

import argparse
import json
from pathlib import Path
import shutil
import subprocess
import tempfile

from inherited_operators import DOTNET, INPUTS, run

SOURCE = Path(__file__).with_name("nested_default_calls.cs.in")
ENTRIES = (
    "Implicit", "Explicit", "Again", "Different", "Default", "Branch", "Diamond", "Reabstract", "Bypass",
    "First", "Second", "SameBox", "Generic", "ExplicitGeneric", "OtherGuard", "MixedClassCounter",
    "Contract", "Wide", "OrdinaryGeneric", "DerivedStructFace", "FixedStructFace", "GenericToPlainStruct",
    "ClassDefault", "ClassImplicit", "ClassExplicit", "ClassBranch", "ClassDiamond", "ClassReabstract",
    "ClassBypass", "ClassDual", "ClassDerivedFace", "ClassFixedFace", "ClassGenericToPlain",
    "ClassGenericMethod", "ClassOtherGuard", "ClassCoexistStore", "Mixed", "Local",
)
RUNTIME_CONFIG = json.dumps({
    "runtimeOptions": {
        "tfm": "net10.0",
        "rollForward": "Disable",
        "framework": {"name": "Microsoft.NETCore.App", "version": "10.0.14"},
    }
})


def require(ok, detail):
    if not ok:
        raise ValueError(detail)


def generate(folder, source):
    compiler = DOTNET.parent / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    refs = DOTNET.parent / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    build = [DOTNET, compiler, "-nologo", "-langversion:14", "-warnaserror+", "-nostdlib+",
             "-deterministic+", "-optimize+", "-checked-", *["-r:" + str(p) for p in sorted(refs.glob("*.dll"))]]
    run(folder, "build", [*build, "-out:NestedCalls.dll", source])
    (folder / "NestedCalls.runtimeconfig.json").write_text(RUNTIME_CONFIG, encoding="utf-8")
    output, errors = run(folder, "reference", [DOTNET, "NestedCalls.dll"])
    require(not errors, errors)
    rows = {}
    for name, line in zip(ENTRIES, output, strict=True):
        owner, method, *values = line.split("\t")
        require(owner == "NestedCalls" and method == name and len(values) == len(INPUTS)
                and all(-(2**31) <= int(v) < 2**31 for v in values), line)
        rows[name] = line
    sites, errors = run(folder, "sites", [DOTNET, "NestedCalls.dll", "sites"])
    require(not errors, errors)
    return rows, sites


def variants(data, sites):
    il, slots, mapdefs, maprefs = {}, {}, {}, {}
    for line in sites:
        fields = line.split()
        kind = fields[0]
        if kind == "IL":
            il[fields[1]] = bytes.fromhex(fields[2])
        elif kind == "SLOT":
            slots[fields[1], fields[2]] = int(fields[3])
        elif kind == "MAPDEF":
            owner, pos, body, decl = fields[1], int(fields[2]), int(fields[3]), int(fields[4])
            mapdefs[owner, decl] = (pos, body)
        elif kind == "MAPREF":
            owner, name, pos, body, decl = fields[1], fields[2], int(fields[3]), int(fields[4], 16), int(fields[5], 16)
            maprefs[owner, name] = (pos, body, decl)
        else:
            raise ValueError(line)

    def replace(offset, original, new):
        require(original != new and len(original) == len(new) and data[offset:offset + len(original)] == original,
                f"unexpected bytes at {offset}")
        return data[:offset] + new + data[offset + len(original):]

    def coded_def(rid):
        return (rid << 1).to_bytes(2, "little")

    def coded_ref(token):
        require((token >> 24) == 10, hex(token))
        return (((token & 0xffffff) << 1) | 1).to_bytes(2, "little")

    signed_add = slots["Add", "20010808"]
    unsigned_add = slots["Add", "20010809"]
    spare_counter = slots["Spare", "20010808"]

    # 1-2. Nested diamond ambiguity & reabstraction on closed structs (runtime fault + bypass + recovery).
    for owner, entry, fault, recovery in (
        ("IJoin`1", "Diamond", "System.Runtime.AmbiguousImplementationException", "Implicit"),
        ("IRestore`1", "Reabstract", "System.EntryPointNotFoundException", "Explicit"),
    ):
        pos, _ = mapdefs[owner, signed_add]
        mutant = replace(pos + 4, coded_def(signed_add), coded_def(spare_counter))
        yield (f"struct-{owner}", mutant, (entry, "Bypass", recovery),
               (6, fault, "NestedCalls.dll!ICounter.Twice", 2), True)

    # 3-4. Nested diamond ambiguity & reabstraction on closed classes (runtime fault + bypass + recovery).
    _, _, box_spare = maprefs["IBoxBackup`1", "Spare"]
    for owner, entry, fault, recovery in (
        ("IBoxJoin`1", "ClassDiamond", "System.Runtime.AmbiguousImplementationException", "ClassDefault"),
        ("IBoxRestore`1", "ClassReabstract", "System.EntryPointNotFoundException", "ClassImplicit"),
    ):
        pos, _, decl = maprefs[owner, "Read"]
        mutant = replace(pos + 4, coded_ref(decl), coded_ref(box_spare))
        yield (f"class-{owner}", mutant, (entry, "ClassBypass", recovery),
               (6, fault, "NestedCalls.dll!IBox`1.Twice", 2), True)

    # 5. Direct constrained call must remain readonly while boxed callbacks stay writable.
    # Replace Increment`1.Read: ldarg.0; ldfld Value; ldc.i4.1; add; ret (02 7B <tok> 17 58 2A)
    # with a write to Value:    ldarg.0; ldc.i4.1; stfld Value; ldc.i4.1; ret (02 17 7D <tok> 17 2A)
    read_il = il["Increment`1.Read"]
    require(data.count(read_il) == 1 and len(read_il) == 9 and read_il[:2] == b"\x02\x7b"
            and read_il[6:] == b"\x17\x58\x2a", f"unexpected Increment.Read IL: {read_il.hex()}")
    field_tok = read_il[2:6]
    mutating_read = b"\x02\x17\x7d" + field_tok + b"\x17\x2a"
    yield ("readonly-direct", replace(data.index(read_il), read_il, mutating_read),
           ("First", "Local"),
           (3, "store through readonly closed value receiver", "NestedCalls.dll!Increment`1.Read", 2),
           "Implicit")

    # 6. Boxed interface callback requires `this`, never another ICounter parameter.
    # TakeOther(ICounter other, int n) => this.Add(n): 02 04 6F <tok> 2A -> 03 04 6F <tok> 2A
    take_il = il["ICounter.TakeOther"]
    require(data.count(take_il) == 1 and len(take_il) == 8 and take_il[:3] == b"\x02\x04\x6f"
            and take_il[-1] == 0x2a, f"unexpected TakeOther IL: {take_il.hex()}")
    bad_receiver_il = b"\x03" + take_il[1:]
    yield ("boxed-not-this", replace(data.index(take_il), take_il, bad_receiver_il),
           ("OtherGuard", "Local"),
           (3, "boxed interface callback requires this", "NestedCalls.dll!ICounter.TakeOther", 2), False)

    # 7. Wrong overload MethodImpl on closed struct (I4 vs U4 share stack slot).
    pos, body_signed = mapdefs["Decrement`1", signed_add]
    _, body_unsigned = mapdefs["Decrement`1", unsigned_add]
    yield ("wrong-body-sig", replace(pos + 2, coded_def(body_signed), coded_def(body_unsigned)),
           ("Explicit", "Implicit"),
           (3, "dispatch: invalid value interface body", "NestedCalls.dll!ICounter.Twice", 2), False)

    # 8. Cross-closure boxed struct refusal: patch IStore<T>.Store callvirt IStore<!0>::Put -> IStore<uint>::Put.
    store_il = il["IStore`1.Store"]
    uint_store_il = il["NestedCalls.WitnessUintStoreFace"]
    require(data.count(store_il) == 1 and store_il[:3] == b"\x02\x03\x6f", f"unexpected Store IL: {store_il.hex()}")
    idx_u_store = uint_store_il.index(b"\x6f")
    uint_put_tok = uint_store_il[idx_u_store + 1:idx_u_store + 5]
    require(uint_put_tok[3] == 0x0a and uint_put_tok != store_il[3:7], "unexpected uint Put token")
    yield ("cross-closure-struct", replace(data.index(store_il) + 3, store_il[3:7], uint_put_tok),
           ("Contract", "Local"),
           (3, "dispatch: invalid boxed interface scope", "NestedCalls.dll!IStore`1.Store", 2), False)

    # 9. Cross-closure closed class refusal: patch IBox<T>.Twice callvirt IBox<!0>::Read -> IBox<uint>::Read.
    box_twice_il = il["IBox`1.Twice"]
    uint_box_il = il["NestedCalls.WitnessUintBox"]
    require(data.count(box_twice_il) == 1 and box_twice_il[:3] == b"\x02\x03\x6f",
            f"unexpected IBox.Twice IL: {box_twice_il.hex()}")
    idx_u_box = uint_box_il.index(b"\x6f")
    uint_read_tok = uint_box_il[idx_u_box + 1:idx_u_box + 5]
    require(uint_read_tok[3] == 0x0a and uint_read_tok != box_twice_il[3:7], "unexpected uint Read token")
    yield ("cross-closure-class", replace(data.index(box_twice_il) + 3, box_twice_il[3:7], uint_read_tok),
           ("ClassDefault", "Local"),
           (3, "invalid closed interface receiver", "NestedCalls.dll!IBox`1.Twice", 2), False)

    # 10. Closed class default callback requires `this`, never an unrelated object parameter.
    box_other_il = il["IBox`1.TakeOther"]
    require(data.count(box_other_il) == 1 and len(box_other_il) == 8 and box_other_il[:3] == b"\x02\x04\x6f"
            and box_other_il[-1] == 0x2a, f"unexpected IBox.TakeOther IL: {box_other_il.hex()}")
    yield ("class-not-this", replace(data.index(box_other_il), box_other_il, b"\x03" + box_other_il[1:]),
           ("ClassOtherGuard", "Local"),
           (3, "invalid closed interface receiver", "NestedCalls.dll!IBox`1.TakeOther", 2), False)

    # 11. Direct `call` instead of `callvirt` inside closed class default interface body is rejected.
    yield ("class-direct-call", replace(data.index(box_twice_il) + 2, b"\x6f", b"\x28"),
           ("ClassDefault", "Local"),
           (5, "requires a static managed method", "NestedCalls.dll!IBox`1.Twice", 2), False)

    # 12. Cross-closure generic virtual method refusal inside closed class default body.
    box_probe_il = il["IBox`1.Probe"]
    uint_rank_il = il["NestedCalls.WitnessUintBoxRank"]
    require(data.count(box_probe_il) == 1 and box_probe_il[:5] == b"\x02\x03\x04\x05\x6f"
            and box_probe_il[8] == 0x2b, f"unexpected IBox.Probe IL: {box_probe_il.hex()}")
    idx_u_rank = uint_rank_il.index(b"\x6f")
    uint_rank_tok = uint_rank_il[idx_u_rank + 1:idx_u_rank + 5]
    require(uint_rank_tok[3] == 0x2b and uint_rank_tok != box_probe_il[5:9], "unexpected uint Rank token")
    yield ("class-generic-cross-closure", replace(data.index(box_probe_il) + 5, box_probe_il[5:9], uint_rank_tok),
           ("ClassGenericMethod", "Local"),
           (3, "invalid closed generic virtual binding", "NestedCalls.dll!IBox`1.Probe", 4), False)


def check_audit_raw(raw_path):
    lines = raw_path.read_text(encoding="utf-8").splitlines()
    require(len(lines) > 0, "empty bcl_audit_host raw trace")
    seen = set()
    for line in lines:
        fields = line.split("\t")
        require(len(fields) == 6, line)
        caller, _, op, _, _, _ = fields
        if op == "6F":
            seen.add(caller)
    required_nested = {
        "ICounter::Twice", "ICounter::Relay", "ICounter::Select", "ICounter::Probe",
        "ICounter::Same", "IStore`1::Store", "IDerivedStore`1::Wrap", "IFixedStore::FixedWrap",
        "IHybrid`1::Cross", "IBox`1::Twice", "IBox`1::Relay", "IBox`1::Same",
        "IBox`1::Probe", "IBoxDerived`1::Wrap", "IBoxFixed::FixedWrap",
    }
    missing = required_nested - seen
    require(not missing, f"missing nested callvirt sites in audit trace: {sorted(missing)}")


def execute(folder, mode, host, rows, label, data, entries, rejection=None):
    work = folder / f"{label}-{mode}"
    work.mkdir()
    (work / "NestedCalls.dll").write_bytes(data)
    cases = "".join(rows[name] + "\n" for name in entries)
    (work / "cases.tsv").write_text(cases, encoding="utf-8", newline="\n")
    extra = ["raw.tsv", "managed.tsv"] if mode == "audit" else []
    output, errors = run(work, f"native-{mode}", [host, "NestedCalls.dll", "cases.tsv", *extra],
                         expected=int(bool(rejection)))
    count = len(INPUTS)
    expected = [f"PASS NestedCalls::{name} {count}" for name in entries[int(bool(rejection)):]]
    faults = count if rejection and rejection[0] == 6 else 0
    expected.append(f"NovaCLR priority methods={len(entries)} rows={count * len(entries)} exceptions={faults}")
    require(output == expected, (label, mode, output, errors))
    if not rejection:
        require(not errors, (label, mode, errors))
        if mode == "audit" and label == "original":
            check_audit_raw(work / "raw.tsv")
        return
    status, reason, location, il_offset = rejection
    marks = []
    for n, value in zip(INPUTS, rows[entries[0]].split("\t")[2:], strict=True):
        sentinel = 2147483647 if int(value) == -2147483648 else -2147483648
        marks.append(f"NestedCalls::{entries[0]} input={n} expected={value} actual={sentinel} status={status}")
    marker = f"IL_{il_offset:04X}: {reason} [{location}]"
    require(errors[::2] == marks and len(errors) == 2 * count and
            all(marker in line for line in errors[1::2]),
            (label, mode, marker, errors))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", required=True, type=Path)
    parser.add_argument("--audit", type=Path)
    parser.add_argument("--source", default=SOURCE, type=Path)
    options = parser.parse_args()
    hosts = {"plain": options.plain.resolve(strict=True)}
    if options.audit:
        hosts["audit"] = options.audit.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="nested-default-calls-") as tmp:
        folder = Path(tmp)
        rows, sites = generate(folder, options.source.resolve(strict=True))
        image = (folder / "NestedCalls.dll").read_bytes()
        for mode, host in hosts.items():
            execute(folder, mode, host, rows, "original", image, ENTRIES)
        fault_count = 0
        recovery_count = 0
        for label, data, entries, rejection, check_dotnet in variants(image, sites):
            if check_dotnet is True:
                ref_dir = folder / f"{label}-dotnet"
                ref_dir.mkdir()
                (ref_dir / "NestedCalls.dll").write_bytes(data)
                (ref_dir / "NestedCalls.runtimeconfig.json").write_text(RUNTIME_CONFIG, encoding="utf-8")
                actual, errs = run(ref_dir, "dotnet-fault", [DOTNET, "NestedCalls.dll", entries[0]])
                require(not errs and actual == [rejection[1]], (label, actual, errs))
            elif isinstance(check_dotnet, str):
                # Also verify the boxed callback path executes and matches .NET 10.0.14 on the mutated image.
                ref_dir = folder / f"{label}-dotnet"
                ref_dir.mkdir()
                (ref_dir / "NestedCalls.dll").write_bytes(data)
                (ref_dir / "NestedCalls.runtimeconfig.json").write_text(RUNTIME_CONFIG, encoding="utf-8")
                mut_out, mut_err = run(ref_dir, "dotnet-mutated", [DOTNET, "NestedCalls.dll"])
                require(not mut_err, mut_err)
                mut_rows = {line.split("\t")[1]: line for line in mut_out}
                for mode, host in hosts.items():
                    execute(folder, mode, host, mut_rows, f"{label}-boxed", data, (check_dotnet,))
            for mode, host in hosts.items():
                execute(folder, mode, host, rows, label, data, entries, rejection)
            fault_count += len(INPUTS)
            recovery_count += len(INPUTS) * (len(entries) - 1)
        print(f"PASS nested default calls ({','.join(hosts)}) per host "
              f"{len(ENTRIES) * len(INPUTS)} comparisons, {fault_count} faults/refusals, "
              f"{recovery_count} recoveries")


if __name__ == "__main__":
    main()
