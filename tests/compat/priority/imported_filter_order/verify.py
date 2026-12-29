"""Check nested managed filters, cleanup and rethrow across three application assemblies."""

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


# Each numbered action appends a digit. The original search (1) is paused
# while the nested exception is thrown, caught and cleaned up (2, 3, 4).
# Both filters (5, 8) see the state before their respective finally (6, 9).
MASKS = {
    "Distinct": 123456789, "Reused": 123456789, "Replaced": 123456789,
    "Dispatch": 9, "Recovery": 156789, "Wide": 8,
}


def prepare(work, cases):
    sdk, = [Path(line[len(SDK) + 2:-1]) for line in run(work, "dotnet", "--list-sdks")
            if line.startswith(f"{SDK} [")]
    refs = sdk.parent / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    libs = ("System.Runtime", "System.Console", "System.Reflection", "System.Collections")
    csc = ["dotnet", sdk / SDK / "Roslyn/bincore/csc.dll", "-nologo", "-noconfig", "-nostdlib+",
           "-langversion:14", "-optimize+", "-deterministic+", "-debug-", "-warnaserror+",
           *(f"-r:{refs / (lib + '.dll')}" for lib in libs)]
    dependencies = []
    for name in ("SearchSource", "SearchBridge", "SearchApp"):
        target = "exe" if name == "SearchApp" else "library"
        run(work, *csc, f"-target:{target}", f"-out:{name}.dll", *dependencies, cases / (name + ".cs"))
        dependencies.append(f"-r:{name}.dll")
    config = {"runtimeOptions": {"tfm": "net10.0", "framework": {"name": "Microsoft.NETCore.App", "version": FX}}}
    (work / "SearchApp.runtimeconfig.json").write_text(json.dumps(config), encoding="utf8")
    rows = run(work, "dotnet", "--fx-version", FX, "SearchApp.dll")
    expected = ["\t".join(("SearchApp", name, *(str(mask ^ x) for x in INPUTS))) for name, mask in MASKS.items()]
    check(rows == expected, "unexpected .NET exception identity or handler order")
    (work / "cases.tsv").write_text("\n".join(rows) + "\n", encoding="ascii")
    return sdk.parent / "shared/Microsoft.NETCore.App" / FX


def sequence(entry):
    def events(name, actions):
        return [(name, action) for action in actions.split()]

    if entry == "Dispatch":
        return (events("Forward", "enter") + events("Dispatch", "enter throw suspend resume unwind") +
                events("Forward", "unwind"))
    if entry == "Wide":
        return events("Wide", "enter throw suspend resume rethrow suspend resume unwind")
    bridge = "Automatic" if entry == "Recovery" else "Search"
    steps = events(bridge, "enter") + events("Raise", "enter throw suspend")
    if entry != "Recovery":
        steps += events("Predicate", "enter throw suspend resume rethrow")
        if entry == "Replaced":
            steps += events("Predicate", "throw")
        steps += events("Predicate", "unwind")
    steps += events("Raise", "resume suspend resume unwind")
    steps += events(bridge, "rethrow suspend resume unwind")
    if entry == "Recovery":
        steps += events("Copy", "enter return")
    return steps


def audit(work, path):
    rows = [line.split("\t") for line in path.read_text(encoding="ascii").splitlines()]
    # Validate the nested suspended stacks independently from the event order.
    list(parse_events(rows))
    expected = [(f"SearchApp::{name}", member, action)
                for name in MASKS for _ in INPUTS for member, action in sequence(name)]
    with ExitStack() as stack:
        images = {}
        for module in ("SearchSource", "SearchBridge", "SearchApp"):
            dll = work / (module + ".dll")
            digest = sha256(dll.read_bytes()).hexdigest()
            images[digest] = stack.enter_context(closing(Image(dll, digest)))
        for row, event in zip(rows, expected, strict=True):
            entry, origin, caller, location, operand, target, token, name, action = row
            method = images[target].method(token)
            check(method.ordinary_il() and method.full_name == name, row)
            check((entry, method.name, action) == event, (row, event))
            offset = int(location[3:], 16)
            code = images[origin].method(caller).code
            if action in ("enter", "return", "unwind"):
                check(code[offset] == 0x28 and int.from_bytes(code[offset + 1:offset + 5], "little") ==
                      int(operand, 16), row)
            elif action == "rethrow":
                check(code[offset:offset + 2] == b"\xfe\x1a", row)
            elif action == "throw":
                check(code[offset] == (0x6F if method.name == "Dispatch" else 0x7A), row)
    print(f"Verified {len(rows)} managed events in {path.name}")


def verify(work, native, traced, cases):
    fx = prepare(work, cases)
    loads = ("SearchSource.dll", "SearchBridge.dll", fx / "System.Runtime.dll", fx / "System.Private.CoreLib.dll")
    summary = f"methods={len(MASKS)} rows={len(MASKS) * len(INPUTS)}"
    expected = [f"PASS SearchApp::{name} {len(INPUTS)}" for name in MASKS]
    expected.append(f"NovaCLR priority {summary} exceptions=0")
    for label, order in (("direct", loads), ("reverse", loads[::-1])):
        args = [part for item in order for part in ("--load", item)] + ["SearchApp.dll", "cases.tsv"]
        check(run(work, native, *args) == expected, f"plain results differ for {label}")
        if traced:
            dispatch = work / f"{label}-dispatch.tsv"
            managed = work / f"{label}-managed.tsv"
            check(run(work, traced, *args, dispatch, managed) == expected, f"audit results differ for {label}")
            audit(work, managed)
            if label == "reverse":
                for file in (dispatch, managed):
                    check(file.read_bytes() == (work / file.name.replace("reverse", "direct")).read_bytes(),
                          f"registration order changed {file.name}")
    print(f"Cross-image filters matched .NET {FX} in both registration orders, {summary}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--audit", type=Path)
    parser.add_argument("--cases", type=Path, default=HERE)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="filter-order-") as folder:
        verify(Path(folder), args.native.resolve(strict=True), args.audit.resolve(strict=True) if args.audit else None,
               args.cases.resolve(strict=True))
