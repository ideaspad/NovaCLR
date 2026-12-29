"""Verify CoreLib exception constructors across two separately loaded libraries."""

import argparse
from contextlib import ExitStack, closing
from hashlib import sha256
import json
from pathlib import Path
import sys
import tempfile

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from method_delegate.verify import FX, INPUTS, SDK, Image, run
from linked_events import parse_events
from priority_joint import check


OVERFLOW = 0x80131516 - 2**32
ARITHMETIC = 0x80070216 - 2**32
MASKS = {
    "Default": OVERFLOW ^ 123456, "Text": OVERFLOW ^ 123456, "NullText": OVERFLOW ^ 123456,
    "Filter": 12345678, "Replace": OVERFLOW ^ ARITHMETIC ^ 12345,
    "Base": ARITHMETIC, "Empty": OVERFLOW, "Local": 19,
}
ASSEMBLIES = ("OverflowSource", "OverflowBridge", "OverflowApp")


def prepare(work, cases):
    sdk, = [Path(line[len(SDK) + 2:-1]) for line in run(work, "dotnet", "--list-sdks")
            if line.startswith(f"{SDK} [")]
    refs = sdk.parent / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    libs = ("System.Runtime", "System.Console", "System.Reflection", "System.Collections")
    csc = ["dotnet", sdk / SDK / "Roslyn/bincore/csc.dll", "-nologo", "-noconfig", "-nostdlib+",
           "-langversion:14", "-optimize+", "-deterministic+", "-debug-", "-warnaserror+",
           *(f"-r:{refs / (lib + '.dll')}" for lib in libs)]
    references = []
    for name in ASSEMBLIES:
        target = "exe" if name == "OverflowApp" else "library"
        run(work, *csc, f"-target:{target}", f"-out:{name}.dll", *references, cases / (name + ".cs"))
        references.append(f"-r:{name}.dll")
    config = {"runtimeOptions": {"tfm": "net10.0", "framework": {"name": "Microsoft.NETCore.App", "version": FX}}}
    (work / "OverflowApp.runtimeconfig.json").write_text(json.dumps(config), encoding="ascii")
    rows = run(work, "dotnet", "--fx-version", FX, "OverflowApp.dll")
    expected = ["\t".join(("OverflowApp", name, *(str(value ^ x) for x in INPUTS))) for name, value in MASKS.items()]
    check(rows == expected, "unexpected reference message, HRESULT or filter sequence")
    (work / "cases.tsv").write_text("\n".join(rows) + "\n", encoding="ascii")
    return sdk.parent / "shared/Microsoft.NETCore.App" / FX


def events(method, actions):
    return [(method, action) for action in actions.split()]


def construction(kind, arity, resource):
    outer = f"System.{kind}Exception::.ctor/{arity}"
    steps = events(outer, "enter")
    if resource:
        getter = f"System.SR::get_Arg_{kind}Exception"
        steps += events(getter, "enter") + events("System.SR::GetResourceString", "service")
        steps += events(getter, "return")
    bases = ["System.SystemException::.ctor/1", "System.Exception::.ctor/1", "System.Exception::.ctor/0"]
    if kind == "Overflow":
        bases.insert(0, "System.ArithmeticException::.ctor/1")
    for base in bases:
        steps += events(base, "enter")
    steps += events("System.Object::.ctor/0", "enter return")
    for base in reversed(bases):
        steps += events(base, "return")
        if base != "System.Exception::.ctor/0":
            steps += events("System.Exception::set_HResult", "enter return")
    return steps + events(outer, "return")


def sequence(name):
    if name == "Local":
        return []
    if name == "Filter":
        caller, predicate = "OverflowBridge::Filter", "OverflowSource::Reject"
        return (events(caller, "enter throw suspend") + events(predicate, "enter") +
                construction("Overflow", 0, True) + events(predicate, "throw unwind") +
                events(caller, "resume suspend resume rethrow suspend resume unwind"))
    if name == "Replace":
        method = "OverflowSource::Replace"
        return (events(method, "enter") + construction("Arithmetic", 1, False) +
                events(method, "throw suspend resume") + construction("Overflow", 1, False) +
                events(method, "throw suspend resume suspend resume unwind"))
    if name in ("Base", "Empty"):
        method = "OverflowSource::" + name
        if name == "Base":
            return events(method, "enter") + construction("Arithmetic", 0, True) + events(method, "throw unwind")
        return events(method, "enter") + construction("Overflow", 1, False) + events(method, "return")
    caller, source = "OverflowBridge::Forward", "OverflowSource::Raise"
    return (events(caller, "enter") + events(source, "enter") +
            construction("Overflow", int(name != "Default"), name != "Text") +
            events(source, "throw suspend resume unwind") + events(caller, "rethrow suspend resume unwind"))


def audit(work, core, trace):
    rows = [line.split("\t") for line in trace.read_text(encoding="ascii").splitlines()]
    # Validate the entire stream, including the string comparisons after catch.
    list(parse_events(rows))
    watched = ("OverflowBridge::", "OverflowSource::", "System.OverflowException::",
               "System.ArithmeticException::", "System.SystemException::", "System.Exception::",
               "System.Object::.ctor", "System.SR::")
    expected = [(f"OverflowApp::{entry}", *event) for entry in MASKS for _ in INPUTS for event in sequence(entry)]
    actual = []
    with ExitStack() as stack:
        images = {}
        names = {}
        for dll in [core, *(work / (name + ".dll") for name in ASSEMBLIES)]:
            digest = sha256(dll.read_bytes()).hexdigest()
            images[digest] = stack.enter_context(closing(Image(dll, digest)))
            names[dll.stem] = digest
        for row in rows:
            if not row[7].startswith(watched):
                continue
            root, origin, caller, site, operand, target, token, name, action = row
            method = images[target].method(token)
            check(method.ordinary_il() and method.full_name == name, row)
            defining = "System.Private.CoreLib" if name.startswith("System.") else method.owner
            check(target == names[defining], row)
            if action in ("enter", "return", "unwind", "service"):
                code, reference = images[origin].site(caller, site, operand)
                check(reference == (method.name, method.signature.hex(), ""), row)
                allocated = method.name == ".ctor" and origin != target
                check(code.startswith("73" if allocated else "28"), row)
                if allocated:
                    check(origin == names["OverflowSource"] and operand.startswith("0A"), row)
                    parent = images[origin].row(10, int(operand[2:], 16))[0]
                    check(parent & 7 == 1, row)
                    _, type_name, namespace = images[origin].row(1, parent >> 3)
                    owner = images[origin].string(namespace) + "." + images[origin].string(type_name)
                    check(owner == method.owner, row)
                if origin == target:
                    check(token == operand, row)
            if method.name == ".ctor":
                check(method.signature in (b"\x20\x00\x01", b"\x20\x01\x01\x0e"), row)
                name += "/" + str(method.signature[1])
            actual.append((root, name, action))
    for got, want in zip(actual, expected, strict=True):
        check(got == want, (got, want))
    print(f"Verified constructor and exception order across {len(rows)} managed events in {trace.name}")


def verify(work, native, traced, cases):
    fx = prepare(work, cases)
    core = fx / "System.Private.CoreLib.dll"
    loads = ("OverflowSource.dll", "OverflowBridge.dll", fx / "System.Runtime.dll", core)
    summary = f"methods={len(MASKS)} rows={len(MASKS) * len(INPUTS)}"
    expected = [f"PASS OverflowApp::{name} {len(INPUTS)}" for name in MASKS]
    expected.append(f"NovaCLR priority {summary} exceptions=0")
    for label, order in (("direct", loads), ("reverse", loads[::-1])):
        args = [part for item in order for part in ("--load", item)] + ["OverflowApp.dll", "cases.tsv"]
        check(run(work, native, *args) == expected, f"plain results differ for {label}")
        if traced:
            dispatch = work / f"{label}-dispatch.tsv"
            managed = work / f"{label}-managed.tsv"
            check(run(work, traced, *args, dispatch, managed) == expected, f"audit results differ for {label}")
            audit(work, core, managed)
            if label == "reverse":
                for path in (dispatch, managed):
                    check(path.read_bytes() == (work / path.name.replace("reverse", "direct")).read_bytes(),
                          f"registration order changed {path.name}")
    print(f"Constructed exceptions matched .NET {FX} in both registration orders, {summary}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--audit", type=Path)
    parser.add_argument("--cases", type=Path, default=HERE)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="overflow-constructors-") as folder:
        verify(Path(folder), args.native.resolve(strict=True), args.audit.resolve(strict=True) if args.audit else None,
               args.cases.resolve(strict=True))
