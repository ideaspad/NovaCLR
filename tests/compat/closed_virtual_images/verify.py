"""Exercise a local generic override of a type projected from a separate assembly."""

import argparse
import os
from pathlib import Path
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
ENTRIES = ("Declaration", "Override", "Overload", "NewSlot", "TextOwner", "TextMethod",
           "DirectFirst", "VirtualFirst", "BothOwners", "Address", "HiddenAddress", "AddressOverload",
           "AddressBeforeCall", "CallBeforeAddress", "Identity", "Save", "Restore")
INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)
FX = "10.0.14"


def require(value, message):
    if not value:
        raise ValueError(message)


def run(work, *command, expected=0):
    env = {k: v for k, v in os.environ.items() if k.casefold() not in {"lib", "platform"}}
    env.update(DOTNET_CLI_UI_LANGUAGE="en")
    proc = subprocess.run(command, cwd=work, capture_output=True, env=env, timeout=300,
                          encoding="utf-8", errors="replace")
    if proc.returncode != expected:
        raise RuntimeError(f"{command} exit {proc.returncode}\n{proc.stdout}\n{proc.stderr}")
    return proc.stdout.splitlines(), proc.stderr.splitlines()


def reference(work, folder):
    require(run(work, "dotnet", "--version")[0] == ["10.0.403"], "SDK changed")
    if folder is None:
        run(work, "dotnet", "build", HERE / "SelectorApp.csproj", "-m:1", "--artifacts-path", work,
            "-c", "Release", "-p:NuGetAudit=false")
        folder = work / "bin/SelectorApp/release"
    client = folder / "SelectorApp.dll"
    command = ("dotnet", "--fx-version", FX, client)
    lines, errors = run(work, *command)
    require(not errors and lines[0] == FX, f"unexpected .NET reference {lines} {errors}")
    require(len(lines) == len(ENTRIES) + 1, "missing reference entries")
    rows = {}
    for entry, line in zip(ENTRIES, lines[1:], strict=True):
        fields = line.split("\t")
        require(len(fields) == 7 and fields[:2] == ["SelectorApp", entry], f"unexpected row {line}")
        rows[entry] = line
    sites, errors = run(work, *command, "sites")
    require(not errors, f"unexpected site diagnostics {errors}")
    return client, rows, sites


def mutations(client, sites):
    """Use only the pristine image for reflection. Check metadata and original bytes before every edit."""
    bodies, params, specs = {}, {}, {}
    for line in sites:
        fields = line.split()
        if fields[0] == "BODY":
            bodies[fields[1]] = bytes.fromhex(fields[2])
        elif fields[0] == "PARAM":
            params[fields[3]] = (int(fields[1]), int(fields[2]))
        elif fields[0] == "SPEC":
            _, token, member, owner, arg, signature = fields
            require(member.startswith("0A") and token.startswith("2B"), f"expected MethodSpec {line}")
            specs[owner, arg, signature] = (int(token, 16).to_bytes(4, "little"), member)
        else:
            raise ValueError(line)

    first = "3001031E0013001E001E00"
    second = "3001031E001E0013001E00"
    token, member = specs["Int32", "Int32", first]
    text, text_member = specs["Int32", "String", first]
    require(text_member == member and text != token and len(specs) == 6, "different method arguments lost")
    require(specs["Int32", "Int32", second][1] != member, "overloads must resolve separately")
    require(specs["String", "Int32", first][1] != member, "different owners share a MemberRef")
    direct, virtual = b"\x28" + token, b"\x6f" + token
    for name, before, after in (("DirectFirst", direct, virtual), ("VirtualFirst", virtual, direct)):
        body = bodies["Right." + name]
        require(body.count(before) == body.count(after) == 1 and body.index(before) < body.index(after),
                f"{name} must use the same MethodSpec in both orders")
    pointer = b"\xfe\x07" + text
    address = bodies["SelectorApp.Address"]
    require(address.count(pointer) == 1 and pointer in bodies["SelectorApp.HiddenAddress"],
            "missing original virtual MethodSpec")
    require(b"\xfe\x06" + text in bodies["Right.BaseAddress"], "missing direct address of the same declaration")
    alternate = specs["Int32", "String", second][0]
    overload = bodies["SelectorApp.AddressOverload"]
    require(pointer in overload and b"\xfe\x07" + alternate in overload, "overloaded address lost")
    word = specs["String", "Int32", first][0]
    for name, before, after in (("AddressBeforeCall", b"\xfe\x07", b"\x6f"),
                                ("CallBeforeAddress", b"\x6f", b"\xfe\x07")):
        code = bodies["SelectorApp." + name]
        require(code.index(before + word) < code.index(after + word), f"wrong MethodSpec order in {name}")
    require(all(token not in bodies["SelectorApp.Restore"] for token, _ in specs.values()),
            "Restore must depend only on retained delegates")
    image = client.read_bytes()
    body = bodies["SelectorApp.Override"]
    require(body.startswith(b"\x73") and body.count(virtual) == image.count(body) == 1, "wrong override site")
    start = image.index(body)
    other = bodies["SelectorApp.TextOwner"]
    require(other.startswith(b"\x73"), "missing second constructor")
    param, flags = params["3001031E00081E001E00"]

    def patch(offset, old, new):
        require(len(old) == len(new) and old != new and image[offset:offset + len(old)] == old,
                f"metadata or IL changed at {offset}")
        return image[:offset] + new + image[offset + len(old):]

    mismatch = "operand type mismatch"
    override = "invalid imported generic override"
    yield "receiver", "Override", patch(start, body[:5], other[:5]), mismatch
    yield "method", "Override", patch(start + body.index(virtual) + 1, token, text), mismatch
    yield "constraint", "Override", patch(param, b"\0\0", b"\x04\0"), override
    yield "access", "Override", patch(flags, b"\xc6\0", b"\xc1\0"), override
    require(image.count(address) == 1 and address.startswith(body[:5]), "wrong address receiver")
    position = image.index(address)
    slot = position + address.index(pointer) + 2
    signature = "delegate target signature mismatch"
    yield "address-receiver", "Address", patch(position, address[:5], other[:5]), mismatch
    yield "address-bound", "Address", patch(param, b"\0\0", b"\x04\0"), override
    yield "address-method", "Address", patch(slot, text, token), signature
    yield "address-overload", "Address", patch(slot, text, alternate), signature


def execute(folder, host, client, lib, rows, entries, error=None):
    folder.mkdir()
    cases = folder / "cases.tsv"
    cases.write_text("".join(rows[name] + "\n" for name in entries), encoding="utf-8", newline="\n")
    out, errors = run(folder, host, "--load", lib, client, cases, "trace.tsv", expected=int(bool(error)))
    summary = [f"PASS SelectorApp::{name} 5" for name in entries[int(bool(error)):]]
    summary.append(f"NovaCLR priority methods={len(entries)} rows={5 * len(entries)} exceptions=0")
    require(out == summary, f"unexpected results {folder} {out} {errors}")
    if error is None:
        require(not errors, str(errors))
        return
    status, reason = error
    entry = entries[0]
    marks = []
    for value, result in zip(INPUTS, rows[entry].split("\t")[2:], strict=True):
        sentinel = 2147483647 if int(result) == -2147483648 else -2147483648
        marks.append(f"SelectorApp::{entry} input={value} expected={result} actual={sentinel} status={status}")
    require(len(errors) == 10 and errors[::2] == marks and
            all(f"{reason} [SelectorApp.dll!SelectorApp.{entry}]" in line and "IL_" in line
                for line in errors[1::2]), f"wrong diagnostic {folder} {errors}")
    trace = (folder / "trace.tsv").read_text(encoding="utf-8-sig").splitlines()
    require(all(row.split("\t")[4] != f"SelectorApp::{entry}" for row in trace), "rejection reached dispatch")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--native", type=Path)
    parser.add_argument("--images", type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="closed-virtual-") as name:
        work = Path(name)
        client, rows, listing = reference(work, args.images.resolve() if args.images else None)
        lib = client.with_name("Selector.dll")
        changed = list(mutations(client, listing))
        for mode, host in [("plain", args.plain), ("native", args.native)]:
            if not host:
                continue
            host = host.resolve()
            execute(work / mode, host, client, lib, rows, ENTRIES)
            for label, entry, image, reason in changed:
                mutant = work / f"{mode}-{label}" / client.name
                mutant.parent.mkdir()
                mutant.write_bytes(image)
                execute(mutant.parent / "run", host, mutant, lib, rows, (entry, "TextOwner"), (3, reason))
            count = len(changed) * len(INPUTS)
            print(f"PASS {mode} {len(ENTRIES) * 5} comparisons, {count} rejections, {count} recoveries")


if __name__ == "__main__":
    main()
