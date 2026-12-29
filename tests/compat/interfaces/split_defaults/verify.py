"""Compare generic interface slot owners and inherited defaults across independent C# assemblies."""

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent


def compile_cases(work, debug):
    dotnet = Path(shutil.which("dotnet")).resolve(strict=True)
    csc = dotnet.parent / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    config = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                                 "framework": {"name": "Microsoft.NETCore.App", "version": "10.0.14"}}}
    (work / "App.runtimeconfig.json").write_text(json.dumps(config), encoding="ascii")
    flags = [dotnet, csc, "-nologo", "-noconfig", "-nostdlib+", "-warnaserror+", "-deterministic+",
             "-langversion:14", *(["-optimize-", "-debug:portable"] if debug else ["-optimize+"]),
             *["-r:" + str(p) for p in sorted(refs.glob("*.dll"))]]
    for name in ("Root.cs", "Branches.cs", "App.cs", "Sites.cs"):
        shutil.copyfile(HERE / name, work / name)
    subprocess.run([*flags, "-target:library", "-out:Root.dll", "Root.cs"],
                   cwd=work, timeout=120, check=True)
    subprocess.run([*flags, "-target:library", "-r:Root.dll", "-out:Branches.dll", "Branches.cs"],
                   cwd=work, timeout=120, check=True)
    subprocess.run([*flags, "-r:Root.dll", "-r:Branches.dll", "-out:App.dll", "App.cs", "Sites.cs"],
                   cwd=work, timeout=120, check=True)
    for name, args in (("oracle.tsv", []), ("sites.tsv", ["sites"])):
        with (work / name).open("xb") as stream:
            subprocess.run([dotnet, "App.dll", *args], cwd=work, stdout=stream, timeout=90, check=True)


INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)
ENTRIES = ("Root", "LocalValue", "Branch", "Forward", "Inherit", "Unique", "Restore", "UnsignedValue",
           "Reorder", "Fill", "ClassFirst", "Explicit", "AppBranch", "AppJoin", "DifferentImages",
           "Separate", "Both", "Generic", "Save", "Recall", "Control")


def require(condition, message):
    if not condition:
        raise ValueError(message)


def mutations(work):
    library = (work / "Branches.dll").read_bytes()
    app = (work / "App.dll").read_bytes()
    mappings = {}
    bodies = {}
    for line in (work / "sites.tsv").read_text(encoding="ascii").splitlines():
        if line.startswith("TARGET "):
            continue
        if line.startswith("BODY "):
            _, method, il = line.split()
            bodies[method] = bytes.fromhex(il)
            continue
        tag, owner, method, offset, body, slot, parent = line.split()
        require(tag == "MAP" and body.startswith("06") and slot.startswith("0A"), line)
        pos = int(offset) + 2
        local = (2 * (int(body, 16) & 0xffffff)).to_bytes(2, "little")
        reference = (2 * (int(slot, 16) & 0xffffff) + 1).to_bytes(2, "little")
        require(library[pos:pos + 4] == local + reference, line)
        mappings[owner, method] = pos, local, reference, parent

    def edit(image, pos, before, after):
        require(len(before) == len(after) and before != after and image[pos:pos + len(before)] == before,
                f"unexpected preimage at {pos}")
        return image[:pos] + after + image[pos + len(before):]

    # Redirect only the resolving edge. Both competing implementations
    # and a disjoint receiver of the same closed call site remain intact.
    _, _, spare, parent = mappings["IBackup`1", "Spare"]
    for leaf, target, fault in (("IJoin", "Unique", "System.Runtime.AmbiguousImplementationException"),
                                ("IRestore", "Restore", "System.EntryPointNotFoundException")):
        pos, _, member, actual = mappings[leaf + "`1", "Read"]
        require(actual == parent and parent.startswith("1B"), "different fallback contract")
        mutant = edit(library, pos + 2, member, spare)
        yield leaf, mutant, app, target, 6, fault, "Root"
        if leaf == "IJoin":
            yield "local", mutant, app, "AppJoin", 6, fault, "ClassFirst"
    pos, body, member, _ = mappings["IJoin`1", "Read"]
    _, other, reference, _ = mappings["ILeft`1", "Read"]
    require(reference == member, "wrong override slot")
    yield ("body", edit(library, pos, body, other), app, "Unique", 3,
           "dispatch: invalid closed interface body", "Control")

    # Same method name and shape, but IJoin has no edge to IAnother.
    _, _, different, _ = mappings["ISplit`1", "Read"]
    yield ("parent", edit(library, pos + 2, member, different), app, "Unique", 3,
           "dispatch: undeclared static default parent", "Control")

    first, wrong = bodies["Root"], bodies["UnsignedValue"]
    require(app.count(first) == 1 and first[0] == wrong[0] == 0x73 and
            first[6] == wrong[6] == 0x6f and first[7:11] != wrong[7:11], "unexpected closed calls")
    changed = edit(app, app.index(first), first[:5], wrong[:5])
    yield "receiver", library, changed, "Root", 3, "operand type mismatch", "ClassFirst"

    direct = edit(app, app.index(first) + 6, b"\x6f", b"\x28")
    yield "direct", library, direct, "Root", 3, "direct imported interface call", "ClassFirst"


def check_trace(work):
    images = {name: hashlib.sha256((work / name).read_bytes()).hexdigest()
              for name in ("App.dll", "Root.dll", "Branches.dll")}
    selected = {}
    for line in (work / "sites.tsv").read_text(encoding="ascii").splitlines():
        if not line.startswith("TARGET "):
            continue
        _, entry, caller, library, target = line.split()
        for event in ("enter", "return"):
            selected.setdefault("App::" + entry, []).append((images["App.dll"], caller, images[library], target, event))
    require(len(selected) == 17 and sum(map(len, selected.values())) == 42, "incomplete .NET interface map")
    root, branch = [selected["App::" + name][0] for name in ("Root", "Branch")]
    require(root[2] != branch[2] and root[3] == branch[3], "missing cross-module MethodDef collision")
    observed = {name: [] for name in selected}
    for row in (work / "managed.tsv").read_text(encoding="utf-8").splitlines():
        fields = row.split("\t")
        require(len(fields) == 9, row)
        if fields[0] in selected and not fields[7].endswith("::.ctor"):
            observed[fields[0]].append((fields[1], fields[2], fields[5], fields[6], fields[8]))
    for name, expected in selected.items():
        require(observed[name] == expected * len(INPUTS), f"dispatch target changed {name} {observed[name]}")


def execute(work, mode, host, rows, rejection=None):
    paths = ["raw.tsv", "managed.tsv"] if mode == "audit" else []
    dependencies = ["Root.dll", "Branches.dll"]
    if mode == "audit":
        dependencies.reverse()
    loads = [item for name in dependencies for item in ("--load", name)]
    result = subprocess.run([host, *loads, "App.dll", "oracle.tsv", *paths],
                            cwd=work, capture_output=True, timeout=180)
    (work / (mode + ".log")).write_bytes(result.stdout + result.stderr)
    accepted = list(rows)[int(bool(rejection)):]
    expected = [f"PASS App::{name} 5" for name in accepted]
    faults = len(INPUTS) if rejection and rejection[0] == 6 else 0
    expected.append(f"NovaCLR priority methods={len(rows)} rows={len(rows) * 5} exceptions={faults}")
    output, errors = [stream.decode("utf-8", errors="replace").splitlines()
                      for stream in (result.stdout, result.stderr)]
    require(result.returncode == int(bool(rejection)) and output == expected,
            f"unexpected execution {work} {mode} {output} {errors}")
    if not rejection:
        require(not errors, str(errors))
        if paths:
            check_trace(work)
        return

    status, reason = rejection
    name = next(iter(rows))
    marks = [f"App::{name} input={x} expected={value} actual=-2147483648 status={status}"
             for x, value in zip(INPUTS, rows[name].split("\t")[2:], strict=True)]
    require(len(errors) == 10 and errors[::2] == marks and
            all(f"IL_0006: {reason} [App.dll!App.{name}]" in error for error in errors[1::2]),
            f"unexpected fault {work} {mode} {errors}")


def verify(work, hosts, debug):
    work.mkdir()
    compile_cases(work, debug)
    output = (work / "oracle.tsv").read_text(encoding="ascii").splitlines()
    rows = {}
    for entry, row in zip(ENTRIES, output, strict=True):
        fields = row.split("\t")
        require(len(fields) == 7 and fields[:2] == ["App", entry], row)
        rows[entry] = row
    for mode, host in hosts.items():
        execute(work, mode, host, rows)
    count = 0
    for label, library, app, entry, status, fault, recovery in mutations(work):
        folder = work / label
        folder.mkdir()
        shutil.copyfile(work / "Root.dll", folder / "Root.dll")
        (folder / "Branches.dll").write_bytes(library)
        (folder / "App.dll").write_bytes(app)
        if status == 6:
            shutil.copyfile(work / "App.runtimeconfig.json", folder / "App.runtimeconfig.json")
            actual = subprocess.check_output(["dotnet", "App.dll", entry], cwd=folder, timeout=90)
            require(actual.decode("ascii").splitlines() == [fault], f"unexpected .NET fault {entry}")
        pair = {name: rows[name] for name in (entry, recovery)}
        (folder / "oracle.tsv").write_text("".join(line + "\n" for line in pair.values()), encoding="ascii")
        for mode, host in hosts.items():
            execute(folder, mode, host, pair, (status, fault))
        count += len(INPUTS)
    print(f"PASS {work.name} {','.join(hosts)} per host {len(rows) * 5} comparisons, "
          f"{count} faults, {count} recoveries", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--audit", type=Path)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    hosts = {"plain": args.plain.resolve(strict=True)}
    if args.audit:
        hosts["audit"] = args.audit.resolve(strict=True)

    def check(root):
        verify(root / "release", hosts, False)
        verify(root / "debug", hosts, True)

    if args.output:
        root = args.output.resolve()
        root.mkdir(parents=True)
        check(root)
    else:
        with tempfile.TemporaryDirectory(prefix="split-defaults-") as path:
            check(Path(path))


if __name__ == "__main__":
    main()
