"""Run cross-assembly derived exception filters, payloads and EDI rethrows.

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
    "Base", "Fields", "Normal", "Framework", "Delegate", "Forward", "Self", "LocalBare",
    "Raise", "Inside", "Bare", "Cascade", "Nested", "Restore", "Siblings", "PrivateLeaf",
)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def prepare(out):
    out.mkdir(parents=True)
    require(subprocess.check_output(["dotnet", "--version"], timeout=60).strip() == b"10.0.403", "SDK")
    images = []
    for name in ("Origin", "Relay", "Entry"):
        code = (HERE / "exception_identity" / (name + ".cs")).read_text(encoding="utf-8")
        project = "<LangVersion>14.0</LangVersion><DebugType>none</DebugType>"
        if name == "Entry":
            project += "<OutputType>Exe</OutputType>"
        project += "</PropertyGroup>"
        if images:
            dep = images[-1].stem.removeprefix("Layer")
            project += f'<ItemGroup><ProjectReference Include="../{dep}/Layer{dep}.csproj" /></ItemGroup>'
        images.append(build(out / name, "Layer" + name, code, project))
    for dll in images[:-1]:
        require(digest(dll) == digest(images[-1].with_name(dll.name)), dll)
    oracle = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", images[-1]],
                            capture_output=True, timeout=120)
    (out / "calls.tsv").write_bytes(oracle.stdout)
    (out / "raw.tsv").write_bytes(oracle.stderr)
    require(oracle.returncode == 0, oracle.stderr[-512:])
    return images


def read_methods(out):
    methods = {}
    seen = set()
    modules = {}
    types = {}
    definitions = {}
    for line in (out / "raw.tsv").read_text(encoding="utf-8").splitlines():
        fields = line.split("\t")
        if fields[0] == "Type":
            _, image, name, token = fields
            types[name] = image, token
            continue
        if fields[0] == "Field":
            _, image, name, field, token, sig = fields
            require(types[name][0] == image and sig == "0608", line)
            definitions[name, field] = token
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
    require(len(set(modules.values())) == len(modules) == 4, modules)
    for name in ("Base", "Leaf"):
        east = "East." + name
        west = "West." + name
        require(types[east][0] != types[west][0] and types[east][1] == types[west][1], types)
        field = "Value" if name == "Base" else "Detail"
        require(definitions[east, field] == definitions[west, field], definitions)
    for name in ("Bare", "Raise", "Inside"):
        require(methods["Origin", name][0] == methods["Relay", name][0], name)
    return methods


def expected(out):
    values = {}
    for name, line in zip(METHODS, (out / "calls.tsv").read_text(encoding="utf-8").splitlines(), strict=True):
        owner, key, *answers = line.split("\t")
        require(owner == "Entry" and name == key and len(answers) == len(INPUTS), line)
        values[name] = list(map(int, answers))
    require(values["Delegate"] == [33] * 5 and values["Framework"] == [11] * 5, "throw site")
    require(values["Bare"] == [2000, 2000, 3000, 3000, 2000], "same-number exception types")
    require(values["Nested"] == [3, 4, 2, -2147483645, -2147483646], "faulting filter mutation")
    require(values["Restore"] == [43, 44, 42, -2147483605, -2147483606], "restored exception")
    require(values["PrivateLeaf"] == [x ^ 23 for x in INPUTS], "private leaf escaped through public base")
    return [f"PASS Entry::{name} 5" for name in METHODS] + [
        f"NovaCLR priority methods={len(METHODS)} rows={5 * len(METHODS)} exceptions=0"]


def audit(out, images, methods):
    digests = {digest(p): p.stem.removeprefix("Layer") for p in images}
    require(len(digests) == 3, digests)
    bodies = {(owner, token): (name, code) for (owner, name), (token, code, _) in methods.items()}
    rows = [line.split("\t") for line in (out / "managed.tsv").read_text(encoding="ascii").splitlines()]
    roots = list(parse_events(rows))
    require(len(roots) == 75 and all(isinstance(root, LinkedFrame) for root in roots), len(roots))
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
            if event == "rethrow":
                require(code[pc:pc+2] == b"\xfe\x1a", (name, site))
            else:
                require(code[pc] in (0x28, 0x5B, 0x6F, 0x7A), (name, site))
    require(counts == {"enter": 90, "return": 3, "unwind": 87, "suspend": 69, "resume": 69,
                       "throw": 96, "rethrow": 6}, counts)
    require(callbacks == {("Entry", "Origin"): 31, ("Entry", "Relay"): 24,
                          ("Relay", "Origin"): 12, ("Relay", "Relay"): 3}, callbacks)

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
    require(observed == {"Origin": 165, "Relay": 132}, observed)


def negative(plain, audit, fx, images, out, methods):
    root = out / "invalid"
    root.mkdir()
    cases = (out / "calls.tsv").read_bytes().splitlines(keepends=True)

    def check(label, assembly, original, modified, entry):
        position = 0 if assembly == "Origin" else 1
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
        result = run_hosts(plain, audit, [*changed[:2], *fx], images[-1], inputs, directory)
        status, owner, site, error = {
            "isinst": (5, "Origin", 21, "unsupported imported exception type"),
            "field": (3, "Origin", 17, "invalid IL metadata operand"),
            "ctor": (5, "Origin", 0, "exception arguments not forwarded"),
            "scope": (5, "Relay", 0, "unsupported framework type or assembly identity"),
            "member": (3, "Relay", 67, "invalid imported exception field owner"),
        }[label]
        if label == "ctor":
            token = methods["Origin", "Bare"][1][1:5][::-1].hex().upper()
            method = "East.Leaf..ctor"
        else:
            token = methods[owner, entry][0]
            method = f"{owner}.{entry}"
        message = f"  invoke: 0x{token} IL_{site:04X}: {error} [Layer{owner}.dll!{method}]"
        lines = ["NovaCLR priority methods=1 rows=5 exceptions=0"]
        for x, answer in zip(INPUTS, inputs.read_text(encoding="utf-8").split()[2:], strict=True):
            lines += [f"Entry::{entry} input={x} expected={answer} actual=-2147483648 status={status}", message]
        require(result == (1, lines), (label, result))
        for name in ("managed.tsv", "dispatch.tsv"):
            require((directory / name).read_bytes() == b"", f"{label} reached a user instruction")

    method = methods["Origin", "Inside"][1]
    check("isinst", "Origin", method, method.replace(b"\x75\x04\x00\x00\x02", b"\x75\x02\x00\x00\x02"), "Inside")
    method = methods["Origin", "Raise"][1]
    check("field", "Origin", method, method.replace(b"\x7d\x02\x00\x00\x04", b"\x7d\x03\x00\x00\x04"), "Raise")
    ctor = b"\x02\x28\x06\x00\x00\x06\x2a"
    ctor += b"\x1e" + ctor
    check("ctor", "Origin", ctor, b"\x00" + ctor[1:], "Base")
    check("scope", "Relay", b"LayerOrigin\0", b"LayerOrigix\0", "Forward")
    method = methods["Relay", "Forward"][1]
    check("member", "Relay", method, method.replace(b"\x7b\x0f\x00\x00\x0a", b"\x7b\x0e\x00\x00\x0a"), "Forward")


def verify(hosts, runtime, out, images):
    plain, trace = (hosts / (name + ".exe") for name in ("priority_plain", "bcl_audit_host"))
    fx = framework(runtime)
    cases = out / "calls.tsv"
    inputs = [*images, *fx, plain, trace, cases, out / "raw.tsv"]
    pins = {p: digest(p) for p in inputs}
    (out / "inputs.sha256").write_text("".join(
        f"{value}  {path.name}\n" for path, value in pins.items()), encoding="utf-8")
    methods = read_methods(out)
    reference = expected(out)
    for folder, order in ((out, images[:2]), (out / "reverse", images[:2][::-1])):
        if folder != out:
            folder.mkdir()
        result = run_hosts(plain, trace, [*order, *fx], images[-1], cases, folder)
        require(result == (0, reference), result)
        audit(folder, images, methods)
        for name in ("dispatch.tsv", "managed.tsv"):
            require(digest(folder / name) == digest(out / name), f"changed {name} with load order")
    negative(plain, trace, fx, images, out, methods)
    require(all(digest(p) == value for p, value in pins.items()), "input drift")
    print("Both hosts matched 80 values per load order and 25 ill-formed input rejections")
    print("Verified 75 roots, 96 throws, 6 rethrows and 69 suspend/resume pairs per order")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    options = parser.parse_args()
    folder = options.out.resolve()
    verify(options.hosts.resolve(), options.runtime.resolve(), folder, prepare(folder))
