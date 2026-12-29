"""Verify projected generic constructors, fields, multi-argument calls and retained virtual dispatch."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
NAMES = ("Control", "Override", "Text", "Both", "BaseCall", "Hide", "Direct", "Chain",
         "Repeat", "CrossImage", "Save", "Restore", "Other",
         "Fields", "FieldText", "RootFields", "TwoClosures", "SaveFields", "ReadFields", "LocalFields",
         "TracedFields", "InheritedFields", "MiddleFields",
         "PairRoot", "PairDerived", "PairDirect", "PairForward", "PairReverse", "PairBound",
         "BothReferences", "PairRoute", "PairFields",
         "Triple", "Eight", "SavePair", "ReadPair",
         "DualRoot", "DualOverride", "DualOther", "DualRepeated", "DualDirect", "DualUnary",
         "DualTogether", "DualInherited", "SaveDual", "ReadDual",
         "Exchange", "ExchangeDirect", "ExchangeLayers", "InheritExchange", "RepeatOwner",
         "PartialOwner", "PartialId", "SaveReordered", "RestoreReordered",
         "LocalAnchor", "LocalSlot", "EqualArguments",
         "ContractRoot", "ContractSame", "ContractDerived", "ContractLayers", "ContractHidden",
         "ContractBranches", "ContractConcrete", "ContractIdentity", "ContractMethodOrder",
         "ContractMirror", "ContractTwins", "ContractSlots", "SaveContracts", "RestoreContracts")
INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def reference(work, folder):
    env = {k: v for k, v in os.environ.items() if k.casefold() not in {"lib", "platform"}}

    def call(*args):
        return subprocess.check_output(args, cwd=work, env=env, timeout=300).decode("utf-8").splitlines()

    (work / "global.json").write_text('{"sdk":{"version":"10.0.403","rollForward":"disable"}}', encoding="utf-8")
    require(call("dotnet", "--version") == ["10.0.403"], "SDK changed")
    if folder is None:
        call("dotnet", "build", HERE / "DerivedApp.csproj", "-m:1", "--artifacts-path", work, "-c", "Release")
        folder = work / "bin/DerivedApp/release"
    app = folder / "DerivedApp.dll"
    cmd = ("dotnet", "--fx-version", "10.0.14", app)
    rows = call(*cmd)
    require(rows[0] == "10.0.14" and len(rows) == len(NAMES) + 1, "incomplete .NET 10 reference")
    for name, line in zip(NAMES, rows[1:], strict=True):
        parts = line.split("\t")
        require(len(parts) == 7 and parts[:2] == ["DerivedApp", name], f"bad reference row {line}")
    listing = call(*cmd, "sites")
    (work / "oracle.tsv").write_text("\n".join(rows[1:]) + "\n", encoding="utf-8")
    (work / "sites.txt").write_text("\n".join(listing) + "\n", encoding="utf-8")
    return app, dict(zip(NAMES, rows[1:], strict=True)), listing


def variants(image, listing):
    methods, specs, references, parameters, calls = {}, {}, {}, {}, {}
    for line in listing:
        tag, key, *fields = line.split()
        if tag == "METHOD":
            token, position, flags, signature, body = fields
            methods[key] = (int(token, 16), int(position), int(flags, 16), signature, bytes.fromhex(body))
        elif tag == "PARAM":
            parameters[key] = (int(fields[0]), int(fields[1], 16))
        elif tag == "CALL":
            calls[key] = int(fields[0], 16)
        elif tag == "FIELD":
            references[key] = int(fields[0], 16)
        elif tag in ("LIB", "OWNER"):
            continue
        elif tag == "SPEC":
            specs[int(key, 16)] = (int(fields[0], 16), fields[1])
        else:
            raise ValueError(line)

    def alter(offset, before, after):
        require(before != after and len(before) == len(after), "invalid mutation")
        require(image[offset:offset + len(before)] == before, "unexpected original bytes")
        return image[:offset] + after + image[offset + len(before):]

    def u16(value):
        return value.to_bytes(2, "little")

    def replace_unique(before, after):
        require(image.count(before) == 1, "expected unique method body or signature")
        return alter(image.index(before), before, after)

    def field_operand(key):
        return references[key].to_bytes(4, "little")

    def change_field(method, opcode, old, new):
        body = methods[method][-1]
        source = bytes([opcode]) + field_operand(old)
        target = bytes([opcode]) + field_operand(new)
        require(body.count(source) == 1, f"missing {method} access to {old}")
        return replace_unique(body, body.replace(source, target))

    # The storage width and the spelling of Count are identical. A field of
    # Decision<string> cannot address an instance of Decision<int>.
    changed = change_field("DerivedApp.Fields", 0x7b, "Decision`1.Count.08", "Decision`1.Count.0E")
    yield "wrong_closure", changed, "Fields", 3, "wrong closed field receiver"
    changed = change_field("DerivedApp.Fields", 0x7b, "Ledger`1.Count.08", "Ledger`1.Count.0E")
    yield "wrong_root", changed, "Fields", 3, "invalid field receiver"
    changed = change_field("Decision`1.Choose", 0x7d, "Decision`1.Current.1300", "Decision`1.Start.1300")
    yield "readonly", changed, "Fields", 3, "store to readonly closed field"
    changed = change_field("Decision`1.Choose", 0x7b, "Tally`1.Depth.1300", "Tally`1.bias.1300")
    yield "private_parent", changed, "Fields", 5, "inaccessible generic field"

    # The local parent is called by the leaf, but newobj in an unrelated
    # caller must not inherit the same access.
    _, position, flags, _, _ = methods["Tally`1..ctor"]
    require(flags & 7 == 6, "expected public Tally constructor")
    changed = alter(position, u16(flags), u16((flags & ~7) | 4))
    yield "local_family", changed, "MiddleFields", 5, "requires an accessible closed constructor"

    # Replace Last<int> with Last<string> without changing the callsite.
    integer = methods["DerivedApp.Override"][-1]
    text = methods["DerivedApp.Text"][-1]
    require(integer[0] == text[0] == 0x73, "expected two closed constructors")
    changed = replace_unique(integer, text[:5] + integer[5:])
    yield "receiver", changed, "Override", 3, "operand type mismatch"

    # Swap the closed delegate object, leaving the signature and ldvirtftn unchanged.
    save = methods["DerivedApp.Save"][-1]
    require(save.startswith(integer[:5]), "expected Last<int> delegate receiver")
    changed = replace_unique(save, text[:5] + save[5:])
    yield "listener", changed, "Save", 3, "operand type mismatch"

    # Do not let a fresh slot satisfy a reference to a different virtual declaration.
    _, position, flags, _, _ = methods["Last`1.Choose"]
    require(flags & 0x140 == 0x40, "expected a virtual override")
    changed = alter(position, u16(flags), u16(flags | 0x100))
    yield "slot", changed, "Direct", 3, "invalid derived virtual declaration"
    changed = alter(position, u16(flags), u16(flags | 0x20))
    yield "final", changed, "Chain", 3, "override of final derived method"

    # A constructor cannot jump over its declared parent to initialize the root.
    ctor = methods["Second`1..ctor"][-1]
    root = methods["Last`1..ctor"][-1]
    require(ctor[:2] == root[:2] == b"\x02\x28", "expected direct constructor calls")
    require(image.count(ctor) == 2, "expected two children of Last<T>")
    changed = image.replace(ctor, root)
    yield "constructor", changed, "Chain", 5, "instance generic member"

    # Keep a valid MethodSpec, but substitute !0 for !!0 where the two differ.
    body = methods["Flipped`1.Choose"][-1]
    require(body[-6] == 0x28, "expected direct generic base call")
    _, signature = specs[int.from_bytes(body[-5:-1], "little")]
    require(signature == "0A011E00", "expected a forwarded method parameter")
    changed = replace_unique(bytes.fromhex(signature), bytes.fromhex("0A011300"))
    yield "argument", changed, "BaseCall", 3, "operand type mismatch"

    # Open virtual redispatch in a caller-side override is outside the supported subset.
    changed = replace_unique(body, body[:-6] + b"\x6f" + body[-5:])
    yield "recursive", changed, "BaseCall", 3, "generic variable outside caller scope"

    # Change argument order and one formal index independently. The derived
    # override and its base call share one open MethodSpec across all closures.
    for label, before, after, entry, status, reason in (
        ("pair_order", "0A021E001E01", "0A021E011E00", "PairDerived", 3, "operand type mismatch"),
        ("pair_scope", "0A021E001E01", "0A021E001E02", "PairDerived", 3, "generic variable outside caller scope"),
        ("third_order", "0A031E011E001E02", "0A031E001E011E02", "Triple", 3, "operand type mismatch"),
        ("pair_constraint", "0A020E08", "0A020808", "PairBound", 5, "generic special constraint failed"),
        ("pair_listener", "0A020E08", "0A02080E", "SavePair", 3, "delegate target signature mismatch"),
        ("pair_type", "0A020E08", "0A020E0A", "PairRoot", 5, "unsupported imported method argument"),
    ):
        changed = replace_unique(bytes.fromhex(before), bytes.fromhex(after))
        yield label, changed, entry, status, reason

    # Both arguments satisfy a reference constraint. Moving the flag still
    # changes the declaration contract and must reject the override.
    first, left = parameters["Later`1.Bound.0"]
    second, right = parameters["Later`1.Bound.1"]
    require(left == 4 and right == 0, "expected a class constraint on A alone")
    shifted = bytearray(image)
    shifted[first + 2:first + 4] = u16(right)
    shifted[second + 2:second + 4] = u16(left)
    yield "constraint_position", shifted, "BothReferences", 3, "invalid derived generic override"

    _, position, flags, _, _ = methods["Later`1.Pick"]
    require(flags & 0x140 == 0x40, "expected a generic virtual override")
    changed = alter(position, u16(flags), u16(flags | 0x20))
    yield "pair_final", changed, "PairDerived", 3, "override of final derived method"

    # Both closed declarations have the same first argument and field width.
    # The second argument still belongs to the receiver identity.
    changed = change_field("DerivedApp.DualOverride", 0x7b, "Shelf`2.Current.080E", "Shelf`2.Current.0808")
    yield "dual_leaf", changed, "DualOverride", 3, "wrong closed field receiver"
    changed = change_field("DerivedApp.DualOverride", 0x7b, "Inventory`2.Count.080E", "Inventory`2.Count.0808")
    yield "dual_root", changed, "DualOverride", 3, "invalid field receiver"
    changed = change_field("Shelf`2.Choose", 0x7d, "Shelf`2.Old.13001301", "Shelf`2.Origin.13001301")
    yield "dual_readonly", changed, "DualOverride", 3, "store to readonly closed field"

    # Stock<T,U>.Choose calls its imported base over !1 and !!1.
    body = methods["Stock`2.Choose"][-1]
    require(body[-6] == 0x28, "expected direct generic base call")
    _, signature = specs[int.from_bytes(body[-5:-1], "little")]
    require(signature == "0A0213011E01", "expected class and method argument one")
    changed = replace_unique(bytes.fromhex(signature), bytes.fromhex("0A0213001E01"))
    yield "dual_index", changed, "DualOverride", 3, "operand type mismatch"
    changed = replace_unique(bytes.fromhex(signature), bytes.fromhex("0A0213021E01"))
    yield "dual_outside", changed, "DualOverride", 3, "generic variable outside caller scope"

    _, position, flags, _, _ = methods["Stock`2.Choose"]
    require(flags & 0x140 == 0x40, "expected Stock<T,U> to override a slot")
    changed = alter(position, u16(flags), u16(flags | 0x20))
    yield "dual_final", changed, "DualOverride", 3, "override of final derived method"

    # Keep the MethodSpec arguments, replacing only the declaring closure.
    body = methods["DerivedApp.SaveDual"][-1]
    tokens = [token for token, (_, sig) in specs.items() if sig == "0A020808" and
              b"\xfe\x07" + token.to_bytes(4, "little") in body]
    require(len(tokens) == 2, "expected closed listeners sharing Choose<int,int>")
    sites = sorted((body.index(b"\xfe\x07" + token.to_bytes(4, "little")), token) for token in tokens)
    slot, other = sites[0][0] + 2, sites[1][1].to_bytes(4, "little")
    changed = replace_unique(body, body[:slot] + other + body[slot + 4:])
    yield "dual_listener", changed, "SaveDual", 3, "operand type mismatch"

    # A repeated base has erased U from the base, but not from the leaf.
    changed = change_field("DerivedApp.RepeatOwner", 0x7b, "Repeated`2.Value.080E", "Repeated`2.Value.0808")
    yield "repeat_leaf", changed, "RepeatOwner", 3, "wrong closed field receiver"
    changed = change_field("DerivedApp.SaveReordered", 0x7d, "Repeated`2.Choice.080E", "Repeated`2.Choice.0808")
    yield "repeat_root", changed, "SaveReordered", 3, "wrong closed field receiver"
    changed = change_field("DerivedApp.Exchange", 0x7b, "Inventory`2.Count.080E", "Inventory`2.Count.0E08")
    yield "exchange_root", changed, "Exchange", 3, "invalid field receiver"
    changed = change_field("DerivedApp.LocalAnchor", 0x7b, "Thin`2.Before.080E", "Thin`2.Before.0E08")
    yield "anchor_leaf", changed, "LocalAnchor", 3, "wrong closed field receiver"

    # Neither an intervening sealed override nor a new slot may be bypassed
    # when the edge changes the order or arity of the declaring arguments.
    for label, owner, entry in (("exchange_final", "Exchanged`2", "ExchangeLayers"),
                                ("partial_final", "WithText`1", "PartialOwner")):
        _, position, flags, _, _ = methods[owner + ".Choose"]
        require(flags & 0x140 == 0x40, "expected an ordinary override")
        changed = alter(position, u16(flags), u16(flags | 0x20))
        yield label, changed, entry, 3, "override of final derived method"
    _, position, flags, _, _ = methods["Thin`2.Route"]
    require(flags & 0x140 == 0x40, "expected a projected override")
    changed = alter(position, u16(flags), u16(flags | 0x100))
    yield "anchor_slot", changed, "LocalSlot", 3, "invalid derived virtual declaration"

    # Identical Pick method and delegate signatures, only the implementing
    # branch differs. The third call/ldvirtftn names the first contract again.
    def branch(arguments):
        member = calls["IBranch`2.Pick." + arguments]
        matches = [token for token, spec in specs.items() if spec == (member, "0A020E08")]
        require(len(matches) == 1, "expected a unique branch MethodSpec")
        return matches[0].to_bytes(4, "little")

    left, right = branch("080E"), branch("0E08")
    for label, entry, opcode in (
        ("contract_call", "ContractBranches", b"\x6f"),
        ("contract_pair", "ContractMirror", b"\x6f"),
        ("contract_listener", "SaveContracts", b"\xfe\x07"),
    ):
        body = methods["DerivedApp." + entry][-1]
        require(body.count(opcode + right) == 1 and opcode + left in body, "missing branch pair")
        changed = replace_unique(body, body.replace(opcode + left, opcode + right, 1))
        yield label, changed, entry, 3, "operand type mismatch"

    # A class slot sealed in the intermediate layer is still final when
    # invoked through its interface, including inherited implicit mappings.
    _, position, flags, _, _ = methods["Swapped`2.Map"]
    require(flags & 0x160 == 0x40, "expected ordinary intermediate override")
    changed = alter(position, u16(flags), u16(flags | 0x20))
    yield "contract_final", changed, "ContractLayers", 3, "override of final derived method"
    position, flags = parameters["Swapped`2.Pick.0"]
    require(flags == 4, "expected a reference-constrained override")
    changed = alter(position + 2, u16(flags), u16(0))
    yield "contract_profile", changed, "SaveContracts", 3, "invalid derived generic override"


def check(work, host, app, lib, rows, names, rejection=None):
    work.mkdir()
    cases = work / "cases.tsv"
    cases.write_text("".join(rows[name] + "\n" for name in names), encoding="utf-8", newline="\n")
    trace = work / "trace.tsv"
    proc = subprocess.run([host, "--load", lib, app, cases, trace], cwd=work, timeout=180,
                          capture_output=True, encoding="utf-8", errors="replace")
    (work / "host.log").write_text(proc.stdout + proc.stderr, encoding="utf-8")
    ok = [f"PASS DerivedApp::{name} 5" for name in names[int(bool(rejection)):]]
    ok.append(f"NovaCLR priority methods={len(names)} rows={5 * len(names)} exceptions=0")
    require(proc.returncode == int(bool(rejection)) and proc.stdout.splitlines() == ok,
            f"unexpected host status {work} {proc.stdout} {proc.stderr}")
    if not rejection:
        require(not proc.stderr, proc.stderr)
        return
    status, reason = rejection
    bad = names[0]
    errors = proc.stderr.splitlines()
    require(len(errors) == len(INPUTS) * 2, "failure count")
    for index, (x, expected) in enumerate(zip(INPUTS, rows[bad].split("\t")[2:], strict=True)):
        sentinel = 2147483647 if int(expected) == -2147483648 else -2147483648
        label = f"DerivedApp::{bad} input={x} expected={expected} actual={sentinel} status={status}"
        require(errors[2 * index] == label and reason in errors[2 * index + 1] and
                "IL_" in errors[2 * index + 1], f"unexpected rejection {errors[:2]}")
    lines = trace.read_text(encoding="utf-8-sig").splitlines()
    require(all(line.split("\t")[4] != "DerivedApp::" + bad for line in lines), "rejection reached dispatch")


def verify(work, opts):
    app, rows, listing = reference(work, opts.images.resolve() if opts.images else None)
    # Neither of the concrete Catalog projections is a literal TypeSpec in
    # the caller. Their keys must come from the local inheritance chains.
    catalog = {line.split()[3] for line in listing if line.startswith("OWNER Catalog`2 ")}
    require(catalog == {"0213011300"}, "expected only the open Catalog<Y,X> edge")
    lib = app.with_name("Derived.dll")
    host = opts.plain.resolve()
    check(work / "valid", host, app, lib, rows, NAMES)

    # The loader rejects duplicate GenericParam numbers before opening the
    # trace or running any method. Keep this distinct from verifier failures.
    folder = work / "duplicate_formal"
    folder.mkdir()
    position = int(next(line.split()[2] for line in listing if line.startswith("PARAM Later`1.Bound.1 ")))
    image = bytearray(app.read_bytes())
    require(image[position:position + 2] == bytes((1, 0)), "expected second generic parameter")
    image[position:position + 2] = bytes(2)
    changed = folder / app.name
    changed.write_bytes(image)
    trace = folder / "trace.tsv"
    proc = subprocess.run([host, "--load", lib, changed, work / "oracle.tsv", trace], cwd=folder,
                          timeout=180, capture_output=True, encoding="utf-8", errors="replace")
    (folder / "host.log").write_text(proc.stdout + proc.stderr, encoding="utf-8")
    require(proc.returncode == 1 and not proc.stdout and not trace.exists() and proc.stderr.splitlines() == [
        "load failed status=3 handle=ffffffffffffffff",
        f"  load: file_offset={position}: invalid GenericParam number",
    ], f"unexpected malformed-image result {proc.stdout} {proc.stderr}")

    count = 0
    for name, image, entry, status, reason in variants(app.read_bytes(), listing):
        folder = work / name
        folder.mkdir()
        changed = folder / app.name
        changed.write_bytes(image)
        recovery = "InheritedFields" if name == "local_family" else "Other"
        check(folder / "run", host, changed, lib, rows, (entry, recovery), (status, reason))
        count += 1
    # The library must close its own MethodSpec over U. Substituting the class
    # argument breaks Forward<int> on Router<string> even when the caller is intact.
    folder = work / "foreign"
    folder.mkdir()
    before, after = bytes.fromhex("0A011E00"), bytes.fromhex("0A011300")
    data = lib.read_bytes()
    require(data.count(before) == 1, "expected one forwarded MethodSpec in the dependency")
    changed = folder / lib.name
    changed.write_bytes(data.replace(before, after))
    check(folder / "run", host, app, changed, rows, ("CrossImage", "Other"), (3, "operand type mismatch"))
    count += 1

    before, after = bytes.fromhex("0A021E011E00"), bytes.fromhex("0A021E001E01")
    require(data.count(before) == 1, "expected a reordered MethodSpec in the dependency")
    folder = work / "foreign_pair"
    folder.mkdir()
    changed = folder / lib.name
    changed.write_bytes(data.replace(before, after))
    check(folder / "run", host, app, changed, rows, ("PairReverse", "Other"), (3, "operand type mismatch"))
    count += 1

    # Change only the defining image. Family constructors remain accessible
    # through a verified base call, never through a caller's newobj.
    def change_flags(member, mask, value):
        row = next(line for line in listing if line.startswith(f"LIB {member} "))
        _, _, pos, original = row.split()
        start, old = int(pos), int(original, 16)
        new = (old & ~mask) | value
        require(old != new and data[start:start + 2] == old.to_bytes(2, "little"), "old member flags")
        return data[:start] + new.to_bytes(2, "little") + data[start + 2:]

    for label, image, bad, recovery, reason in (
        ("private_root", change_flags("Ledger`1.Gate", 7, 1), "Fields", "LocalFields",
         "inaccessible imported field"),
        ("family_ctor", change_flags("Ledger`1..ctor", 7, 4), "RootFields", "Fields",
         "inaccessible imported method"),
        ("contract_declaration", change_flags("IBranch`2.Pick.0", 4, 0), "ContractBranches", "Other",
         "constructed interface constraint mismatch"),
        ("contract_access", change_flags("Channel`2.Pick", 7, 1), "ContractHidden", "Other",
         "invalid constructed interface implementation"),
        ("contract_virtual", change_flags("Channel`2.Pick", 0x40, 0), "ContractIdentity", "Other",
         "invalid constructed interface implementation"),
        ("readonly_root", change_flags("Ledger`1.Last", 0x20, 0x20), "RootFields", "Other",
         "store to readonly closed field"),
    ):
        folder = work / label
        folder.mkdir()
        changed = folder / lib.name
        changed.write_bytes(image)
        check(folder / "run", host, app, changed, rows, (bad, recovery), (3, reason))
        count += 1
    print(f"PASS {len(NAMES) * 5} comparisons, {count * 5} rejections, {count * 5} recoveries, 1 load rejection")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--images", type=Path)
    parser.add_argument("--out", type=Path)
    opts = parser.parse_args()
    if opts.out:
        opts.out.mkdir(parents=True)
        verify(opts.out.resolve(), opts)
    else:
        with tempfile.TemporaryDirectory(prefix="generic-derived-") as folder:
            verify(Path(folder), opts)


if __name__ == "__main__":
    main()
