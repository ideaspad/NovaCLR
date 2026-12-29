"""TASK-031. Compare C# 14 indexable patterns and direct Index/Range calls to .NET 10.0.14.

Run with --native priority_plain.exe --audit bcl_audit_host.exe. Any divergence,
missing original IL frame or unexpected native substitution exits nonzero.
"""

import argparse
from collections import Counter
from contextlib import closing
from hashlib import sha256
import json
from pathlib import Path
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from method_delegate.verify import CORE_SHA, FX, INPUTS, SDK, Image, check, run


# MethodDefs of the pinned CoreLib. Read each call operand from the caller PE.
OFFSET, VALUE, FROM_END = "060015B0", "060015AE", "060015AF"
START, END, PAIR = "06001CB0", "06001CB1", "06001CBA"
THROW, EXCEPTION, TUPLE = "06001CBB", "06000C9F", "06002A7F"
DIRECT = {OFFSET, VALUE, FROM_END, START, END, PAIR}
ROOTS = {
    "Indexed": [OFFSET],
    "Sliced": [START, OFFSET, END, OFFSET],
    "Coordinates": [PAIR],
    "Edges": [OFFSET, OFFSET],
    "Fault": [PAIR],
    "Negative": [PAIR],
    "Inspect": [FROM_END, VALUE],
    "Recovery": [PAIR, PAIR],
    "Element": [PAIR, START, OFFSET],
    "Boundary": [PAIR, PAIR],
}


def prepare(work, cases):
    sdk, = [Path(line[len(SDK) + 2:-1]) for line in run(work, "dotnet", "--list-sdks")
            if line.startswith(f"{SDK} [")]
    refs = sdk.parent / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    libs = ("System.Runtime", "System.Console", "System.Reflection", "System.Memory")
    run(work, "dotnet", sdk / SDK / "Roslyn/bincore/csc.dll", "-nologo", "-noconfig", "-nostdlib+",
        "-langversion:14", "-optimize+", "-deterministic+", "-debug-", "-warnaserror+", "-target:exe",
        "-out:RangeOffsets.dll", *(f"-r:{refs / (name + '.dll')}" for name in libs), cases / "RangeOffsets.cs")
    options = {"tfm": "net10.0", "framework": {"name": "Microsoft.NETCore.App", "version": FX}}
    (work / "RangeOffsets.runtimeconfig.json").write_text(json.dumps({"runtimeOptions": options}), encoding="utf8")
    rows = run(work, "dotnet", "--fx-version", FX, "RangeOffsets.dll")
    check(len(rows) == len(ROOTS), "missing .NET method")
    for name, line in zip(ROOTS, rows):
        owner, method, *answers = line.split("\t")
        check((owner, method, len(answers)) == ("RangeOffsets", name, len(INPUTS)), "wrong reference shape")
        if name == "Fault":
            check(list(map(int, answers)) == [x ^ 31 for x in INPUTS], "missing reference ParamName")
    (work / "cases.tsv").write_text("\n".join(rows) + "\n", encoding="ascii")
    fx = sdk.parent / "shared/Microsoft.NETCore.App" / FX
    core = fx / "System.Private.CoreLib.dll"
    check(sha256(core.read_bytes()).hexdigest() == CORE_SHA, "unexpected CoreLib")
    return ["--load", core, "--load", fx / "System.Runtime.dll"]


def verify_trace(work, app, core):
    stack, roots, dispatch = [], [], []
    events = Counter()
    for line in (work / "managed.tsv").read_text(encoding="ascii").splitlines():
        row = line.split("\t")
        entry, source, caller, site, operand, dest, token, name, phase = row
        if not stack and token not in DIRECT:
            continue
        target = core.method(token)
        check(dest == core.sha and name == target.full_name and target.ordinary_il(), "wrong target image or body")
        if phase in ("return", "unwind"):
            check(stack and stack.pop() == row[:-1], "unbalanced original IL frame")
            if not stack:
                roots.append((entry, token, phase))
                code = "20000" if phase == "return" else "20001"
                dispatch.append(([entry, site, "28", operand, entry, caller], [name, site, code, token, entry, caller]))
            continue
        if not stack:
            check(source == app.sha and app.method(caller).full_name == entry and phase == "enter",
                  "unexpected root")
            opcode, (member, _, _) = app.site(caller, site, operand)
            check(opcode.startswith("28") and member == target.name and operand.startswith("0A"),
                  "wrong application call operand")
            parent, _, _ = app.row(10, int(operand[2:], 16))
            scope, typ, namespace = app.row(1, parent >> 3)
            check(parent & 7 == 1 and scope & 3 == 2 and app.string(app.row(35, scope >> 2)[6]) == "System.Runtime"
                  and app.string(namespace) + "." + app.string(typ) == target.owner, "incorrect TypeRef")
        else:
            check(entry == stack[-1][0] and source == core.sha and caller == stack[-1][6], "wrong parent")
            if phase == "throw":
                check(caller == token == THROW and site == "IL_000A" and operand == "00000000"
                      and target.code[10] == 0x7a, "wrong throw site")
            else:
                _, (member, sig, _) = core.site(caller, site, operand)
                check(member == target.name and sig == target.signature.hex() and
                      (operand == token or (operand == "0A000157" and token == TUPLE)), "wrong CoreLib call edge")
        if phase == "enter":
            stack.append(row[:-1])
        else:
            check((phase, token) in {("throw", THROW), ("service", EXCEPTION)}, "unexpected native service")
        events[phase, token] += 1

    expected = []
    for name, tokens in ROOTS.items():
        for _ in INPUTS:
            for index, token in enumerate(tokens):
                failed = name in ("Fault", "Recovery", "Boundary") and index == 0
                expected.append(("RangeOffsets::" + name, token, "unwind" if failed else "return"))
    check(not stack and roots == expected, "missing original call, exception unwind, or recovery")
    counts = {OFFSET: 110, FROM_END: 115, VALUE: 5, START: 50, END: 45, PAIR: 40, TUPLE: 25, THROW: 15}
    wanted = Counter({("enter", token): n for token, n in counts.items()})
    wanted["throw", THROW] = wanted["service", EXCEPTION] = 15
    check(events == wanted, "unexpected interval events")
    records = [line.split("\t") for line in (work / "dispatch.tsv").read_text(encoding="ascii").splitlines()]
    observed = [(previous, row) for previous, row in zip(records, records[1:])
                if row[2] in ("20000", "20001") and row[3] in DIRECT]
    check(observed == dispatch, "mismatched physical dispatch and original IL stream")
    print(f"Original IL roots={len(roots)} GetOffset={counts[OFFSET]} GetOffsetAndLength={counts[PAIR]} "
          f"tuples={counts[TUPLE]} throws={counts[THROW]}")


def verify_profiles(work, native, audit, loads, app):
    # Change the GetOffset parameter from Int32 to UInt32 in a private copy.
    # The unchanged Coordinates method must still work in the same context.
    blob, = [sig for i in range(1, app.counts[10] + 1)
             for _, name, sig in [app.row(10, i)] if app.string(name) == "GetOffset"]
    data = bytearray((work / "RangeOffsets.dll").read_bytes())
    offset = app.streams["#Blob"][0] + blob
    check(data[offset:offset + 5].hex() == "0420010808", "unexpected Index signature")
    data[offset + 4] = 9
    (work / "Wrong.dll").write_bytes(data)
    rows = (work / "cases.tsv").read_text(encoding="ascii").splitlines()
    (work / "bad.tsv").write_text(rows[0] + "\n" + rows[2] + "\n", encoding="ascii")
    # The existing standalone combinations suite supplies neither image.
    # Do not classify its old binding as original IL.
    standalone = run(work, audit, "RangeOffsets.dll", "bad.tsv", "bare.tsv", "bare-managed.tsv")
    check(standalone == ["PASS RangeOffsets::Indexed 5", "PASS RangeOffsets::Coordinates 5",
                         "NovaCLR priority methods=2 rows=10 exceptions=0"] and
          not (work / "bare-managed.tsv").read_bytes(), "wrong standalone route")
    for image, deps, partial in [("Wrong.dll", loads, False), ("RangeOffsets.dll", loads[:2], True),
                                 ("RangeOffsets.dll", loads[2:], True)]:
        result = subprocess.run([native, *deps, image, "bad.tsv"], cwd=work, capture_output=True,
                                text=True, timeout=180)
        reason = "incomplete view dependencies" if partial else "unbound external method"
        expected = []
        for index, token, site in ((0, "06000005", "0021"), (2, "06000007", "001F")):
            if index == 2 and not partial:
                continue
            _, method, *values = rows[index].split("\t")
            for x, value in zip(INPUTS, values):
                expected += [f"RangeOffsets::{method} input={x} expected={value} actual=-2147483648 status=5",
                             f"  invoke: 0x{token} IL_{site}: {reason} [RangeOffsets.dll!RangeOffsets.{method}]"]
        passed = [] if partial else ["PASS RangeOffsets::Coordinates 5"]
        check(result.returncode == 1 and result.stderr.splitlines() == expected and
              result.stdout.splitlines() == passed + ["NovaCLR priority methods=2 rows=10 exceptions=0"],
              "incorrect rejection, output sentinel, or recovery")
    print("Rejected wrong signature=5 incomplete dependencies=20 recovered=5 standalone rows=10")


def verify(work, native, audit, cases):
    loads = prepare(work, cases)
    args = [*loads, "RangeOffsets.dll", "cases.tsv"]
    rows = run(work, native, *args)
    counts = f"methods={len(ROOTS)} rows={len(ROOTS) * len(INPUTS)}"
    check(rows == [f"PASS RangeOffsets::{name} {len(INPUTS)}" for name in ROOTS] +
          [f"NovaCLR priority {counts} exceptions=0"], "ordinary host incomplete")
    check(run(work, audit, *args, "dispatch.tsv", "managed.tsv") == rows, "audit host divergence")
    print("RangeOffsets plain/audit", counts)
    dll = work / "RangeOffsets.dll"
    with closing(Image(dll, sha256(dll.read_bytes()).hexdigest())) as app, closing(Image(loads[1], CORE_SHA)) as core:
        verify_trace(work, app, core)
        verify_profiles(work, native, audit, loads, app)
        swapped = [*loads[2:], *loads[:2], "RangeOffsets.dll", "cases.tsv", "reverse.tsv", "reverse-managed.tsv"]
        check(run(work, audit, *swapped) == rows and
              (work / "reverse.tsv").read_bytes() == (work / "dispatch.tsv").read_bytes() and
              (work / "reverse-managed.tsv").read_bytes() == (work / "managed.tsv").read_bytes(),
              "changing load order changed the result or call trace")
        print("Reverse load order preserved both traces")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", required=True, type=Path)
    parser.add_argument("--audit", required=True, type=Path)
    parser.add_argument("--cases", type=Path, default=HERE)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="range-offsets-") as folder:
        verify(Path(folder), args.native.resolve(strict=True), args.audit.resolve(strict=True),
               args.cases.resolve(strict=True))
