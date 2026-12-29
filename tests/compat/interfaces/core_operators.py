"""Check constrained operators on application structs and the original .NET 10 CoreLib defaults."""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)
METHODS = ("Direct", "Default", "Unsigned", "Mixed", "Closed", "Scalar", "Minus",
           "Signed64", "Unsigned64", "Single", "Double", "Multiple", "Together",
           "Unchecked", "Override", "Overflow", "Recover", "MixedKinds", "Argument", "Local")
DOTNET = Path(shutil.which("dotnet") or "dotnet").resolve(strict=True)
RUNTIME = DOTNET.parent / "shared/Microsoft.NETCore.App/10.0.14"
CORE = RUNTIME / "System.Private.CoreLib.dll"
FACADE = RUNTIME / "System.Runtime.dll"


def run(folder, label, args, expected=0):
    status = subprocess.run(args, cwd=folder, timeout=180, capture_output=True,
                            encoding="utf-8", errors="replace")
    for extension, data in (("log", status.stdout), ("err", status.stderr)):
        (folder / f"{label}.{extension}").write_text(data, encoding="utf-8", newline="\n")
    if status.returncode != expected:
        raise RuntimeError(f"{folder}/{label} exit={status.returncode}\n{status.stdout}\n{status.stderr}")
    return status.stdout.splitlines(), status.stderr.splitlines()


def generate(root):
    compiler = DOTNET.parent / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    refs = DOTNET.parent / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    runtime = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                                  "framework": {"name": "Microsoft.NETCore.App", "version": "10.0.14"}}}
    root.mkdir(parents=True)
    run(root, "build", [DOTNET, compiler, "-nologo", "-langversion:14", "-warnaserror+", "-nostdlib+",
                        "-deterministic+", "-optimize+", *["-r:" + str(p) for p in sorted(refs.glob("*.dll"))],
                        "-out:Client.dll", HERE / "core_operators.cs.in", HERE / "core_operator_slots.cs.in"])
    (root / "Client.runtimeconfig.json").write_text(json.dumps(runtime), encoding="utf-8")
    run(root, "metadata", [DOTNET, "Client.dll", "metadata"])
    run(root, "reference", [DOTNET, "Client.dll"])
    rebound = root / "rebound"
    shutil.copyfile(root / "Client.runtimeconfig.json", rebound / "Client.runtimeconfig.json")
    run(rebound, "reference", [DOTNET, "Client.dll"])


def sha(file):
    return hashlib.sha256(file.read_bytes()).hexdigest()


def reference(root):
    rows = {}
    for name, line in zip(METHODS, (root / "reference.log").read_text().splitlines(), strict=True):
        owner, method, *values = line.split("\t")
        if owner != "Client" or method != name or len(values) != len(INPUTS) or any(
                not -(2**31) <= int(value) < 2**31 for value in values):
            raise ValueError(f"Invalid .NET 10 result {line}")
        rows[name] = line

    def values(name):
        return rows[name].split("\t")[2:]

    for name, marker in (("Override", "-9001"), ("Overflow", "-9003"), ("Argument", "-9005")):
        if values(name)[-2:] != [marker, marker] or marker in values(name)[:3]:
            raise ValueError(f"Missing expected checked exception {name}")
    if (values("Direct") != values("Default") or values("Default") == values("Unsigned") or
            values("Signed64") == values("Unsigned64") or values("Override") == values("Unchecked")):
        raise ValueError("Missing independent checked, ordinary or signedness controls")
    return rows


def manifest(root):
    methods = {}
    copies = set()
    for line in (root / "metadata.log").read_text().splitlines():
        fields = line.split("\t")
        if fields[0] == "copy":
            copies.add(fields[1])
            continue
        tag, assembly, token, name, code, flags, result, last = fields
        if tag != "il" or not token.startswith("06") or flags != "IL" or (assembly, token) in methods:
            raise ValueError(f"Unexpected method identity {line}")
        methods[assembly, token] = name, bytes.fromhex(code), result, last
    if copies != {"rebound", "owner", "signedness", "result", "duplicate"}:
        raise ValueError(f"Missing MethodImpl controls {copies}")
    return methods


# The interface, declaring method and callback signatures are read independently
# of NovaCLR. Overloads can have identical stack representations or struct layouts.
SLOTS = {
    "Default": ("Multiply", "Int32", "Amount"),
    "Unsigned": ("Multiply", "UInt32", "Scale"),
    "Mixed": ("Multiply", "Scale", "Amount"),
    "Closed": ("Multiply", "Factor", "Factor"),
    "Scalar": ("Multiply", "Amount", "Int32"),
    "Minus": ("Subtraction", "Scale", "Amount"),
    "Signed64": ("Multiply", "Int64", "Int64"),
    "Unsigned64": ("Multiply", "UInt64", "UInt64"),
    "Single": ("Multiply", "Single", "Single"),
    "Double": ("Multiply", "Double", "Double"),
    "Increment": ("Increment", "Factor", "Factor"),
    "Negation": ("UnaryNegation", "Factor", "Amount"),
    "Overflow": ("Multiply", "Int32", "Amount"),
}
GROUPS = {"Multiple": ("Increment", "Negation", "Default"),
          "Together": ("Default", "Unsigned", "Mixed", "Closed", "Scalar", "Minus"),
          "Recover": ("Overflow", "Default"), "MixedKinds": ("Closed",), "Argument": ("Default",)}


def crossings():
    for entry in METHODS:
        for n in INPUTS:
            extreme = n in INPUTS[-2:]
            if entry == "Argument" and extreme:
                continue  # Exception during evaluation of the second argument.
            for slot in GROUPS.get(entry, (entry,) if entry in SLOTS else ()):
                caller = {"Multiple": "Compose", "MixedKinds": "Product"}.get(
                    entry, "Subtract" if slot == "Minus" else "Multiply")
                event = "unwind" if slot == "Overflow" and extreme else "return"
                yield "Client::" + entry, "Client." + caller, slot, event


def verify_audit(work, methods, client, rebound):
    core = sha(CORE)
    sdk = "System.Private.CoreLib"
    ids = {client: "Client", core: sdk}
    raw = Counter()
    events = Counter()

    def inspect(line):
        entry, source, caller, point, operand, target, callee, label, event = line.split("\t")
        origin, code, _, _ = methods[ids[source], caller]
        destination, _, result, last = methods[ids[target], callee]
        owner, name = destination.split(".", 1)
        expected = ("System.Numerics." if target == core else "") + owner + "::" + name
        offset = int(point.removeprefix("IL_"), 16)
        if (expected != label or source == target or not operand.startswith("0A") or
                code[offset:offset + 2] != b"\xfe\x16" or code[offset + 6] != 0x28 or
                int.from_bytes(code[offset + 7:offset + 11], "little") != int(operand, 16)):
            raise ValueError(f"Invalid constrained call edge {line}")
        if event == "enter" and source == core:
            raw["System.Numerics." + origin.replace(".", "::", 1), f"IL_{offset + 6:04X}",
                "28", operand, entry, caller] += 1
        events[event] += 1
        return entry, source, origin, destination, last, result, event

    lines = (work / "edges.tsv").read_text().splitlines()
    records = iter(lines)
    for entry, origin, slot, terminal in crossings():
        operator, last, result = SLOTS[slot]
        callback = "Alternative" if rebound and slot == "Default" else "op_" + operator
        owner = "Throwing" if slot == "Overflow" else "Factor"
        outer, inner = next(records), next(records)
        if terminal == "unwind":
            # NY4 records the original checked operation before the two
            # cross-image exits. Require the precise application callback.
            failure = next(records).split("\t")
            token, label = inner.split("\t")[6:8]
            offset = int(failure[3].removeprefix("IL_"), 16)
            code = methods["Client", token][1]
            if (failure != [entry, client, token, f"IL_{offset:04X}", "00000000",
                            client, token, label, "throw"] or code[offset] != 0xd8):
                raise ValueError(f"Unexpected original mul.ovf site {failure}")
            events["throw"] += 1
        leave, done = next(records), next(records)
        a, b, c, d = map(inspect, (outer, inner, leave, done))
        if (a[:3] != (entry, client, origin) or a[-1] != "enter" or
                not a[3].endswith(".op_Checked" + operator) or
                b[:3] != (entry, core, a[3]) or b[-1] != "enter" or
                b[3].split(".", 1)[0] != owner or b[3].rsplit(".", 1)[-1] != callback or
                b[4:6] != (last, result) or (c[-1], d[-1]) != (terminal, terminal) or
                inner.rsplit("\t", 1)[0] != leave.rsplit("\t", 1)[0] or
                outer.rsplit("\t", 1)[0] != done.rsplit("\t", 1)[0]):
            raise ValueError(f"Wrong checked implementation, signature or unwind {entry} {slot}\n{a}\n{b}")
    observed = Counter(tuple(row.split("\t")) for row in (work / "raw.tsv").read_text().splitlines()
                       if row.startswith("System.Numerics.") and "::op_Checked" in row)
    if events.total() != len(lines) or observed != raw:
        raise ValueError(f"Unexpected foreign event or mismatched IL_ call opcode in {work}")
    return events


def verify(root, native, audit):
    methods = manifest(root)
    original = reference(root)
    rebound = reference(root / "rebound")
    changed = {name for name in METHODS if original[name] != rebound[name]}
    if changed != {"Direct", "Default", "Together", "Multiple", "Recover", "Argument"}:
        raise ValueError(f"Unexpected MethodImpl changes {changed}")
    print(f"CoreLib={sha(CORE)} System.Runtime={sha(FACADE)}", flush=True)
    print(f"Client={sha(root / 'Client.dll')} rebound={sha(root / 'rebound/Client.dll')}", flush=True)
    if not native:
        return
    count = len(METHODS) * len(INPUTS)
    expected = [f"PASS Client::{name} 5" for name in METHODS]
    expected.append(f"NovaCLR priority methods={len(METHODS)} rows={count} exceptions=0")
    events = Counter()

    def command(work, image, rows, images):
        work.mkdir(exist_ok=True)
        table = work / "expected.tsv"
        table.write_text("".join(row + "\n" for row in rows), encoding="utf-8", newline="\n")
        return [*[arg for lib in images for arg in ("--load", lib)], image / "Client.dll", table]

    for label, folder, rows, images in (("direct", root, original, (CORE, FACADE)),
                                        ("reverse", root, original, (FACADE, CORE)),
                                        ("changed", root / "rebound", rebound, (CORE, FACADE))):
        work = root / label
        args = command(work, folder, rows.values(), images)
        if run(work, "native", [native, *args]) != (expected, []):
            raise ValueError(f"Native comparison failed in {work}")
        if audit:
            if run(work, "audit", [audit, *args, work / "raw.tsv", work / "edges.tsv"]) != (expected, []):
                raise ValueError(f"Audit comparison failed in {work}")
            events += verify_audit(work, methods, sha(folder / "Client.dll"), folder != root)

    controls = {"only-core": (CORE,), "only-facade": (FACADE,)}
    for name in ("signedness", "result", "owner", "duplicate"):
        controls[name] = (CORE, FACADE)
    for name, images in controls.items():
        work = root / name
        rows = original["Default"], original["Local"]
        args = command(work, root if len(images) == 1 else work, rows, images)
        output, errors = run(work, "invalid", [native, *args], expected=1)
        reason = "assembly: missing identity" if len(images) == 1 else (
            "duplicate imported static MethodImpl" if name == "duplicate" else "invalid imported static MethodImpl")
        status = 4 if len(images) == 1 else 3
        if output != ["PASS Client::Local 5", "NovaCLR priority methods=2 rows=10 exceptions=0"] or len(errors) != 10:
            raise ValueError(f"Missing refusal or recovery {work}")
        for i, (n, expected_value) in enumerate(zip(INPUTS, rows[0].split("\t")[2:], strict=True)):
            sentinel = 2147483647 if expected_value == "-2147483648" else -2147483648
            message = f"Client::Default input={n} expected={expected_value} actual={sentinel} status={status}"
            if (errors[2 * i] != message or reason not in errors[2 * i + 1] or
                    "IL_0002" not in errors[2 * i + 1] or "[Client.dll!Client.Multiply]" not in errors[2 * i + 1]):
                raise ValueError(f"Unexpected negative evidence {work}\n{errors}")
    rejected = len(controls) * len(INPUTS)
    print(f"Microsoft={count * 2} NovaCLR={count * 3} audit={count * 3 if audit else 0} "
          f"events={dict(events)} rejections={rejected} recoveries={rejected}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--out", type=Path)
    mode.add_argument("--replay", type=Path)
    parser.add_argument("--native", type=Path)
    parser.add_argument("--audit", type=Path)
    args = parser.parse_args()
    native = args.native.resolve(strict=True) if args.native else None
    audit = args.audit.resolve(strict=True) if args.audit else None
    if audit and not native:
        parser.error("--audit requires --native")
    if args.out or args.replay:
        root = (args.out or args.replay).resolve()
        if args.out:
            generate(root)
        verify(root, native, audit)
    elif native:
        with tempfile.TemporaryDirectory(prefix="NovaCLR-core-operators-") as folder:
            root = Path(folder) / "inputs"
            generate(root)
            verify(root, native, audit)
    else:
        parser.error("provide --native HOST or --out NEW or --replay EXISTING")
