"""Compare cross-image exception inheritance in the typed interpreter with .NET 10.0.14."""
import argparse
from collections import Counter
from hashlib import sha256
from pathlib import Path
import subprocess
import sys

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE.parents[2] / "tools/compat" / part) for part in ("bcl_audit", "coverage")]
from linked_events import parse_events
from external_cases import build
from foreign_cleanup import run_hosts
from migration import require
from scalar_cases import framework

INPUTS = (0, 1, -1, -2147483648, 2147483647)
MASKS = {"Direct": 19, "Overloads": 29, "Restore": 49, "LocalLeaf": 31, "Distinct": 41, "Survive": 81}


def digest(file):
    return sha256(file.read_bytes()).hexdigest()


def prepare(out):
    out.mkdir(parents=True)
    require(subprocess.check_output(["dotnet", "--version"], timeout=60).strip() == b"10.0.403", "SDK")
    apps = []
    for name, reference in (("Roots", None), ("Children", "Roots"), ("Entry", "Children")):
        text = (HERE / "exception_inheritance" / (name + ".cs")).read_text(encoding="utf-8")
        props = "<LangVersion>14.0</LangVersion><DebugType>none</DebugType>"
        if name == "Entry":
            props += "<OutputType>Exe</OutputType>"
        props += "</PropertyGroup>"
        if reference:
            path = f"../{reference}/Tree{reference}.csproj"
            props += f'<ItemGroup><ProjectReference Include="{path}" /></ItemGroup>'
        apps.append(build(out / name, "Tree" + name, text, props))
    for dep in apps[:2]:
        require(digest(dep) == digest(apps[2].with_name(dep.name)), dep)
    result = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", apps[2]],
                            capture_output=True, timeout=120)
    (out / "raw.tsv").write_bytes(result.stderr)
    (out / "calls.tsv").write_bytes(result.stdout)
    require(result.returncode == 0, result.stderr[-400:])
    lines = result.stdout.decode("utf-8").splitlines()
    for line, (name, mask) in zip(lines, MASKS.items(), strict=True):
        require(line.split() == ["Entry", name, *[str(x ^ mask) for x in INPUTS]], line)
    return apps


def metadata(out):
    types, modules, methods, frames = {}, {}, {}, {}
    for line in (out / "raw.tsv").read_text(encoding="utf-8").splitlines():
        row = line.split("\t")
        if row[0] == "Type":
            _, image, token, name, parent, base = row
            require(name not in types, line)
            types[name] = (image, token), (parent, base)
        elif row[0] == "Body":
            _, image, mvid, owner, method, token, signature, il = row
            require(image == types[owner][0][0] and modules.setdefault(image, mvid) == mvid, line)
            sig, code = bytes.fromhex(signature), bytes.fromhex(il)
            key = owner, method, sig[1]
            require(key not in methods, line)
            methods[key] = token, sig, code
        else:
            kind, entry, x, image, token, name, offset = row
            require(kind == "Frame" and entry in MASKS and int(x) in INPUTS and int(offset) >= -1, line)
            if image == "System.Private.CoreLib.dll":
                require(name == "Throw" and entry in ("Restore", "Survive"), line)
                owner = "System.Private.CoreLib"
            else:
                owner = "Branch.Worker" if name == "Fire" else "Entry"
                require(types[owner][0][0] == image and methods[owner, name, 1][0] == token, line)
            frames.setdefault((entry, int(x)), []).append((owner, name))
    require(len(set(modules.values())) == len(modules) == 3, modules)
    for entry in MASKS:
        expected = [("Entry", entry)]
        if entry in ("Restore", "Survive"):
            expected = [("Branch.Worker", "Fire"), ("Entry", entry),
                        ("System.Private.CoreLib", "Throw"), ("Entry", entry)]
        for x in INPUTS:
            require(frames[entry, x] == expected, (entry, x, frames[entry, x]))
    for child, base in (("Branch.Remote", "Foundation.Parent"), ("Branch.Terminal", "Branch.Remote"),
                        ("Local", "Foundation.Parent"), ("Foundation.Sibling", "Foundation.Parent")):
        require(types[child][1] == types[base][0], (child, base))
    for left, right in (("Branch.Remote", "Foundation.Parent"), ("Branch.Terminal", "Foundation.Sibling"),
                        ("Local", "Branch.Remote")):
        require(types[left][0][1] == types[right][0][1] and types[left][0][0] != types[right][0][0], (left, right))
    for count in range(3):
        base = methods["Foundation.Parent", ".ctor", count]
        remote = methods["Branch.Remote", ".ctor", count]
        leaf = methods["Branch.Terminal", ".ctor", count]
        require(base[0] == remote[0] and base[2] == remote[2], "distinct modules must exercise equal tokens")
        require(remote[2] == bytes(range(2, 3 + count)) + b"\x28" + remote[2][-5:-1] + b"\x2a", remote)
        require(remote[2][-2] == 10, "base must be a MemberRef")
        require(int.from_bytes(leaf[2][-5:-1], "little") == int(remote[0], 16), leaf)
        if count == 2:
            require(remote[1] != base[1] and remote[1][:-1] == base[1][:-1], "different Exception RIDs")
    return methods


def audit(out, images, methods):
    rows = [line.split("\t") for line in (out / "managed.tsv").read_text(encoding="ascii").splitlines()]
    require(len(list(parse_events(rows))) == 2 * len(INPUTS), "linked exception frames")
    _, child, entry = map(digest, images)
    fire, _, body = methods["Branch.Worker", "Fire", 1]
    for name in ("Restore", "Survive"):
        calls = [row for row in rows if row[0] == "Entry::" + name]
        events = ["enter", "throw", "suspend", "resume", "rethrow"]
        if name == "Restore":
            events += ["suspend", "resume"]
        events.append("unwind")
        require([row[-1] for row in calls] == events * len(INPUTS), name)
        token, _, code = methods["Entry", name, 1]
        for _, source, caller, site, member, target, invoked, method, event in calls:
            require((target, invoked, method) == (child, fire, "Branch.Worker::Fire"), (method, site))
            pc = int(site[3:], 16)
            if event in ("enter", "unwind"):
                require(source == entry and caller == token and member.startswith("0A"), member)
                require(code[pc:pc+5] == b"\x28" + int(member, 16).to_bytes(4, "little"), site)
            else:
                require((source, caller, member) == (child, fire, "00000000"), (source, caller))
                if body[pc:pc+2] == b"\xfe\x1a":
                    require(event in ("rethrow", "suspend", "resume"), (site, event))
                else:
                    require(body[pc] == 0x7A and event in ("throw", "suspend", "resume"), (site, event))
    require(all(row[0] in ("Entry::Restore", "Entry::Survive") for row in rows), "unexpected worker")

    # Confirm each non-service instruction against the original method body.
    seen, services = Counter(), []
    for line in (out / "dispatch.tsv").read_text(encoding="ascii").splitlines():
        name, site, opcode, operand, root, token = line.split("\t")
        op = int(opcode, 16)
        if op >= 0x10000:
            if name == "Entry::Survive" and site in ("IL_000C", "IL_0014", "IL_001A"):
                require(root == name and token == methods["Entry", "Survive", 1][0], line)
                services.append((site, op, int(operand, 16)))
            continue
        owner, method = name.split("::")
        expected, _, code = methods[owner, method, 1]
        pc = int(site[3:], 16)
        ins = bytes([op]) + int(operand, 16).to_bytes(4, "little")
        require(token == expected and code[pc:pc+5] == ins, line)
        seen[owner, root, op] += 1
    # The three sites are EDI.Capture, GC.Collect and EDI.Throw in the
    # Release body. Check service pairing without pinning enum ordinals.
    require(len(services) == 3 * len(INPUTS) and services == services[:3] * len(INPUTS), services)
    capture, collect, restore = services[:3]
    require([item[0] for item in services[:3]] == ["IL_000C", "IL_0014", "IL_001A"], services)
    require(capture[1] == restore[1] != collect[1] and capture[2] != restore[2] and collect[2] == 0, services)
    for root in ("Entry::Restore", "Entry::Survive"):
        for op, count in ((0x73, 10), (0x7D, 20), (0x7B, 10), (0x6F, 5)):
            require(seen["Branch.Worker", root, op] == count, seen)


def negative(plain, trace, fx, apps, out, methods):
    cases = (out / "calls.tsv").read_bytes().splitlines(keepends=True)
    root = out / "invalid"
    root.mkdir()

    def check(label, index, original, at, byte, entry, blame, error):
        directory = root / label
        directory.mkdir()
        source = apps[index].read_bytes()
        require(source.count(original) == 1 and original[at] != byte, label)
        modified = original[:at] + bytes([byte]) + original[at+1:]
        images = list(apps)
        images[index] = directory / apps[index].name
        images[index].write_bytes(source.replace(original, modified))
        inputs = directory / "cases.tsv"
        inputs.write_bytes(next(line for line in cases if line.split()[1].decode() == entry))
        result = run_hosts(plain, trace, [*images[:2], *fx], images[-1], inputs, directory)
        method, count = (entry, 1) if blame == "Entry" else (".ctor", 2)
        token = methods[blame, method, count][0]
        image = apps[{"Foundation.Parent": 0, "Branch.Terminal": 1, "Local": 2, "Entry": 2}[blame]]
        detail = f"  invoke: 0x{token} IL_0000: {error} [{image.name}!{blame}.{method}]"
        lines = ["NovaCLR priority methods=1 rows=5 exceptions=0"]
        for x, answer in zip(INPUTS, inputs.read_text(encoding="utf-8").split()[2:], strict=True):
            lines += [f"Entry::{entry} input={x} expected={answer} actual=-2147483648 status=5", detail]
        require(result == (1, lines), (label, result))
        for name in ("managed.tsv", "dispatch.tsv"):
            require((directory / name).read_bytes() == b"", f"{label} reached user IL")

    parent, remote, terminal, local = (methods[owner, ".ctor", 2][2] for owner in
                                       ("Foundation.Parent", "Branch.Remote", "Branch.Terminal", "Local"))
    forward = "exception arguments not forwarded"
    base = "invalid imported base constructor call"
    access = "unsupported or inaccessible local exception constructor"
    check("parent", 0, parent, 2, 3, "Restore", "Foundation.Parent", forward)
    check("child", 1, remote, 2, 3, "Direct", "Branch.Terminal", forward)
    check("arity", 1, remote, 4, methods["Branch.Remote", ".ctor", 1][2][3],
          "Restore", "Branch.Terminal", base)
    check("local", 2, local, 4, local[4] + 1, "LocalLeaf", "Local", base)
    check("sibling", 1, terminal, 4, int(methods["Branch.Remote", ".ctor", 1][0], 16) & 255,
          "Distinct", "Branch.Terminal", access)
    check("scope", 1, b"TreeRoots\0", 8, ord("x"), "Direct", "Entry", "unsupported method, sections or locals")

    # The first three MethodDefs are Parent's overloads, each with family
    # access. Change just the last to assembly-only, keeping its IL intact.
    source = apps[0].read_bytes()
    flags = [i for i in range(len(source)) if source.startswith(b"\0\0\x84\x18", i)]
    require(len(flags) == 3 and flags[2] - flags[1] == flags[1] - flags[0] == 14, flags)
    require(methods["Foundation.Parent", ".ctor", 2][0] == "06000003", "parent MethodDef order")
    check("access", 0, source[flags[2]-4:flags[2]+10], 6, 0x83, "Direct", "Foundation.Parent", access)


def verify(hosts, runtime, out, apps):
    plain, trace = (hosts / (name + ".exe") for name in ("priority_plain", "bcl_audit_host"))
    fx = framework(runtime)
    cases = out / "calls.tsv"
    pins = {path: digest(path) for path in [*apps, *fx, plain, trace, cases, out / "raw.tsv"]}
    (out / "inputs.sha256").write_text("".join(
        f"{value}  {path.name}\n" for path, value in pins.items()), encoding="utf-8")
    methods = metadata(out)
    expected = [f"PASS Entry::{name} 5" for name in MASKS] + ["NovaCLR priority methods=6 rows=30 exceptions=0"]
    for reverse in (False, True):
        folder = out / "reverse" if reverse else out
        if reverse:
            folder.mkdir()
        order = apps[:2][::-1] if reverse else apps[:2]
        result = run_hosts(plain, trace, [*order, *fx], apps[-1], cases, folder)
        require(result == (0, expected), result)
        audit(folder, apps, methods)
        for name in ("dispatch.tsv", "managed.tsv"):
            require(digest(folder / name) == digest(out / name), f"load order changed {name}")
    negative(plain, trace, fx, apps, out, methods)
    require(all(digest(path) == value for path, value in pins.items()), "input drift")
    print("Both hosts matched 30 values per dependency order and 35 malformed-input rejections")
    print("Verified 10 linked throws, 10 rethrows and 15 filter suspend/resume pairs per order")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    options = parser.parse_args()
    folder = options.out.resolve()
    verify(options.hosts.resolve(), options.runtime.resolve(), folder, prepare(folder))
