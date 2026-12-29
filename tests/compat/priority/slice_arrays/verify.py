"""TASK-031. Compare C# 14 array slicing and RuntimeHelpers.GetSubArray to .NET 10.0.14.

Run with --native priority_plain.exe --audit bcl_audit_host.exe. Any divergence,
missing original IL frame, unexpected native substitution, or broken refusal/recovery
profile exits nonzero.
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


# MethodDefs of the pinned .NET 10.0.14 CoreLib. Caller operands are read from PE metadata.
SUBARRAY = "06008127"
GET_OFFSET_AND_LENGTH = "06001CBA"
RANGE_START, RANGE_END = "06001CB0", "06001CB1"
INDEX_OFFSET, INDEX_FROM_END = "060015B0", "060015AF"
VALUE_TUPLE_CTOR = "06002A7F"
TYPE_FROM_HANDLE = "06000A81"
OBJECT_GET_TYPE = "060006EB"
GET_METHOD_TABLE = "0600811B"
GET_RUNTIME_TYPE = "060006FC"
EXPOSED_CLASS = "06008166"
UNSAFE_AS_POINTER = "0600835F"
GC_KEEP_ALIVE = "060005E0"
TYPE_EQUALITY = "06000B35"
ARRAY_EMPTY = "060002BC"
EMPTY_ARRAY_CCTOR = "060002F9"
ARRAY_DATA_REF = "06007BA9"
UNSAFE_ADD = "06008363"
BUFFER_MEMMOVE = "0600036B"
CONTAINS_REFS = "06008134"
UNSAFE_AS = "06008362"
SPAN_MEMMOVE = "06001EAB"
THROW_NULL = "06002473"
GET_ARG_NAME = "060024BD"
NULL_CTOR = "06000C95"
THROW_RANGE = "06001CBB"
RANGE_CTOR = "06000C9F"

SERVICES = {
    GET_METHOD_TABLE,
    UNSAFE_AS_POINTER,
    ARRAY_DATA_REF,
    UNSAFE_ADD,
    CONTAINS_REFS,
    UNSAFE_AS,
    NULL_CTOR,
    RANGE_CTOR,
}

# Exact expected outcomes ("return" or "unwind") per SliceArrays entry method, per input.
ROOTS = {
    "Copy": ("return",),
    "Backwards": ("return", "return"),
    "Whole": ("return",),
    "Empty": ("return", "return"),
    "EmptyInput": ("return", "return", "return"),
    "Roots": ("return", "return", "return", "return"),
    "Invalid": ("unwind", "return"),
    "PastEnd": ("unwind",),
    "OverflowEnd": ("unwind", "return"),
    "NullFirst": ("unwind",),
    "Char": ("return", "return"),
    "Byte": ("return",),
    "SignedByte": ("return",),
    "Short": ("return",),
    "UnsignedShort": ("return",),
    "Unsigned": ("return",),
    "Long": ("return",),
    "UnsignedLong": ("return",),
    "Double": ("return",),
    "Closed": ("return", "return", "return", "return"),
    "ClosedOwner": ("return", "return"),
    "IndexOnly": (),
}

EXPECTED_CALLERS = {
    "SliceArrays::Closed": "SliceArrays::Sub",
    "SliceArrays::ClosedOwner": "SliceArrays+Box`1::Slice",
}


def prepare(work, cases):
    sdk, = [Path(line[len(SDK) + 2:-1]) for line in run(work, "dotnet", "--list-sdks")
            if line.startswith(f"{SDK} [")]
    refs = sdk.parent / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    libs = ("System.Runtime", "System.Console", "System.Reflection")
    run(work, "dotnet", sdk / SDK / "Roslyn/bincore/csc.dll", "-nologo", "-noconfig", "-nostdlib+",
        "-langversion:14", "-optimize+", "-deterministic+", "-debug-", "-warnaserror+", "-target:exe",
        "-out:SliceArrays.dll", *(f"-r:{refs / (name + '.dll')}" for name in libs), cases / "SliceArrays.cs")
    options = {"tfm": "net10.0", "framework": {"name": "Microsoft.NETCore.App", "version": FX}}
    (work / "SliceArrays.runtimeconfig.json").write_text(json.dumps({"runtimeOptions": options}), encoding="utf8")
    rows = run(work, "dotnet", "--fx-version", FX, "SliceArrays.dll")
    check(len(rows) == len(ROOTS), "missing .NET method")
    for name, line in zip(ROOTS, rows):
        owner, method, *answers = line.split("\t")
        check((owner, method, len(answers)) == ("SliceArrays", name, len(INPUTS)), "wrong reference shape")
        values = list(map(int, answers))
        if name == "Empty":
            check(values == [3] * len(INPUTS), "unexpected Empty reference")
        elif name == "EmptyInput":
            check(values == [13] * len(INPUTS), "unexpected EmptyInput reference")
        elif name == "Invalid":
            check(values == [x ^ 41 for x in INPUTS], "missing Invalid ParamName reference")
        elif name == "PastEnd":
            check(values == [x ^ 47 for x in INPUTS], "missing PastEnd ParamName reference")
        elif name == "OverflowEnd":
            check(values == [x ^ 59 for x in INPUTS], "missing OverflowEnd ParamName reference")
        elif name == "NullFirst":
            check(values == [x ^ 53 for x in INPUTS], "missing NullFirst ParamName reference")
    (work / "cases.tsv").write_text("\n".join(rows) + "\n", encoding="ascii")
    fx = sdk.parent / "shared/Microsoft.NETCore.App" / FX
    core = fx / "System.Private.CoreLib.dll"
    check(sha256(core.read_bytes()).hexdigest() == CORE_SHA, "unexpected CoreLib")
    return ["--load", core, "--load", fx / "System.Runtime.dll"]


def check_core_edge(core, caller, site, operand, token, target, phase):
    if phase == "throw":
        expected = {
            THROW_RANGE: ("IL_000A", 0x7A),
            THROW_NULL: ("IL_000B", 0x7A),
        }
        check(caller == token and token in expected and operand == "00000000", "unexpected throw edge")
        offset, op = expected[token]
        check(site == offset and target.code[int(offset[3:], 16)] == op, "wrong throw site")
        return
    if caller == ARRAY_EMPTY and token == EMPTY_ARRAY_CCTOR:
        check(phase == "enter" and site == "IL_0000" and operand == "0A00006D", "wrong EmptyArray .cctor edge")
        check(core.method(caller).code[0] == 0x7E, "expected ldsfld in Array.Empty")
        return
    opcode, (member, sig, _) = core.site(caller, site, operand)
    check(member == target.name and sig == target.signature.hex(), f"mismatched CoreLib call edge {caller}->{token}")
    if operand.startswith("06"):
        check(operand == token, "wrong MethodDef edge")
    elif operand.startswith("2B"):
        method_idx, _ = core.row(43, int(operand[2:], 16))
        check((method_idx & 1) == 0 and f"06{method_idx >> 1:06X}" == token, "wrong MethodSpec edge")
    else:
        check(operand == "0A000157" and token == VALUE_TUPLE_CTOR, "unexpected MemberRef edge in CoreLib")
    if caller == SUBARRAY and token == OBJECT_GET_TYPE:
        check(opcode.startswith("6f"), "expected callvirt Object.GetType")


def verify_trace(work, app, core):
    stack, roots, dispatch = [], [], []
    events = Counter()
    for line in (work / "managed.tsv").read_text(encoding="ascii").splitlines():
        row = line.split("\t")
        entry, source, caller, site, operand, dest, token, name, phase = row
        if not stack and token != SUBARRAY:
            continue
        target = core.method(token)
        check(dest == core.sha and name == target.full_name, "wrong target image or name")
        if phase in ("return", "unwind"):
            check(stack and stack.pop() == row[:-1], "unbalanced original IL frame")
            if not stack:
                roots.append((entry, token, phase))
                code = "20000" if phase == "return" else "20001"
                dispatch.append(([app.method(caller).full_name, site, "28", operand, entry, caller],
                                 [name, site, code, token, entry, caller]))
            continue
        if not stack:
            expected_caller = EXPECTED_CALLERS.get(entry, entry)
            check(source == app.sha and app.method(caller).full_name == expected_caller and phase == "enter",
                  f"unexpected root caller {entry}/{caller}")
            opcode, (member, _, _) = app.site(caller, site, operand)
            check(opcode.startswith("28") and member == "GetSubArray" and operand.startswith("2B"),
                  "wrong application GetSubArray call operand")
            method_ref, _ = app.row(43, int(operand[2:], 16))
            check((method_ref & 1) == 1, "expected MemberRef inside GetSubArray MethodSpec")
            parent, _, _ = app.row(10, method_ref >> 1)
            scope, typ, namespace = app.row(1, parent >> 3)
            check(parent & 7 == 1 and scope & 3 == 2 and
                  app.string(app.row(35, scope >> 2)[6]) == "System.Runtime" and
                  app.string(namespace) + "." + app.string(typ) == target.owner,
                  "incorrect GetSubArray TypeRef")
            check(target.ordinary_il(), "GetSubArray must be ordinary IL")
        else:
            check(entry == stack[-1][0] and source == core.sha and caller == stack[-1][6], "wrong parent frame")
            check_core_edge(core, caller, site, operand, token, target, phase)
        if phase == "enter":
            check(target.ordinary_il() or token == GC_KEEP_ALIVE, f"unexpected non-IL enter {token}")
            stack.append(row[:-1])
        else:
            check((phase == "service" and token in SERVICES) or
                  (phase == "throw" and token in (THROW_RANGE, THROW_NULL)),
                  f"unexpected phase/service {phase} {token}")
        events[phase, token] += 1

    expected = []
    for name, outcomes in ROOTS.items():
        for _ in INPUTS:
            for outcome in outcomes:
                expected.append(("SliceArrays::" + name, SUBARRAY, outcome))
    check(not stack and roots == expected, "missing original GetSubArray call, unwind, or recovery")

    enter_counts = {
        SUBARRAY: 175,
        GET_OFFSET_AND_LENGTH: 170,
        RANGE_START: 170,
        RANGE_END: 170,
        INDEX_OFFSET: 340,
        INDEX_FROM_END: 340,
        VALUE_TUPLE_CTOR: 155,
        TYPE_FROM_HANDLE: 155,
        OBJECT_GET_TYPE: 155,
        GET_RUNTIME_TYPE: 155,
        EXPOSED_CLASS: 155,
        GC_KEEP_ALIVE: 155,
        TYPE_EQUALITY: 155,
        ARRAY_EMPTY: 40,
        EMPTY_ARRAY_CCTOR: 4,
        BUFFER_MEMMOVE: 115,
        SPAN_MEMMOVE: 115,
        THROW_RANGE: 15,
        THROW_NULL: 5,
        GET_ARG_NAME: 5,
    }
    wanted = Counter({("enter", token): n for token, n in enter_counts.items()})
    wanted["service", GET_METHOD_TABLE] = 155
    wanted["service", UNSAFE_AS_POINTER] = 155
    wanted["service", ARRAY_DATA_REF] = 230
    wanted["service", UNSAFE_ADD] = 115
    wanted["service", CONTAINS_REFS] = 115
    wanted["service", UNSAFE_AS] = 230
    wanted["service", RANGE_CTOR] = 15
    wanted["service", NULL_CTOR] = 5
    wanted["throw", THROW_RANGE] = 15
    wanted["throw", THROW_NULL] = 5
    check(events == wanted, f"unexpected subarray events: diff={events - wanted} missing={wanted - events}")

    records = [line.split("\t") for line in (work / "dispatch.tsv").read_text(encoding="ascii").splitlines()]
    observed = [(previous, row) for previous, row in zip(records, records[1:])
                if row[2] in ("20000", "20001") and row[3] == SUBARRAY]
    check(observed == dispatch, "mismatched physical dispatch and original IL stream")
    # Ensure zero legacy RuntimeHelpers.GetSubArray (Op::SubArray = 4 under RuntimeHelper) substitutions.
    for row in records:
        check(not (row[2] == "1005E" and row[3] == "00000004"), f"unexpected legacy native GetSubArray: {row}")
    print(f"Original IL roots={len(roots)} returns={enter_counts[TYPE_EQUALITY]} "
          f"empty={enter_counts[ARRAY_EMPTY]} cctor={enter_counts[EMPTY_ARRAY_CCTOR]} "
          f"memmove={enter_counts[BUFFER_MEMMOVE]} range_throws={enter_counts[THROW_RANGE]} "
          f"null_throws={enter_counts[THROW_NULL]}")


def find_call_site(app, method_name, target_member):
    for rid in range(1, app.counts[6] + 1):
        tok = f"06{rid:06X}"
        m = app.method(tok)
        if m.full_name != method_name:
            continue
        code = m.code
        for i in range(len(code) - 4):
            if code[i] != 0x28:
                continue
            op = int.from_bytes(code[i + 1:i + 5], "little")
            if (op >> 24) == 43:
                member_ref, _ = app.row(43, op & 0xFFFFFF)
                if (member_ref & 1) and app.string(app.row(10, member_ref >> 1)[1]) == target_member:
                    return tok, f"{i:04X}", f"{op:08X}"
    raise AssertionError(f"call site {target_member} not found in {method_name}")


def verify_profiles(work, native, audit, loads, app):
    rows = (work / "cases.tsv").read_text(encoding="ascii").splitlines()
    by_name = {line.split("\t")[1]: line for line in rows}
    copy_tok, copy_il, _ = find_call_site(app, "SliceArrays::Copy", "GetSubArray")
    short_tok, short_il, short_spec = find_call_site(app, "SliceArrays::Short", "GetSubArray")

    # 1. Tamper the GetSubArray MemberRef signature (change return/param element).
    #    Copy must be rejected with status=5; IndexOnly in the same DLL/context must still recover.
    blob, = [sig for i in range(1, app.counts[10] + 1)
             for _, name, sig in [app.row(10, i)] if app.string(name) == "GetSubArray"]
    raw = (work / "SliceArrays.dll").read_bytes()
    data = bytearray(raw)
    offset = app.streams["#Blob"][0] + blob
    sig_len = data[offset]
    check(sig_len >= 10 and data[offset + 1:offset + 7].hex() == "1001021d1e00", "unexpected GetSubArray signature")
    data[offset + 4] = 0x10  # valid CLI sig: return ref !!0 instead of !!0[]
    (work / "WrongSig.dll").write_bytes(data)
    (work / "sig_check.tsv").write_text(by_name["Copy"] + "\n" + by_name["IndexOnly"] + "\n", encoding="ascii")
    res = subprocess.run([native, *loads, "WrongSig.dll", "sig_check.tsv"], cwd=work,
                         capture_output=True, text=True, timeout=180)
    _, _, *copy_vals = by_name["Copy"].split("\t")
    expected_err = []
    for x, val in zip(INPUTS, copy_vals):
        expected_err += [f"SliceArrays::Copy input={x} expected={val} actual=-2147483648 status=5",
                         f"  invoke: 0x{copy_tok} IL_{copy_il}: unsupported external MethodSpec [SliceArrays.dll!SliceArrays.Copy]"]
    check(res.returncode == 1 and res.stderr.splitlines() == expected_err and
          res.stdout.splitlines() == ["PASS SliceArrays::IndexOnly 5",
                                      "NovaCLR priority methods=2 rows=10 exceptions=0"],
          f"wrong signature rejection/recovery failed:\nstdout={res.stdout}\nstderr={res.stderr}")

    # 2. Tamper only Short's MethodSpec blob (I2=0x06 -> R4=0x0C, unsupported in subarray).
    #    Short must be rejected with status=5; Copy (GetSubArray<int>) in the same DLL/context must recover.
    spec_data = bytearray(raw)
    _, spec_blob = app.row(43, int(short_spec[2:], 16))
    spec_off = app.streams["#Blob"][0] + spec_blob
    check(spec_data[spec_off:spec_off + 4].hex() == "030a0106", "unexpected Short MethodSpec blob")
    spec_data[spec_off + 3] = 0x0C  # I2 -> R4 (unsupported)
    (work / "WrongSpec.dll").write_bytes(spec_data)
    (work / "spec_check.tsv").write_text(by_name["Short"] + "\n" + by_name["Copy"] + "\n", encoding="ascii")
    res = subprocess.run([audit, *loads, "WrongSpec.dll", "spec_check.tsv", "spec-d.tsv", "spec-m.tsv"],
                         cwd=work, capture_output=True, text=True, timeout=180)
    _, _, *short_vals = by_name["Short"].split("\t")
    expected_spec_err = []
    for x, val in zip(INPUTS, short_vals):
        expected_spec_err += [
            f"SliceArrays::Short input={x} expected={val} actual=-2147483648 status=5",
            f"  invoke: 0x{short_tok} IL_{short_il}: unsupported MethodSpec substitution [SliceArrays.dll!SliceArrays.Short]",
        ]
    check(res.returncode == 1 and res.stderr.splitlines() == expected_spec_err and
          res.stdout.splitlines() == ["PASS SliceArrays::Copy 5",
                                      "NovaCLR priority methods=2 rows=10 exceptions=0"] and
          SUBARRAY in (work / "spec-m.tsv").read_text(encoding="ascii"),
          f"wrong MethodSpec rejection/recovery failed:\nstdout={res.stdout}\nstderr={res.stderr}")

    # 3. Partial framework dependencies (CoreLib only, or System.Runtime only):
    #    Neither Copy nor Short may silently fall back to legacy native GetSubArray.
    (work / "partial.tsv").write_text(by_name["Copy"] + "\n" + by_name["Short"] + "\n", encoding="ascii")
    for label, deps in (("core_only", loads[:2]), ("runtime_only", loads[2:])):
        res = subprocess.run([native, *deps, "SliceArrays.dll", "partial.tsv"], cwd=work,
                             capture_output=True, text=True, timeout=180)
        expected_partial = []
        for method, tok, il, vals in (("Copy", copy_tok, copy_il, copy_vals),
                                      ("Short", short_tok, short_il, short_vals)):
            for x, val in zip(INPUTS, vals):
                expected_partial += [
                    f"SliceArrays::{method} input={x} expected={val} actual=-2147483648 status=5",
                    f"  invoke: 0x{tok} IL_{il}: incomplete view dependencies [SliceArrays.dll!SliceArrays.{method}]",
                ]
        check(res.returncode == 1 and res.stderr.splitlines() == expected_partial and
              res.stdout.splitlines() == ["NovaCLR priority methods=2 rows=10 exceptions=0"],
              f"partial dependency ({label}) failed:\nstdout={res.stdout}\nstderr={res.stderr}")

    # 4. Standalone profile (neither CoreLib nor System.Runtime loaded):
    #    Copy and IndexOnly keep existing standalone behavior with EMPTY managed.tsv; Short rejects.
    (work / "standalone.tsv").write_text(by_name["Copy"] + "\n" + by_name["IndexOnly"] + "\n", encoding="ascii")
    bare = run(work, audit, "SliceArrays.dll", "standalone.tsv", "bare-d.tsv", "bare-m.tsv")
    check(bare == ["PASS SliceArrays::Copy 5", "PASS SliceArrays::IndexOnly 5",
                   "NovaCLR priority methods=2 rows=10 exceptions=0"] and
          not (work / "bare-m.tsv").read_bytes(),
          "standalone profile reported unexpected managed events or divergence")
    bare_short = subprocess.run([native, "SliceArrays.dll", "spec_check.tsv"], cwd=work,
                                capture_output=True, text=True, timeout=180)
    check(bare_short.returncode == 1 and
          bare_short.stdout.splitlines() == ["PASS SliceArrays::Copy 5",
                                             "NovaCLR priority methods=2 rows=10 exceptions=0"] and
          "status=5" in bare_short.stderr,
          "standalone Short rejection failed")
    print("Rejected wrong_sig=5 wrong_spec=5 partial_deps=20 recovered=10 standalone_rows=10")


def verify(work, native, audit, cases):
    loads = prepare(work, cases)
    args = [*loads, "SliceArrays.dll", "cases.tsv"]
    rows = run(work, native, *args)
    counts = f"methods={len(ROOTS)} rows={len(ROOTS) * len(INPUTS)}"
    check(rows == [f"PASS SliceArrays::{name} {len(INPUTS)}" for name in ROOTS] +
          [f"NovaCLR priority {counts} exceptions=0"], "ordinary host incomplete")
    check(run(work, audit, *args, "dispatch.tsv", "managed.tsv") == rows, "audit host divergence")
    print("SliceArrays plain/audit", counts)
    dll = work / "SliceArrays.dll"
    with closing(Image(dll, sha256(dll.read_bytes()).hexdigest())) as app, closing(Image(loads[1], CORE_SHA)) as core:
        verify_trace(work, app, core)
        verify_profiles(work, native, audit, loads, app)
        swapped = [*loads[2:], *loads[:2], "SliceArrays.dll", "cases.tsv", "reverse.tsv", "reverse-managed.tsv"]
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
    with tempfile.TemporaryDirectory(prefix="slice-arrays-") as folder:
        verify(Path(folder), args.native.resolve(strict=True), args.audit.resolve(strict=True),
               args.cases.resolve(strict=True))
