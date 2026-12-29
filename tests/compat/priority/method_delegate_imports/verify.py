"""Check MethodInfo factory calls and physical delegated IL in two colliding assemblies."""

import argparse
from collections import Counter
from contextlib import ExitStack, closing
from hashlib import sha256
import json
from pathlib import Path
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from method_delegate.verify import FX, INPUTS, SDK, checked_slots, run
from priority_joint import CORE_SHA, Image, Replay, check
from priority_virtual_calls import verifies_slot
from joint_stream import OUTCOME, actual_visit, fields
from linked_events import LinkedFrame


# Expected physical roots, in order. A failed factory must never invoke a user body.
GENERIC = ("Core", "060088D7", "return")
BOUND = ("Core", "060088D8", "return")
STATIC = ("Core", "0600874B", "return")
INSTANCE = ("Core", "0600874C", "return")
READ = ("East", "06000001", "return")
OTHER = ("West", "06000001", "return")
FIXED = ("East", "06000003", "return")
APPLY = ("East", "06000006", "return")
EAST = ("East", "06000007", "return")
WEST = ("West", "06000007", "return")
CASES = {
    "Existing": ((19, 43), [GENERIC, STATIC, READ, OTHER]),
    "Static": ((19, 43), [GENERIC, STATIC, READ, OTHER]),
    "Instance": ((33 ^ 5, 57 ^ 11), [("East", "06000005", "return"), BOUND, ("West", "06000005", "return"),
                                     INSTANCE, FIXED, ("West", "06000003", "return")]),
    "Virtual": ((65, 73), [EAST, BOUND, WEST, BOUND, APPLY, ("West", "06000006", "return")]),
    "Mismatch": ((65,), [WEST, ("Core", "060088D8", "unwind"), EAST, BOUND, APPLY]),
    "WrongShape": ((43,), [("Core", "060088D7", "unwind"), GENERIC, OTHER]),
    "Identity": ((19,), [GENERIC, GENERIC, READ]),
    "Inherited": ((33,), [EAST, BOUND, FIXED]),
}


def prepare(work):
    sdk, = [Path(line[len(SDK) + 2:-1]) for line in run(work, "dotnet", "--list-sdks")
            if line.startswith(f"{SDK} [")]
    refs = sdk.parent / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    libs = ("System.Runtime", "System.Console", "System.Reflection", "System.Collections")
    csc = ["dotnet", sdk / SDK / "Roslyn/bincore/csc.dll", "-nologo", "-noconfig", "-nostdlib+",
           "-langversion:14", "-optimize+", "-deterministic+", "-debug-", "-warnaserror+",
           *(f"-r:{refs / (lib + '.dll')}" for lib in libs)]
    for name in ("East", "West"):
        run(work, *csc, "-target:library", f"-out:{name}.dll", f"-define:{name.upper()}", HERE / "Targets.cs")
    run(work, *csc, "-target:exe", "-out:ReaderApp.dll", "-r:East=East.dll", "-r:West=West.dll",
        HERE / "ReaderApp.cs")
    config = {"runtimeOptions": {"tfm": "net10.0", "framework": {"name": "Microsoft.NETCore.App", "version": FX}}}
    (work / "ReaderApp.runtimeconfig.json").write_text(json.dumps(config), encoding="utf8")
    rows = run(work, "dotnet", "--fx-version", FX, "ReaderApp.dll")
    expected = []
    for name, (masks, _) in CASES.items():
        def value(x):
            if len(masks) == 1:
                return x ^ masks[0]
            total = (x ^ masks[0]) * 31 + (x ^ masks[1])
            return (total + (1 << 31)) % (1 << 32) - (1 << 31)
        expected.append("\t".join(["ReaderApp", name, *(str(value(x)) for x in INPUTS)]))
    check(rows == expected, "wrong Microsoft reference")
    (work / "cases.tsv").write_text("\n".join(rows) + "\n", encoding="ascii")
    return sdk.parent / "shared/Microsoft.NETCore.App" / FX


def check_invoke(app, row, target):
    _, _, caller, site, operand, _, token, name = row
    opcode, reference = app.site(caller, site, operand)
    check(opcode.startswith("6f") and reference == ("Invoke", "200113011300", ""), "wrong invoke site")
    owner = app.row(10, int(operand[2:], 16))[0]
    check(owner & 7 == 4, "unknown delegate owner")
    spec = app.blob(app.row(27, owner >> 3)[0])
    check(len(spec) == 6 and spec[:2] == b"\x15\x12" and spec[2] & 3 == 1 and
          spec[3:] == b"\x02\x08\x08", "expected a closed int-to-int delegate")
    _, type_name, namespace = app.row(1, spec[2] >> 2)
    check(app.string(type_name) == "Func`2" and app.string(namespace) == "System", "expected System.Func")
    method = target.method(token)
    expected = {"06000001": ("Shared.Reader::Read", "00010808"),
                "06000003": ("Shared.Reader::Fixed", "20010808"),
                "06000006": ("Shared.Derived::Apply", "20010808")}
    check(method.ordinary_il() and name == method.full_name and expected[token] == (name, method.signature.hex()),
          "wrong delegated method or signature")


def audit(work, images):
    app, core = images["ReaderApp"], images["Core"]
    by_digest = {image.sha: image for image in images.values()}
    check(len(by_digest) == 4, "expected four distinct images")
    for name in ("East", "West"):
        lib = images[name]
        check(lib.method("06000002").full_name == "Shared.Reader::Apply" and
              verifies_slot(lib, "06000002", "06000006", (), ()) == "override", "invalid application virtual slot")
    slots = checked_slots(core)
    replay = Replay(app, by_digest, virtual_calls=slots)
    roots, routes, visits, events, services = [], [], Counter(), Counter(), Counter()
    with (work / "managed.tsv").open("rb") as stream:
        for tree, _ in replay.parsed(stream):
            check(isinstance(tree, LinkedFrame) and tree.row[1] == app.sha, "unverified root")
            entry, _, caller, site, operand, dest, token, name = tree.row
            check(app.method(caller).full_name == entry, "wrong entry method")
            roots.append((entry, dest, token, tree.outcome))
            invoke = dest != CORE_SHA and not name.endswith("::.ctor")
            if invoke:
                check_invoke(app, tree.row, by_digest[dest])
                check(not tree.children and tree.outcome == "return", "unexpected target body flow")
            if dest == CORE_SHA or invoke:
                routes.append((entry, caller, site, operand, token if not invoke else "Invoke", tree.outcome))
            for event in tree.events():
                row, kind = event.row, event.event
                if not invoke:
                    replay.classify(row, kind, True)
                events[kind] += 1
                if kind == "enter" and row[1:] in slots:
                    visits[row[6]] += 1
                if kind == "throw":
                    check((row[1], row[2], row[3]) == (CORE_SHA, "0600874D", "IL_0053") and
                          core.method(row[2]).code[0x53] == 0x7a, "unexpected failure edge")
                if kind == "service":
                    check(row[5] == CORE_SHA, "unexpected non-framework service")
                    services[row[6]] += 1
    expected = [("ReaderApp::" + name, images[image].sha, token, result)
                for name, (_, cases) in CASES.items() for _ in INPUTS for image, token, result in cases]
    check(roots == expected, "wrong order, target image, MethodDef or recovery")
    check(visits == {"060008C0": 75, "06008720": 75, "0600874B": 30, "0600874C": 30}, "wrong virtual edges")
    check(services == {"0600835F": 300, "06000717": 75, "06008361": 75, "060004C8": 75, "06001F56": 10},
          "unexpected allocation, binding or exception services")
    check(events == {"enter": 3245, "return": 3215, "unwind": 30, "service": 535, "throw": 10}, "changed event counts")
    actual, previous = [], None
    with (work / "dispatch.tsv").open("rb") as stream:
        for raw in stream:
            route = fields(raw, 6)
            kind = route[2]
            if kind in OUTCOME or kind == "1000A":
                check(previous is not None, "orphan dispatch")
                actual_visit(app, previous, route)
                actual.append((*route[4:], route[1], previous[3], "Invoke" if kind == "1000A" else route[3],
                               OUTCOME.get(kind, "return")))
            previous = route
    check(actual == routes, "missing or misrouted delegate dispatch")
    return len(roots), sum(events.values())


def missing_image(work, host, fx):
    # West deliberately has the same TypeDefs and MethodDefs as East.
    probe = "ReaderApp\tIdentity\t" + "\t".join(str(x ^ 19) for x in INPUTS)
    (work / "missing.tsv").write_text(probe + "\n", encoding="ascii")
    cmd = [host, "--load", fx / "System.Private.CoreLib.dll", "--load", fx / "System.Runtime.dll",
           "--load", "West.dll", "ReaderApp.dll", "missing.tsv", "missing-dispatch.tsv", "missing-managed.tsv"]
    result = subprocess.run(cmd, cwd=work, capture_output=True, timeout=180)
    check(result.returncode == 1 and result.stdout.decode().splitlines() ==
          ["NovaCLR priority methods=1 rows=5 exceptions=0"], "missing East accepted")
    errors = result.stderr.decode().splitlines()
    check(len(errors) == 2 * len(INPUTS), "wrong rejection count")
    for i, x in enumerate(INPUTS):
        check(errors[i * 2] == f"ReaderApp::Identity input={x} expected={x ^ 19} actual=-2147483648 status=5" and
              errors[i * 2 + 1].startswith("  invoke: 0x06000007 IL_") and
              errors[i * 2 + 1].endswith("[ReaderApp.dll!ReaderApp.Identity]"), "wrong missing image rejection")
    check(not (work / "missing-dispatch.tsv").read_bytes() and not (work / "missing-managed.tsv").read_bytes(),
          "unverified image reached execution")
    print("Missing East rejected before execution, rows=5")


def verify(work, host):
    fx = prepare(work)
    missing_image(work, host, fx)
    with ExitStack() as stack:
        images = {"Core": stack.enter_context(closing(Image(fx / "System.Private.CoreLib.dll", CORE_SHA)))}
        for name in ("East", "West", "ReaderApp"):
            file = work / (name + ".dll")
            images[name] = stack.enter_context(closing(Image(file, sha256(file.read_bytes()).hexdigest())))
        prior = None
        for left, right in (("East", "West"), ("West", "East")):
            rows = run(work, host, "--load", fx / "System.Private.CoreLib.dll", "--load", fx / "System.Runtime.dll",
                       "--load", left + ".dll", "--load", right + ".dll", "ReaderApp.dll", "cases.tsv",
                       "dispatch.tsv", "managed.tsv")
            check(rows == [f"PASS ReaderApp::{name} 5" for name in CASES] +
                  ["NovaCLR priority methods=8 rows=40 exceptions=0"], "incomplete application output")
            roots, events = audit(work, images)
            capture = tuple((work / name).read_bytes() for name in ("dispatch.tsv", "managed.tsv"))
            check(prior is None or prior == capture, "load order changed the verified stream")
            prior = capture
            print(f"{left} first, rows=40 roots={roots} events={events}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--audit", required=True, type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="delegate-imports-") as directory:
        verify(Path(directory), args.audit.resolve(strict=True))
