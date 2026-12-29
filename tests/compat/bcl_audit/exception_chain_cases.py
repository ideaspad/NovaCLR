"""Verify cross-assembly exception forwarding, messages and EDI restores.

Use --hosts DIR --runtime DIR --out NEW from a checkout with both hosts.
The Microsoft runner captures unmodified assembly bodies and stack frames.
"""
import argparse
from collections import Counter
import hashlib
from pathlib import Path
import subprocess
import sys

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE.parents[2] / "tools/compat" / name) for name in ("bcl_audit", "coverage")]
from linked_events import LinkedFrame, parse_events

from external_cases import build
from foreign_cleanup import run_hosts
from migration import require
from scalar_cases import framework

INPUTS = (0, 1, -1, -2147483648, 2147483647)
METHODS = (
    "Direct", "Inner", "Null", "String", "Handle", "Unknown", "Observe", "Parcel",
    "Forward", "Compose", "Restore", "Rethrow",
)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def prepare(out):
    out.mkdir(parents=True)
    require(subprocess.check_output(["dotnet", "--version"], timeout=60).strip() == b"10.0.403", "SDK")
    images = []
    for name in ("Origin", "Relay", "Entry", "Blind"):
        code = (HERE / "exception_chain" / (name + ".cs")).read_text(encoding="utf-8")
        project = "<LangVersion>14.0</LangVersion><DebugType>none</DebugType>"
        if name in ("Entry", "Blind"):
            project += "<OutputType>Exe</OutputType>"
        project += "</PropertyGroup>"
        if images:
            dep = "Origin" if name == "Relay" else "Relay"
            project += f'<ItemGroup><ProjectReference Include="../{dep}/Layer{dep}.csproj" /></ItemGroup>'
        images.append(build(out / name, "Layer" + name, code, project))
    for app, folder, raw in ((images[2], out, "raw.tsv"), (images[3], out / "blind_case", "references.txt")):
        folder.mkdir(exist_ok=True)
        for dll in images[:2]:
            require(digest(dll) == digest(app.with_name(dll.name)), dll)
        oracle = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", app],
                                capture_output=True, timeout=120)
        (folder / "calls.tsv").write_bytes(oracle.stdout)
        (folder / raw).write_bytes(oracle.stderr)
        require(oracle.returncode == 0, oracle.stderr[-512:])
    refs = (out / "blind_case/references.txt").read_text(encoding="utf-8").splitlines()
    require("LayerRelay" in refs and "LayerOrigin" not in refs, refs)
    return images


def read_methods(out):
    methods = {}
    seen = set()
    modules = {}
    rethrows = {x: [] for x in INPUTS}
    types = {}
    definitions = {}
    for line in (out / "raw.tsv").read_text(encoding="utf-8").splitlines():
        fields = line.split("\t")
        if fields[0] == "Type":
            _, image, name, token = fields
            types[name] = image, token
            continue
        if fields[0] == "Ctor":
            _, image, name, token, sig, code = fields
            raw = bytes.fromhex(sig)
            require(types[name][0] == image and raw[0] == 0x20 and raw[1] <= 2, line)
            require((name, raw[1]) not in definitions, line)
            definitions[name, raw[1]] = token, bytes.fromhex(code), raw
            continue
        if fields[0] == "Body":
            _, owner, name, token, il, sig = fields
            require((owner, name) not in methods and (owner, token) not in seen, line)
            seen.add((owner, token))
            methods[owner, name] = token, bytes.fromhex(il), bytes.fromhex(sig)
            continue
        entry, x, index, module, mvid, owner, name, token, offset, il = fields
        require(entry in METHODS and int(x) in INPUTS and int(index) >= 0, line)
        require(modules.setdefault(module, mvid) == mvid and int(offset) >= -1, line)
        if module == "System.Private.CoreLib.dll":
            continue
        require(module == "Layer" + owner + ".dll", line)
        require(methods[owner, name][:2] == (token, bytes.fromhex(il)), line)
        if entry == "Rethrow":
            rethrows[int(x)].append((owner, name))
    require(len(set(modules.values())) == len(modules) == 4, modules)
    for frames in rethrows.values():
        require(frames == [("Relay", "Wrap"), ("Relay", "Forward"), ("Entry", "Rethrow")], frames)
    for name in ("Base", "Leaf"):
        east = "East." + name
        west = "West." + name
        require(types[east][0] != types[west][0] and types[east][1] == types[west][1], types)
        for owner in (east, west):
            for count in range(3):
                token, code, sig = definitions[owner, count]
                require(code.startswith(bytes(range(2, count + 3)) + b"\x28") and code[-1] == 0x2A, code)
                if name == "Leaf":
                    base = definitions[owner.replace("Leaf", "Base"), count][0]
                    require(int.from_bytes(code[-5:-1], "little") == int(base, 16), token)
    for name in ("Bare", "Message", "Wrap"):
        require(methods["Origin", name][0] == methods["Relay", name][0], name)
    require(methods["Origin", "Wrap"][1][:5] == methods["Relay", "Wrap"][1][:5], "same #US offsets")
    return methods, definitions


def expected(out):
    values = {}
    for name, line in zip(METHODS, (out / "calls.tsv").read_text(encoding="utf-8").splitlines(), strict=True):
        owner, key, *answers = line.split("\t")
        require(owner == "Entry" and name == key and len(answers) == len(INPUTS), line)
        values[name] = list(map(int, answers))
    for name, mask in (("Direct", 0), ("Inner", 17), ("Null", 9), ("Parcel", 27),
                       ("Forward", 41), ("Compose", 47), ("Rethrow", 40)):
        require(values[name] == [n ^ mask for n in INPUTS], name)
    require(values["Handle"] == [29, 29, -14, -2147483635, 29], "foreign literal identity")
    require(values["String"] == [23, 23, -8, -2147483641, 23], "non-ASCII message")
    require(values["Restore"] == [29, 30, 28, -2147483619, -2147483620], "exception identity")
    return [f"PASS Entry::{name} 5" for name in METHODS] + [
        f"NovaCLR priority methods={len(METHODS)} rows={5 * len(METHODS)} exceptions=0"]


def audit(out, images, methods):
    digests = {digest(p): p.stem.removeprefix("Layer") for p in images}
    require(len(digests) == 3, digests)
    bodies = {(owner, token): (name, code) for (owner, name), (token, code, _) in methods.items()}
    rows = [line.split("\t") for line in (out / "managed.tsv").read_text(encoding="ascii").splitlines()]
    roots = list(parse_events(rows))
    require(len(roots) == 50 and all(isinstance(root, LinkedFrame) for root in roots), len(roots))
    counts = Counter()
    callbacks = Counter()
    for root, source, caller, site, member, target, token, name, event in rows:
        require(root.startswith("Entry::") and root[7:] in METHODS, root)
        owner = digests[target]
        require(name == owner + "::" + bodies[owner, token][0], name)
        caller_owner = digests[source]
        code = bodies[caller_owner, caller][1]
        counts[event] += 1
        pc = int(site[3:], 16)
        require(pc < len(code), site)
        if event in ("enter", "return", "unwind"):
            require(code[pc] in (0x28, 0x6F), (name, site))
            require(int.from_bytes(code[pc+1:pc+5], "little") == int(member, 16), (name, member))
            if event == "enter" and code[pc] == 0x6F:
                callbacks[caller_owner, owner] += 1
        else:
            require((source, caller, member) == (target, token, "00000000"), (root, event))
            if code[pc:pc+2] == b"\xfe\x1a":
                require(root == "Entry::Rethrow" and name == "Relay::Forward", (root, name))
                require(event in ("rethrow", "suspend", "resume"), (name, site, event))
            else:
                require(event != "rethrow", (name, site))
                require(code[pc] in (0x28, 0x5B, 0x6F, 0x7A), (name, site))
    require(counts == {"enter": 75, "return": 10, "unwind": 65, "suspend": 42, "resume": 42,
                       "throw": 60, "rethrow": 5}, counts)
    require(callbacks == {("Entry", "Origin"): 14, ("Relay", "Origin"): 12, ("Entry", "Relay"): 11,
                          ("Relay", "Relay"): 13}, callbacks)

    # The six-column priority stream also contains service and linked-call
    # outcomes. Compare only the real imported instructions with the DLL.
    observed = Counter()
    for line in (out / "dispatch.tsv").read_text(encoding="ascii").splitlines():
        name, site, opcode, operand, _, token = line.split("\t")
        owner, method = name.split("::")
        op = int(opcode, 16)
        if owner not in ("Origin", "Relay") or op >= 0x10000:
            continue
        method_name, code = bodies[owner, token]
        pc = int(site[3:], 16)
        ins = bytes([op]) + int(operand, 16).to_bytes(4, "little")
        require(method_name == method and code[pc:pc+5] == ins, line)
        observed[owner] += 1
    require(observed == {"Origin": 78, "Relay": 171}, observed)


def audit_indirect(folder, apps, methods):
    rows = [line.split("\t") for line in (folder / "managed.tsv").read_text(encoding="ascii").splitlines()]
    require(len(list(parse_events(rows))) == 10, "indirect roots")
    require(Counter(row[-1] for row in rows) ==
            {"enter": 15, "throw": 15, "unwind": 15, "suspend": 10, "resume": 10, "rethrow": 5},
            "indirect events")
    relay, blind = digest(apps[1]), digest(apps[3])
    require({row[5] for row in rows} == {relay}, "indirect origin")
    token, code, _ = methods["Relay", "Transit"]
    transit = [row for row in rows if row[0] == "Blind::Transit"]
    require([row[-1] for row in transit] ==
            ["enter", "throw", "suspend", "resume", "rethrow", "unwind"] * len(INPUTS), "direct unwind")
    for _, source, caller, site, member, _, target, name, event in transit:
        require(target == token and name == "Relay::Transit", (name, target))
        if event in ("enter", "unwind"):
            require(source == blind and member.startswith("0A"), (event, member))
            continue
        require((source, caller, member) == (relay, token, "00000000"), (caller, member))
        pc = int(site[3:], 16)
        expected_opcode = b"\xfe\x1a" if event == "rethrow" else b"\x7a"
        require(code.startswith(expected_opcode, pc), (event, site))
    # Both newobj instructions, both reads and both writes are original
    # MemberRefs in the relay, even though Blind never references Origin.
    observed = Counter()
    for line in (folder / "dispatch.tsv").read_text(encoding="ascii").splitlines():
        name, site, opcode, operand, root, method = line.split("\t")
        op = int(opcode, 16)
        if name != "Relay::Transit" or op >= 0x10000:
            continue
        pc = int(site[3:], 16)
        require(root == "Blind::Transit" and method == token and operand.startswith("0A"), line)
        require(code.startswith(bytes([op]) + int(operand, 16).to_bytes(4, "little"), pc), line)
        observed[op] += 1
    require(observed == {0x73: 10, 0x7B: 10, 0x7D: 10, 0x6F: 5}, observed)


def negative(plain, audit, fx, apps, out, methods, definitions):
    root = out / "invalid"
    root.mkdir()

    def check(label, assembly, original, modified, entry):
        indirect = entry == "Transit"
        images = [*apps[:2], apps[3] if indirect else apps[2]]
        source_folder = out / "blind_case" if indirect else out
        cases = (source_folder / "calls.tsv").read_bytes().splitlines(keepends=True)
        caller = "Blind" if indirect else "Entry"
        position = ("Origin", "Relay", "Entry").index(assembly)
        source = images[position].read_bytes()
        require(len(original) == len(modified) and source.count(original) == 1, label)
        require(sum(a != b for a, b in zip(original, modified)) == 1, label)
        directory = root / label
        directory.mkdir()
        changed = list(images)
        changed[position] = directory / images[position].name
        changed[position].write_bytes(source.replace(original, modified))
        inputs = directory / "cases.tsv"
        inputs.write_bytes(next(row for row in cases if row.split()[1].decode() == entry))
        result = run_hosts(plain, audit, [*changed[:2], *fx], changed[-1], inputs, directory)
        status, owner, method, site, error = {
            "forward": (5, "Relay", "West.Leaf", 0, "exception arguments not forwarded"),
            "nested": (5, "Origin", "East.Leaf", 0, "exception arguments not forwarded"),
            "transitive": (5, "Origin", "East.Leaf", 0, "exception arguments not forwarded"),
            "arity": (5, "Relay", "West.Leaf", 0, "unsupported or inaccessible local exception constructor"),
            "signature": (5, "Entry", "Inner", 17, "unsupported imported exception signature"),
            "scope": (5, "Relay", "Observe", 0, "unsupported framework type or assembly identity"),
            "literal": (3, "Origin", "Parcel", 5, "invalid ldstr user string token"),
        }[label]
        if method.endswith(".Leaf"):
            token = definitions[method, 2][0]
            method += "..ctor"
        else:
            token = methods[owner, method][0]
            method = f"{owner}.{method}"
        message = f"  invoke: 0x{token} IL_{site:04X}: {error} [Layer{owner}.dll!{method}]"
        lines = ["NovaCLR priority methods=1 rows=5 exceptions=0"]
        for x, answer in zip(INPUTS, inputs.read_text(encoding="utf-8").split()[2:], strict=True):
            lines += [f"{caller}::{entry} input={x} expected={answer} actual=-2147483648 status={status}", message]
        require(result == (1, lines), (label, result))
        for name in ("managed.tsv", "dispatch.tsv"):
            require((directory / name).read_bytes() == b"", f"{label} reached a user instruction")

    # Keep the physical shape and alter a single byte in each input.
    for label, image, name, entry in (("forward", "Relay", "West.Leaf", "Inner"),
                                      ("nested", "Origin", "East.Leaf", "Compose"),
                                      ("transitive", "Origin", "East.Leaf", "Transit")):
        body = definitions[name, 2][1]
        check(label, image, body, body[:2] + b"\x03" + body[3:], entry)
    body = definitions["West.Leaf", 2][1]
    wrong_base = int(definitions["West.Base", 1][0], 16).to_bytes(4, "little")
    check("arity", "Relay", body, body[:4] + wrong_base + body[8:], "Inner")
    sig = b"\x20\x02\x01\x0e\x12\x39"
    require(definitions["West.Leaf", 2][2] == sig[:-1] + b"\x3d", "distinct System.Exception RIDs")
    check("signature", "Entry", sig, sig[:-1] + b"\x3d", "Inner")
    check("scope", "Relay", b"LayerOrigin\0", b"LayerOrigix\0", "Unknown")
    body = methods["Origin", "Parcel"][1]
    require(body[5:10] == b"\x72\x17\0\0\x70", body)
    check("literal", "Origin", body, body[:6] + b"\xff" + body[7:], "Parcel")


def verify(hosts, runtime, out, apps):
    plain, trace = (hosts / (name + ".exe") for name in ("priority_plain", "bcl_audit_host"))
    fx = framework(runtime)
    images = apps[:3]
    cases = out / "calls.tsv"
    blind = out / "blind_case"
    inputs = [*apps, *fx, plain, trace, cases, out / "raw.tsv", blind / "calls.tsv", blind / "references.txt"]
    pins = {p: digest(p) for p in inputs}
    (out / "inputs.sha256").write_text("".join(
        f"{value}  {path.name}\n" for path, value in pins.items()), encoding="utf-8")
    methods, definitions = read_methods(out)
    reference = expected(out)
    blind_results = (blind / "calls.tsv").read_text(encoding="utf-8").splitlines()
    require([line.split() for line in blind_results] ==
            [["Blind", name, *[str(x ^ mask) for x in INPUTS]] for name, mask in (("Restore", 59), ("Transit", 61))],
            "indirect application")
    for reverse in (False, True):
        order = images[:2][::-1] if reverse else images[:2]
        for entry, base in ((images[2], out), (apps[3], blind)):
            folder = base / "reverse" if reverse else base
            if reverse:
                folder.mkdir()
            result = run_hosts(plain, trace, [*order, *fx], entry, base / "calls.tsv", folder)
            if entry == images[2]:
                require(result == (0, reference), result)
                audit(folder, images, methods)
            else:
                require(result == (0, ["PASS Blind::Restore 5", "PASS Blind::Transit 5",
                                       "NovaCLR priority methods=2 rows=10 exceptions=0"]), result)
                audit_indirect(folder, apps, methods)
            for name in ("dispatch.tsv", "managed.tsv"):
                require(digest(folder / name) == digest(base / name), f"changed {name} with load order")
    negative(plain, trace, fx, apps, out, methods, definitions)
    require(all(digest(p) == value for p, value in pins.items()), "input drift")
    print("Both hosts matched 70 values per load order and 35 ill-formed input rejections")
    print("Verified 60 roots, 75 throws, 10 rethrows and 52 suspend/resume pairs per order")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    options = parser.parse_args()
    folder = options.out.resolve()
    verify(options.hosts.resolve(), options.runtime.resolve(), folder, prepare(folder))
