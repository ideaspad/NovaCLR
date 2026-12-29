"""Run delegate filters and EDI rethrows in three independently named images.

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
    "Restore", "Source", "Swallow", "Replace", "IsKnown", "Same",
    "Again", "Straight", "Guard", "Caller", "Rethrow", "LocalCatch",
    "LocalFinally", "Fresh", "ViaRethrow", "ViaLocalFinally", "ViaSwallow", "ViaReplace",
    "ViaIsKnown", "ViaNested", "FilterScalar", "Snapshot", "Any", "Preserve",
    "Text", "TextEdi", "LocalKind", "TextAction",
)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def prepare(out):
    out.mkdir(parents=True)
    require(subprocess.check_output(["dotnet", "--version"], timeout=60).strip() == b"10.0.403", "SDK")
    images = []
    for name in ("Origin", "Relay", "Entry"):
        code = (HERE / "delegate_filter" / (name + ".cs")).read_text(encoding="utf-8")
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
    for line in (out / "raw.tsv").read_text(encoding="utf-8").splitlines():
        fields = line.split("\t")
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
    require(methods["Origin", "Raise"][0] == methods["Relay", "Filter"][0], "need colliding MethodDefs")
    return methods


def expected(out):
    values = {}
    for name, line in zip(METHODS, (out / "calls.tsv").read_text(encoding="utf-8").splitlines(), strict=True):
        owner, key, *answers = line.split("\t")
        require(owner == "Entry" and name == key and len(answers) == len(INPUTS), line)
        values[name] = list(map(int, answers))
    require(values["Text"] == [51] * 5 and values["TextEdi"] == [52] * 5, "Func frame labels")
    require(values["TextAction"] == [53, 53, 53, 53, 73], "Action frame labels")
    require(values["LocalCatch"] == [42, 42, 41, 42, 17], "catch matching")
    require(values["ViaSwallow"] == [102, 102, 101, 102, 17], "reentrant predicate")
    return [f"PASS Entry::{name} 5" for name in METHODS] + [
        f"NovaCLR priority methods={len(METHODS)} rows={5 * len(METHODS)} exceptions=0"]


def audit(out, images, methods):
    digests = {digest(p): p.stem.removeprefix("Layer") for p in images}
    require(len(digests) == 3, digests)
    bodies = {(owner, token): (name, code) for (owner, name), (token, code, _) in methods.items()}
    rows = [line.split("\t") for line in (out / "managed.tsv").read_text(encoding="ascii").splitlines()]
    roots = list(parse_events(rows))
    require(len(roots) == 262 and all(isinstance(root, LinkedFrame) for root in roots), len(roots))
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
    require(counts == {"enter": 296, "return": 61, "unwind": 235, "suspend": 116, "resume": 116,
                       "throw": 262, "rethrow": 22}, counts)
    require(callbacks == {("Entry", "Origin"): 81, ("Relay", "Origin"): 67}, callbacks)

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
    require(observed == {"Origin": 156, "Relay": 162}, observed)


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
        statuses = {
            "isinst": (5, "Origin", 6, "unsupported imported exception type"),
            "endfilter": (3, "Origin", 35, "filter must terminate with endfilter"),
            "receiver": (5, "Origin", 3, "unsupported imported exception service"),
            "catch": (5, "Origin", 8, "unsupported catch type or assembly"),
            "handle": (4, "Entry", 42, "missing imported method"),
            "argument": (4, "Entry", 42, "missing imported method"),
        }
        status, owner, site, error = statuses[label]
        token = methods[owner, entry][0]
        message = f"  invoke: 0x{token} IL_{site:04X}: {error} [Layer{owner}.dll!{owner}.{entry}]"
        lines = ["NovaCLR priority methods=1 rows=5 exceptions=0"]
        for x, answer in zip(INPUTS, inputs.read_text(encoding="utf-8").split()[2:], strict=True):
            lines += [f"Entry::{entry} input={x} expected={answer} actual=-2147483648 status={status}", message]
        require(result == (1, lines), (label, result))
        for name in ("managed.tsv", "dispatch.tsv"):
            require((directory / name).read_bytes() == b"", f"{label} reached a user instruction")

    # Resolve the EDI TypeRef in LayerOrigin, independently of the caller.
    def body(owner, name):
        return methods[owner, name][1]

    edi = methods["Origin", "Restore"][2]
    require(edi[:4] == b"\x00\x01\x08\x12" and len(edi) == 5 and edi[4] & 3 == 1, edi)
    token = ((1 << 24) | (edi[4] >> 2)).to_bytes(4, "little")
    method = body("Origin", "Source")
    require(method[6] == 0x75, method)
    check("isinst", "Origin", method, method[:7] + token + method[11:], "Source")
    method = body("Origin", "Rethrow")
    check("endfilter", "Origin", method, method.replace(b"\xfe\x11", b"\xfe\x01"), "Rethrow")
    method = body("Origin", "Snapshot")
    check("receiver", "Origin", method, method.replace(b"\x6f", b"\x28", 1), "Snapshot")

    # Modify just the first catch TypeRef in the small EH table.
    source = images[0].read_bytes()
    method = body("Origin", "LocalCatch")
    require(source.count(method) == 1, "LocalCatch")
    start = source.index(method)
    table = (start + len(method) + 3) & ~3
    require(source[table] == 1 and source[table + 1] >= 16, "small EH table")
    offset = table + 12
    require(source[offset:offset + 4] == body("Origin", "Source")[7:11], "catch TypeRef")
    check("catch", "Origin", source[start:offset + 4], source[start:offset] + token, "LocalCatch")

    # An EDI and an Exception are never interchangeable even if both are
    # reference handles and the two signatures have the same byte length.
    sig = methods["Relay", "Nested"][2]
    require(sig[-2] == 0x12 and sig[-5] == 0x12 and sig[-1] != sig[-4], sig)
    check("handle", "Relay", sig, sig[:-1] + sig[-4:-3], "ViaNested")
    check("argument", "Relay", sig, sig[:-4] + sig[-1:] + sig[-3:], "ViaNested")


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
    print("Both hosts matched 140 values per load order and 30 ill-formed input rejections")
    print("Verified 262 roots, 262 throws, 22 rethrows and 116 suspend/resume pairs per order")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    options = parser.parse_args()
    folder = options.out.resolve()
    verify(options.hosts.resolve(), options.runtime.resolve(), folder, prepare(folder))
