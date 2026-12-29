"""Differential execution of closed defaults with receiver-specific fault and recovery checks."""

import argparse
import os
from pathlib import Path
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)
ENTRIES = ("PlainValue", "EchoValue", "Inherit", "Derived", "Forward", "Single", "Unique", "Reverse",
           "Reabstract", "PreferClass", "PreferExplicit", "UnsignedValue", "Both", "FilledValue",
           "SeparateState", "MixedSlots", "FromType", "FromMethod", "RootForward", "BranchForward",
           "BranchReverse", "Refined", "ClassFirst", "ClassOverride", "ClassHidden", "ClassExplicit",
           "SeparateArguments", "CallerParameter", "MatchOrder", "MatchArity", "ReversePair",
           "PairDiamond", "CheckArgument", "OwnerProjection", "PassiveValue", "AboveValue", "ImplicitValue",
           "ExplicitValue", "SingleDefault", "MappedValue", "ReturnType", "ReturnMethod", "ImplicitMethod",
           "MultipleValue", "ValueOrder", "ValueFields", "ValueDiamond", "ValueWide", "ValueNarrow",
           "ValueFloat", "ValueString", "ValueUnsigned")
FX = "10.0.14"


def require(condition, message):
    if not condition:
        raise ValueError(message)


def run(work, *command, expected=0):
    env = {k: v for k, v in os.environ.items() if k.casefold() not in {"lib", "platform"}}
    proc = subprocess.run(command, cwd=work, capture_output=True, env=env, timeout=300,
                          encoding="utf-8", errors="replace")
    if proc.returncode != expected:
        raise RuntimeError(f"{command} exit {proc.returncode}\n{proc.stdout}\n{proc.stderr}")
    return proc.stdout.splitlines(), proc.stderr.splitlines()


def reference(work, dll):
    if dll is None:
        run(work, "dotnet", "build", HERE / "DefaultApp.csproj", "-c", "Release", "-m:1",
            "--artifacts-path", work, "-p:NuGetAudit=false")
        dll = work / "bin/DefaultApp/release/DefaultApp.dll"
    command = ("dotnet", "--fx-version", FX, dll)
    output, errors = run(work, *command)
    require(not errors and output[0] == FX, f"unexpected .NET reference {errors}")
    rows = {}
    for entry, row in zip(ENTRIES, output[1:], strict=True):
        fields = row.split("\t")
        require(len(fields) == 7 and fields[:2] == ["DefaultApp", entry], row)
        rows[entry] = row
    sites, errors = run(work, *command, "sites")
    require(not errors and sites[0] == FX, f"unexpected metadata listing {errors}")
    return dll, rows, sites[1:]


def mutations(original, sites):
    bodies = {}
    mappings = {}
    specs = {}
    for line in sites:
        fields = line.split()
        if fields[0] == "SPEC":
            _, label, position, index, expression = fields
            blob = int(index).to_bytes(2, "little")
            pos = int(position)
            require(original[pos:pos + 2] == blob, line)
            specs[label] = pos, blob, expression
            continue
        if fields[0] == "BODY":
            bodies[fields[1]] = bytes.fromhex(fields[2])
            continue
        _, owner, slot, offset, body, member, face = fields
        require(fields[0] == "MAP" and body.startswith("06") and member.startswith("0A"), line)
        body_id = (2 * (int(body, 16) & 0xffffff)).to_bytes(2, "little")
        member_id = (2 * (int(member, 16) & 0xffffff) + 1).to_bytes(2, "little")
        pos = int(offset) + 2
        require(original[pos:pos + 4] == body_id + member_id, line)
        mappings[owner, slot] = (pos, body_id, member_id, face)

    def edit(offset, before, after):
        require(len(before) == len(after) and before != after and original[offset:offset + len(before)] == before,
                f"unexpected original bytes at {offset}")
        return original[:offset] + after + original[offset + len(before):]

    # Redirect only the resolving MethodImpl to a different declaration of the
    # same shape. Preserve both competing edges and every other receiver.
    _, _, spare, parent = mappings["IAlternate`1", "Spare"]
    for leaf, method, fault in (("IJoin", "Unique", "System.Runtime.AmbiguousImplementationException"),
                                ("IRestore", "Reabstract", "System.EntryPointNotFoundException")):
        pos, _, member, owner = mappings[leaf + "`1", "Read"]
        require(owner == parent and owner.startswith("1B"), "different projected contract")
        yield leaf, edit(pos + 2, member, spare), method, 6, fault, "PlainValue"
    pos, body, member, _ = mappings["IJoin`1", "Read"]
    _, other, ref, _ = mappings["ILeft`1", "Read"]
    require(ref == member, "incorrect generic MethodImpl edge")
    yield "body-owner", edit(pos, body, other), "Unique", 3, "dispatch: invalid closed interface body", "EchoValue"
    signed, unsigned = bodies["PlainValue"], bodies["UnsignedValue"]
    require(original.count(signed) == 1 and signed[0] == unsigned[0] == 0x73 and
            signed[6] == unsigned[6] == 0x6f and signed[7:11] != unsigned[7:11], "unexpected closed call sites")
    wrong = edit(original.index(signed), signed[:5], unsigned[:5])
    yield "receiver", wrong, "PlainValue", 3, "invalid closed interface receiver", "PreferClass"

    # Exercise the same T and U positions with two distinct generic overloads.
    # A changed MethodImpl cannot be accepted after coalescing both into I4.
    pos, _, decl, owner = mappings["IBranch`1", "Rank"]
    _, _, other, parent = mappings["IReversePair`1", "Rank"]
    require(owner == parent and owner.startswith("1B"), "different overload owners")
    yield ("slot-order", edit(pos + 2, decl, other), "BranchForward", 3,
           "dispatch: invalid closed interface signature", "PlainValue")
    pos, _, decl, owner = mappings["IChoose`1", "Rank"]
    _, _, spare, parent = mappings["IBackup`1", "Spare"]
    require(owner == parent and owner.startswith("1B"), "different fallback owners")
    yield ("pair-diamond", edit(pos + 2, decl, spare), "PairDiamond", 6,
           "System.Runtime.AmbiguousImplementationException", "BranchForward")

    pair = bodies["RootForward"]
    reverse = bodies["BranchReverse"]
    require(original.count(pair) == 1 and pair[0] == 0x73 and pair[-6] == reverse[-6] == 0x6F and
            pair[-2] == reverse[-2] == 0x2B, "unexpected generic call sites")
    start = original.index(pair)
    call = start + len(pair) - 6
    yield ("pair-owner", edit(start, pair[:5], bodies["FromMethod"][:5]), "RootForward", 3,
           "invalid closed generic virtual binding", "FromMethod")
    yield ("pair-order", edit(call + 1, pair[-5:-1], reverse[-5:-1]), "RootForward", 3,
           "operand type mismatch", "FromType")
    yield ("pair-op", edit(call, b"\x6f", b"\x28"), "RootForward", 5,
           "requires a static managed method", "FromType")

    pos, reference, rule = specs["CheckArgument"]
    _, value, replacement = specs["FromMethod"]
    require(rule == "0A010E" and replacement == "0A0108", "unexpected method arguments")
    yield ("constraint", edit(pos, reference, value), "CheckArgument", 5,
           "generic special constraint failed", "FromMethod")

    pos, _, member, owner = mappings["ILevelChoice`1", "Plus"]
    _, _, spare, parent = mappings["IAlternative`1", "Spare"]
    require(owner == parent and owner.startswith("1B"), "different value slot owners")
    yield ("value-diamond", edit(pos + 2, member, spare), "ValueDiamond", 6,
           "System.Runtime.AmbiguousImplementationException", "AboveValue", "DefaultApp.Eval", 4)
    pos, body, member, _ = mappings["Declared`1", "Plus"]
    _, other, ref, _ = mappings["IAbove`1", "Plus"]
    require(ref == member, "wrong declaration for the value implementation")
    yield ("value-body", edit(pos, body, other), "ExplicitValue", 3, "dispatch: invalid value interface body",
           "PassiveValue", "DefaultApp.Eval", 4)

    # The prefix is a variable in the helper, not a fixed caller TypeSpec.
    # Replacing it with Passive<uint> must fail on the ILevel<int> slot.
    helper = bodies["Eval"]
    unsigned = bodies["MultipleValue"]
    require(original.count(helper) == 1 and helper[4:6] == b"\xfe\x16" and helper[10] == 0x6F and
            unsigned[2:4] == b"\xfe\x15" and unsigned[7] == 0x1B, "unexpected value receiver")
    changed = edit(original.index(helper) + 6, helper[6:10], unsigned[4:8])
    yield ("value-closed", changed, "PassiveValue", 3, "dispatch: missing value interface",
           "ReturnType", "DefaultApp.Eval", 4)

    # Keep the field token, but change a read through the borrowed receiver to
    # a write of the same I4 slot. The stack remains balanced and type-correct.
    key = "Offset`1.Plus"
    getter = bodies[key]
    require(original.count(getter) == 1 and len(getter) == 9 and getter[:3] == b"\x04\x02\x7b" and
            getter[-2:] == b"\x58\x2a", "unexpected value reader")
    setter = b"\x02\x04\x7d" + getter[3:7] + b"\x04\x2a"
    yield ("value-readonly", edit(original.index(getter), getter, setter), "ValueFields", 3,
           "store through readonly closed value receiver", "ImplicitValue", key, 2)


def execute(directory, native, image, rows, entries, rejection=None):
    directory.mkdir()
    cases = directory / "cases.tsv"
    cases.write_text("".join(rows[name] + "\n" for name in entries), encoding="utf-8", newline="\n")
    dll = directory / "DefaultApp.dll"
    dll.write_bytes(image)
    output, errors = run(directory, native, dll, cases, "trace.tsv", expected=int(bool(rejection)))
    expected = [f"PASS DefaultApp::{name} 5" for name in entries[int(bool(rejection)):]]
    faults = len(INPUTS) if rejection and rejection[0] == 6 else 0
    expected.append(f"NovaCLR priority methods={len(entries)} rows={len(entries) * 5} exceptions={faults}")
    require(output == expected, f"unexpected results {entries} {output} {errors}")
    if not rejection:
        require(not errors, str(errors))
        return
    status, reason, location, offset = rejection
    name = entries[0]
    marks = []
    for value, result in zip(INPUTS, rows[name].split("\t")[2:], strict=True):
        sentinel = 2147483647 if int(result) == -2147483648 else -2147483648
        marks.append(f"DefaultApp::{name} input={value} expected={result} actual={sentinel} status={status}")
    require(len(errors) == 10 and errors[::2] == marks and
            all(f"IL_{offset:04X}: {reason} [DefaultApp.dll!{location}]" in line for line in errors[1::2]),
            f"unexpected fault {entries} {errors}")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--dll", type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="closed-default-") as path:
        work = Path(path)
        dll, rows, sites = reference(work, args.dll.resolve() if args.dll else None)
        data = dll.read_bytes()
        host = args.native.resolve()
        execute(work / "original", host, data, rows, ENTRIES)
        count = 0
        for label, mutant, entry, status, reason, recover, *site in mutations(data, sites):
            if site:
                location, offset = site
            else:
                location = f"DefaultApp.{entry}"
                body = next(bytes.fromhex(line.split()[2]) for line in sites if line.startswith(f"BODY {entry} "))
                offset = len(body) - 6 if body[-2] == 0x2B else 6
                require(body[offset] == 0x6F, f"unexpected callvirt location in {entry}")
            execute(work / label, host, mutant, rows, (entry, recover), (status, reason, location, offset))
            count += len(INPUTS)
        print(f"PASS closed defaults {len(ENTRIES) * 5} comparisons, {count} faults, {count} recoveries")


if __name__ == "__main__":
    main()
