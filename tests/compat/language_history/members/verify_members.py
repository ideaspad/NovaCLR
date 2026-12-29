"""TASK-050: C# 14 members on mutable structs, independent of the historical ladder."""

import argparse
import json
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from reference import CONFIGS, digest
from verify import MISSING, compare, host_checks


# The setter doubles negatives and increments non-negatives. A successful
# assignment also increments Writes. Overflow must leave both fields intact.
EXPECTED = {
    "NewOrDefault": 4 * 10 + 1,
    "SeedPositive": 10 * 10 + 2,
    "SeedNegative": -6 * 10 + 2,
    "PartialIndexer": (15 + 1) * 10 + 3,
    "RefWrite": (-4 - 4) * 10 + 4,
    "ValueCopy": (15 * 10 + 3) * 1000 + 102,
    "StaticFactory": -10 * 10 + 2,
    "ReadOnlyBorrow": 2 * 100 + 3 * 10 + 12,
    "ReadOnlyCopy": -6,
    "GenericExchange": (12 * 10 + 3) * 1000 - 58,
    "RefProperty": 12 * 10 + 10 + 10,
    "RefReceiver": -4 * 10 + 3,
    "ArrayElement": 11 * 10 + 3,
    "OverflowRecovery": 102 * 1000 - 57,
    "EventCopy": 13 * 100 + 6 * 10 - 1,
    "InitConstructor": 13,
    "InitCopy": 7 * 100 + 27,
    "InitObject": 12,
    "ConversionSources": 769 + 2 * -389 + 3 * -98294 + 4 * 196594 + 5 * 196621,
    "ConversionTargets": 26 + 116 + 15 + 16,
    "SignedConversions": (32791 + 200 - 65536) * 100 + 23,
    "UnsignedConversions": (65522 - 51) * 1000 + 242,
    "ConversionExchange": 116 * 100000 + 251 * 1000 + 75 * 10 - 20,
    "ConversionCopy": (-14 * 100 + 0) * 10 + 256,
    "ConversionOverflow": 65522 + 25,
    "GenericMeterBorrow": 100 + 20 + 7,
    "GenericIntBorrow": 900 + 13,
    "IndexedAssignment": 20000 + 2000 + 100 + 60 + 3,
    "ReadOnlyIndex": 19,
    "ExtensionAssignment": 3000 + 300 + 110 - 6,
    "RackReplacement": 3000 + 600 + 10 + 10,
    "RackRecovery": 200 + 10 + 2,
    "EmbeddedUpdate": 31 * 1000 + 143,
    "ForwardedView": 41,
}
SOURCES = ("Meter.cs", "Views.cs", "Entries.cs", "Signal.cs", "Reading.cs", "Conversions.cs", "Borrows.cs")
VERSION = "10.0.14"


def run(folder, *args, reject=None):
    task = subprocess.run(args, cwd=folder, capture_output=True, timeout=150)
    if reject is None:
        if task.returncode or task.stderr:
            raise RuntimeError(f"{args[0]}: {task.returncode} {task.stdout!r} {task.stderr!r}")
    else:
        (folder / f"{Path(args[-1]).stem}.rejection.log").write_bytes(task.stdout + task.stderr)
        output, = [folder / arg[5:] for arg in args if str(arg).startswith("-out:")]
        if (task.returncode != 1 or output.exists()
                or not re.search(rb"error " + reject.encode() + rb":", task.stdout)):
            raise ValueError(f"Expected {reject} and no DLL for {args[-1]}: {task.stdout!r}")
    return task.stdout


def build(folder):
    dotnet = Path(shutil.which("dotnet")).resolve()
    sdk = run(folder, dotnet, "--version").decode().strip()
    if not sdk.startswith("10.0."):
        raise ValueError(f"Expected .NET 10 SDK, found {sdk}")
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / VERSION / "ref/net10.0"
    rsp = folder / "refs.rsp"
    rsp.write_text("".join(f'-r:"{path}"\n' for path in sorted(refs.glob("*.dll"))), encoding="utf-8")
    csc = [dotnet, dotnet.parent / "sdk" / sdk / "Roslyn/bincore/csc.dll", "-noconfig",
           "-nostdlib", "-nologo", "-deterministic", "-warnaserror", "-utf8output",
           "-preferreduilang:en-US", "@" + str(rsp)]
    lib = [*csc, "-target:library"]
    for source in SOURCES:
        shutil.copy2(HERE / source, folder)
    run(folder, *lib, "-langversion:13", "-out:InvalidMeter.dll", "Meter.cs", reject="CS1073")
    run(folder, *lib, "-langversion:14", "-out:Meter.dll", "Meter.cs")
    run(folder, *lib, "-langversion:13", "-r:Meter.dll", "-out:InvalidViews.dll", "Views.cs", reject="CS1513")
    for config in CONFIGS:
        stage = folder / config
        stage.mkdir()
        flags = ["-optimize+"] if config == "Release" else ["-optimize-", "-debug:portable"]
        run(stage, *lib, "-langversion:14", *flags, "-out:Members.dll", *(folder / n for n in SOURCES))

    # C# enforces the assignment window. The VM consumes the resulting setter signature.
    (folder / "LateWrite.cs").write_text(
        "public class LateWrite { public void Change(ref Reading value) => value.Level = 1; }\n",
        encoding="utf-8")
    run(folder, *lib, "-langversion:14", "-r:Release/Members.dll", "-out:LateWrite.dll",
        "LateWrite.cs", reject="CS8852")

    # Use the same independent driver and strict public C11 host as the historical tests.
    driver = HERE.parents[1] / "csharp14/driver/Program.cs"
    shutil.copy2(driver, folder)
    (folder / "Usings.cs").write_text(
        "global using System;\nglobal using System.Collections.Generic;\n"
        "global using System.IO;\nglobal using System.Linq;\n", encoding="utf-8")
    run(folder, *csc, "-target:exe", "-langversion:14", "-nullable:enable", "-out:Reference.dll",
        "-r:Release/Members.dll", "Usings.cs", "Program.cs")
    return dotnet, sdk


def reference(out, dotnet):
    reports = {}
    framework = dict(name="Microsoft.NETCore.App", version=VERSION)
    for config in CONFIGS:
        stage = out / config
        shutil.copy2(out / "Reference.dll", stage)
        (stage / "Reference.runtimeconfig.json").write_text(
            json.dumps(dict(runtimeOptions=dict(tfm="net10.0", framework=framework))), encoding="utf-8")
        raw = run(stage, dotnet, "--fx-version", VERSION, "Reference.dll")
        (stage / "reference.json").write_bytes(raw)
        report = json.loads(raw)
        if (report["runtime"] != f".NET {VERSION}" or not report["assembly"].startswith("Members, ")
                or report["sha256"].lower() != digest(stage / "Members.dll") or report["results"] != EXPECTED):
            raise ValueError(f"Unexpected {config} reference: {report['results']}")
        reports[config] = report
    if len({r["mvid"] for r in reports.values()}) != len(CONFIGS):
        raise ValueError("Expected independent builds")
    return reports


def lowering(report):
    methods = {(m["type"], m["method"]): m for m in report["methods"]}
    entries = {name: methods["Language14", f"Int32 {name}()"] for name in EXPECTED}
    tokens = {name: m["token"] for name, m in entries.items()}
    if len(set(tokens.values())) != len(EXPECTED) or any(
            not m["il"] or m["token"] >> 24 != 6 for m in entries.values()):
        raise ValueError("Missing or duplicate MethodDef")

    def reference(caller, opcode, owner, target):
        refs = [r for r in caller["references"]
                if (r["opcode"], r["type"], r["target"]) == (opcode, owner, target)]
        if not refs or len({(r["definition"], r["token"]) for r in refs}) != 1:
            raise ValueError(f"Expected one target for {caller['method']} -> {target}")
        return refs[0]

    def call(caller, owner, target):
        ref = reference(caller, "call", owner, target)
        if ref["token"] != ref["definition"] or ref["definition"] != methods[owner, target]["token"]:
            raise ValueError(f"Wrong MethodDef for {target}")

    def field(owner, reader, writer, target):
        load = reference(methods[owner, reader], "ldfld", owner, target)
        store = reference(methods[owner, writer], "stfld", owner, target)
        if load["token"] >> 24 != 4 or load["token"] != store["token"]:
            raise ValueError(f"Wrong field for {owner}.{target}")
        return load["token"]

    fields = {owner: field(owner, "Int32 get_Level()", "Void set_Level(Int32)",
                           "Int32 <Level>k__BackingField") for owner in ("Meter", "Reading")}
    fields["Gauge"] = field("Gauge", "Int32 get_Value()", "Void set_Value(Int32)",
                            "Int32 <Value>k__BackingField")
    if len(set(fields.values())) != len(fields):
        raise ValueError("Different struct types must use different backing fields")
    fields["Signal"] = field("Signal", "Int32 Apply(Int32)", "Void add_Changed(Adjustment)",
                             "Adjustment listeners")
    if fields["Signal"] != field("Signal", "Int32 Apply(Int32)", "Void remove_Changed(Adjustment)",
                                 "Adjustment listeners"):
        raise ValueError("Mismatched event storage")
    call(methods["Meter", "Void .ctor(Int32)"], "Meter", "Void .ctor()")
    call(methods["Reading", "Void .ctor(Int32)"], "Reading", "Void set_Level(Int32)")
    for name in ("InitCopy", "InitObject"):
        call(entries[name], "Reading", "Void set_Level(Int32)")
    call(entries["PartialIndexer"], "Meter", "Void set_Item(Int32, Int32)")
    call(entries["ReadOnlyBorrow"], "MeterViews", "Int32& get_ReadCount(Meter ByRef)")
    call(entries["RefWrite"], "MeterViews", "Void set_Offset(Meter ByRef, Int32)")
    call(methods["MeterViews", "Void Shift(Meter ByRef, Int32)"], "Meter", "Void op_AdditionAssignment(Int32)")
    spec = reference(entries["GenericExchange"], "call", "MeterViews", "Meter Exchange[Meter](Meter ByRef, Meter)")
    if spec["token"] >> 24 != 43 or spec["definition"] != methods["MeterViews", "T Exchange[T](T ByRef, T)"]["token"]:
        raise ValueError("Missing closed generic extension call")
    for name in ("GenericMeterBorrow", "IndexedAssignment", "RackReplacement", "RackRecovery", "EmbeddedUpdate"):
        call(entries[name], "Meter", "Void op_AdditionAssignment(Int32)")
    call(entries["ExtensionAssignment"], "Meter", "Void op_AdditionAssignment(Int32)")
    call(entries["ExtensionAssignment"], "ArrayViews", "Void op_SubtractionAssignment(Meter ByRef, Int32)")
    call(entries["ExtensionAssignment"], "ArrayViews", "Meter op_Multiply(Meter, Int32)")
    reference(entries["IndexedAssignment"], "callvirt", "Cursor", "Meter& get_Item(Meter[], Int32)")
    reference(entries["RackRecovery"], "callvirt", "MeterRack", "Meter& get_Item(Int32)")
    reference(entries["EmbeddedUpdate"], "callvirt", "MeterBox", "Meter& get_Item(Int32)")
    if entries["RackRecovery"]["catches"] != ["System.IndexOutOfRangeException"]:
        raise ValueError("Missing indexer exception recovery")
    view = bytes.fromhex(methods["ArrayViews", "T& get_LastView[T](T[])"]["il"])
    if view[-8:-5] != b"\xfe\x1e\x8f" or view[-1:] != b"\x2a":
        raise ValueError("Expected readonly. ldelema before the generic getter return")
    # op_Implicit overloads can differ solely in their return type. Check
    # the actual call tokens before projecting any of them to the I4 stack.
    narrow = ("Byte", "SByte", "Int16", "UInt16", "Char")
    for source in narrow:
        call(entries["ConversionSources"], "Gauge", f"Gauge op_Implicit({source})")
    targets = {
        "ConversionTargets": ("Int32", "Int64", "Double", "Boolean", "UInt32"),
        "SignedConversions": ("Int16", "SByte"),
        "UnsignedConversions": ("UInt16", "Byte", "Char"),
    }
    operators = set()
    for name, results in targets.items():
        for result in results:
            method = f"{result} op_Implicit(Gauge)"
            call(entries[name], "Gauge", method)
            operators.add(methods["Gauge", method]["token"])
    if len(operators) != 10:
        raise ValueError("Merged conversion overload identities")
    call(methods["Gauge", "Void .ctor(Int32)"], "Gauge", "Void set_Value(Int32)")
    replace = methods["GaugeExtensions", "TResult Replace[T,TResult](T ByRef, T, TResult)"]["token"]
    specs = set()
    for name, results in (("ConversionExchange", ("Int64", "Byte", "Char")),
                          ("ConversionCopy", ("Boolean",)), ("ConversionOverflow", ("UInt16",))):
        for result in results:
            signature = f"{result} Replace[Gauge,{result}](Gauge ByRef, Gauge, {result})"
            ref = reference(entries[name], "call", "GaugeExtensions", signature)
            if ref["token"] >> 24 != 43 or ref["definition"] != replace:
                raise ValueError(f"Invalid generic extension reference in {name}")
            specs.add(ref["token"])
    if len(specs) != 5 or entries["ConversionOverflow"]["catches"] != ["System.OverflowException"]:
        raise ValueError("Missing specialization or checked conversion recovery")
    if entries["OverflowRecovery"]["catches"] != ["System.OverflowException"]:
        raise ValueError("Unexpected exception handler")
    accessors = {owner: (methods[owner, "Int32 get_Level()"]["token"],
                         methods[owner, "Void set_Level(Int32)"]["token"])
                 for owner in ("Meter", "Reading")}
    return tokens, fields, accessors


def check_modifier(stage, host, image, accessors):
    # Mutate copies only. This fixture has small MethodDef and HasSemantics indices.
    data = image.read_bytes()
    name = b"IsExternalInit\x00"
    if data.count(name) != 1:
        raise ValueError("Unrecognized modifier metadata")

    def setter_row(owner):
        getter, setter = accessors[owner]
        # Roslyn emits adjacent Getter and Setter rows with the same Property.
        get = re.escape(struct.pack("<HH", 2, getter & 0xffffff))
        set_ = re.escape(struct.pack("<HH", 1, setter & 0xffffff))
        matches = list(re.finditer(get + rb"(..)" + set_ + rb"\1", data, re.DOTALL))
        if len(matches) != 1 or not matches[0][1][0] & 1:
            raise ValueError(f"Unrecognized {owner} accessor metadata")
        return matches[0].start() + 6, matches[0][1]

    pos, _ = setter_row("Reading")
    _, other = setter_row("Meter")
    copies = {
        "Unknown": data.replace(name, b"IsExternalIxxt\x00"),
        "WrongRole": data[:pos] + b"\x04" + data[pos + 1:],
        "WrongOwner": data[:pos + 4] + other + data[pos + 6:],
    }
    for case, modified in copies.items():
        if len(modified) != len(data) or modified == data:
            raise ValueError(f"Invalid mutation {case}")
        copy = stage / (case + ".dll")
        copy.write_bytes(modified)
        invalid = ["InitConstructor", "InitCopy", "InitObject"]
        names = [*invalid, "SeedPositive"]
        raw = run(stage, host, copy, *names)
        (stage / (case + ".tsv")).write_bytes(raw)
        parsed = host_checks.rows(raw.decode())
        if list(parsed) != names or parsed["SeedPositive"] != ["invoke", "0", "102", ""]:
            raise ValueError(f"{case} did not preserve the adjacent method")
        for item in invalid:
            event, status, value, why = parsed[item]
            if (event, status, value) != ("invoke", "5", "") or "unsupported required modifier" not in why:
                raise ValueError(f"Expected a modifier rejection in {case}.{item}: {parsed[item]}")
    return list(copies)


def check_storage(stage, host, dotnet, image, report):
    # Roslyn normally emits conv.* itself. In a second, isolated copy of the
    # same suite, require the argument and return slots to narrow the values.
    methods = {(m["type"], m["method"]): m for m in report["methods"]}
    original = image.read_bytes()

    def rewrite(data, method, replacement):
        body = bytes.fromhex(method["il"])
        if len(body) != len(replacement) or data.count(body) != 1 or body == replacement:
            raise ValueError(f"Expected one unchanged-size edit in {method['method']}")
        return data.replace(body, replacement)

    data = original
    for result, conv in (("SByte", 0x67), ("Byte", 0xD2), ("Int16", 0x68),
                         ("UInt16", 0xD1), ("Char", 0xD1)):
        method = methods["Gauge", f"{result} op_Implicit(Gauge)"]
        body = bytes.fromhex(method["il"])
        if body[-2:] != bytes((conv, 0x2A)):
            raise ValueError(f"Expected conv and ret in {method['method']}")
        data = rewrite(data, method, body[:-2] + b"\x00\x2a")

    method = methods["Language14", "Int32 ConversionSources()"]
    body = bytearray.fromhex(method["il"])
    # Preserve the declared low bits and perturb the high bits of ldc.i4.
    # The SByte literal uses ldc.i4.s and is left intact.
    for source, literal in (("Byte", 255), ("Int16", -32768), ("UInt16", 65535), ("Char", 65535)):
        ref, = [r for r in method["references"] if r["target"] == f"Gauge op_Implicit({source})"]
        pos = ref["offset"] - 5
        if pos < 0 or body[pos:pos+5] != struct.pack("<Bi", 0x20, literal):
            raise ValueError(f"Expected ldc.i4 before {source} conversion")
        struct.pack_into("<i", body, pos + 1, 0x12340000 | (literal & 0xffff))
    data = rewrite(data, method, body)
    work = stage / "storage"
    work.mkdir()
    variant = work / image.name
    variant.write_bytes(data)
    for file in ("Reference.dll", "Reference.runtimeconfig.json"):
        shutil.copy2(stage / file, work)
    raw = run(work, dotnet, "--fx-version", VERSION, "Reference.dll")
    (work / "reference.json").write_bytes(raw)
    oracle = json.loads(raw)
    sha = digest(variant)
    if (oracle["runtime"] != report["runtime"] or oracle["sha256"].lower() != sha
            or oracle["results"] != EXPECTED):
        raise ValueError("Storage variant disagrees with Microsoft .NET")
    tokens, _, _ = lowering(oracle)
    names = ("ConversionSources", "SignedConversions", "UnsignedConversions",
             "ConversionExchange", "ConversionCopy", "ConversionOverflow")
    raw = run(work, host, variant, *names, MISSING)
    (work / "host.tsv").write_bytes(raw)
    matrix, counts, rejected, accepted = compare({n: EXPECTED[n] for n in names}, tokens, raw.decode())
    (work / "matrix.tsv").write_text(matrix, encoding="utf-8")
    if not accepted or not rejected or counts["passed"] != len(names) or digest(variant) != sha:
        raise ValueError("Unexpected narrow argument or return storage")

    # Wrong stack shape: redirect Gauge -> Int32 to Byte -> Gauge. Only
    # NovaCLR sees this malformed copy, and its neighboring method must work.
    caller = methods["Language14", "Int32 ConversionTargets()"]
    ref, = [r for r in caller["references"] if r["target"] == "Int32 op_Implicit(Gauge)"]
    body = bytearray.fromhex(caller["il"])
    struct.pack_into("<I", body, ref["offset"] + 1, methods["Gauge", "Gauge op_Implicit(Byte)"]["token"])
    invalid = work / "Mismatch.dll"
    invalid.write_bytes(rewrite(original, caller, body))
    raw = run(work, host, invalid, "ConversionTargets", "ConversionSources")
    (work / "mismatch.tsv").write_bytes(raw)
    rows = host_checks.rows(raw.decode())
    if (list(rows) != ["ConversionTargets", "ConversionSources"]
            or rows["ConversionTargets"][:3] != ["invoke", "3", ""]
            or "operand type mismatch" not in rows["ConversionTargets"][3]
            or rows["ConversionSources"] != ["invoke", "0", str(EXPECTED["ConversionSources"]), ""]):
        raise ValueError("Wrong target was accepted or adjacent conversion failed")
    return dict(image_sha256=sha, counts=counts, mismatch_refused=True, missing_refused=rejected)


def check_borrows(stage, host, image, report):
    # Each caller uses two compiler-generated methods with the same underlying
    # byref shape. Route just the writable call to the readonly declaration.
    methods = {(m["type"], m["method"]): m for m in report["methods"]}
    data = image.read_bytes()
    integer = ("3", "write through readonly address")
    meter = ("5", "unproven readonly struct receiver")
    extension = ("3", "readonly managed reference argument")
    cases = {
        "ExtensionAssignment": ("ArrayViews", "Meter& get_FirstSlot[Meter](Meter[])",
                                "Meter& get_LastView[Meter](Meter[])", extension),
        "GenericMeterBorrow": ("ArrayViews", "Meter& get_FirstSlot[Meter](Meter[])",
                               "Meter& get_LastView[Meter](Meter[])", meter),
        "GenericIntBorrow": ("ArrayViews", "Int32& get_FirstSlot[Int32](Int32[])",
                             "Int32& get_LastView[Int32](Int32[])", integer),
        "IndexedAssignment": ("Cursor", "Meter& get_Item(Meter[], Int32)",
                              "Meter& Observe(Meter[], Int32)", meter),
        "ReadOnlyIndex": ("Cursor", "Int32& Edit(Int32[], Int32)",
                          "Int32& get_Item(Int32[], Int32)", integer),
    }

    def edit(method, replacement):
        nonlocal data
        body = bytes.fromhex(method["il"])
        if data.count(body) != 1 or len(body) != len(replacement) or body == replacement:
            raise ValueError(f"Expected a unique, fixed-size mutation of {method['method']}")
        data = data.replace(body, replacement)

    rejected = {}
    sites = {}
    for name, (owner, writable, readonly, reason) in cases.items():
        caller = methods["Language14", f"Int32 {name}()"]
        generic = owner == "ArrayViews"
        opcode = "call" if generic else "callvirt"
        pair = []
        for target, getter in ((writable, "FirstSlot"), (readonly, "LastView")):
            definition = methods[owner, f"T& get_{getter}[T](T[])" if generic else target]
            refs = [r for r in caller["references"]
                    if (r["opcode"], r["type"], r["target"]) == (opcode, owner, target)]
            if (not refs or len({r["token"] for r in refs}) != 1
                    or any(r["definition"] != definition["token"] for r in refs)
                    or refs[0]["token"] >> 24 != (43 if generic else 6)):
                raise ValueError(f"Unexpected target in {name}: {target}")
            pair.append(refs[0])
        body = bytearray.fromhex(caller["il"])
        source, destination = pair
        pos = source["offset"]
        if body[pos:pos+5] != struct.pack("<BI", 0x28 if generic else 0x6f, source["token"]):
            raise ValueError(f"Unexpected call in {name}")
        struct.pack_into("<I", body, pos + 1, destination["token"])
        edit(caller, body)
        # Reject at the first write through the redirected borrow.
        if reason == integer:
            offset = body.index(b"\x58\x54", pos + 5) + 1  # add, stind.i4
        else:
            operation = ("Void op_SubtractionAssignment(Meter ByRef, Int32)" if reason == extension
                         else "Void op_AdditionAssignment(Int32)")
            offset = next(r["offset"] for r in caller["references"]
                          if r["offset"] > pos and r["target"] == operation)
        sites[name] = f"0x{caller['token']:08X} IL_{offset:04X}"
        rejected[name] = reason

    # A legitimate readonly signature still cannot return an address of
    # its own Int32 argument slot. Keep ret at the original method end.
    helper = methods["Language14", "Int32& ViewAt(Int32, Int32[])"]
    size = len(bytes.fromhex(helper["il"]))
    edit(helper, b"\x0f\x00" + bytes(size - 3) + b"\x2a")
    sites["ForwardedView"] = f"0x{helper['token']:08X} IL_{size - 1:04X}"
    rejected["ForwardedView"] = ("3", "escaping frame or readonly address")
    for name in ("PersistentRack", "CollectedRack"):
        rejected[name] = ("5", "instance value field requires invocation heap")
    for name in ("ReferenceRack", "ReferenceBox"):
        rejected[name] = ("5", "instance value field requires tracing")

    copy = stage / "BorrowGuards.dll"
    copy.write_bytes(data)
    control = "EmbeddedUpdate"
    raw = run(stage, host, copy, *rejected, control)
    (stage / "borrow_guards.tsv").write_bytes(raw)
    rows = host_checks.rows(raw.decode())
    if list(rows) != [*rejected, control] or rows[control] != ["invoke", "0", str(EXPECTED[control]), ""]:
        raise ValueError("Lost the adjacent writable borrow")
    for name, (status, reason) in rejected.items():
        event, actual, value, diagnostic = rows[name]
        if ((event, actual, value) != ("invoke", status, "") or reason not in diagnostic
                or (name in sites and sites[name] not in diagnostic)):
            raise ValueError(f"Unexpected borrow guard {name}: {rows[name]}")
    return list(rejected)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("host", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--new-run", action="store_true")
    args = parser.parse_args()
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=args.new_run)
    if args.new_run:
        out = Path(tempfile.mkdtemp(prefix="members-", dir=out))
    print("TASK-050 members output", out, flush=True)
    sha = digest(args.host)
    host = Path(shutil.copy2(args.host, out))
    if digest(host) != sha:
        raise ValueError("Host changed while being copied")
    dotnet, sdk = build(out)
    summary = dict(executor="NovaCLR public C ABI v1", backend="interpreter", host_sha256=sha,
                   git_head=host_checks.revision(), sdk=sdk, language="14", reference="Microsoft .NET",
                   driver_sha256=digest(out / "Program.cs"), sources={n: digest(out / n) for n in SOURCES},
                   assemblies=[], accepted=True)
    for config, oracle in reference(out, dotnet).items():
        stage = out / config
        image = stage / "Members.dll"
        tokens, fields, accessors = lowering(oracle)
        raw = run(stage, host, image, *EXPECTED, MISSING)
        (stage / "host.tsv").write_bytes(raw)
        matrix, counts, rejected, accepted = compare(EXPECTED, tokens, raw.decode())
        (stage / "matrix.tsv").write_text(matrix, encoding="utf-8")
        negatives = check_modifier(stage, host, image, accessors)
        storage = check_storage(stage, host, dotnet, image, oracle)
        borrows = check_borrows(stage, host, image, oracle)
        if digest(host) != sha or digest(image) != oracle["sha256"].lower():
            raise ValueError("Host or DLL changed during comparison")
        accepted = accepted and rejected and counts["passed"] == len(EXPECTED)
        summary["assemblies"].append(dict(config=config, runtime=oracle["runtime"], mvid=oracle["mvid"],
                                         image_sha256=digest(image), fields=fields, counts=counts, storage=storage,
                                         reference_sha256=digest(stage / "reference.json"),
                                         host_output_sha256=digest(stage / "host.tsv"),
                                         missing_refused=rejected, rejected_modifiers=negatives,
                                         rejected_borrows=borrows, accepted=accepted))
        summary["accepted"] &= accepted
        print(config, dict(counts), "missing refused", rejected, "modifier rejections", negatives)
    (out / "summary.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    return 0 if summary["accepted"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
