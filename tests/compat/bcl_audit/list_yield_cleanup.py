"""Run C# iterator fault/finally bodies through the original List and LINQ callers."""
import argparse
from collections import Counter
from pathlib import Path
import re
import struct
import subprocess

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import parse_events
from joint_pe import Image
from list_add import COLLECTIONS
from list_range_images import capture, project
from list_range_linked import APPEND, INSERT, LIST, SLOTS, TARGETS, native
from list_split_ranges import FACES
from migration import require

SOURCE = r"""
using System;
using System.Collections;
using System.Collections.Generic;

namespace Shared;
public sealed class Items : IEnumerable<int> {
    readonly int seed;
    readonly int mode;
    int history;
    public Items(int x, int m) { seed = x; mode = m; }
    public int History() => history;
    IEnumerator IEnumerable.GetEnumerator() => GetEnumerator();
    public IEnumerator<int> GetEnumerator() {
        try {
            history = 1;
            if (mode == 1) yield break;
            if (mode == 2) throw new ArgumentException();
            INNER
            history = history * 10 + 6;
        } finally {
            GC.Collect();
            history = history * 10 + 7;
            FINAL
        }
    }
}
"""
INNER = r"""history = history * 10 + 2;
            GC.Collect();
            yield return mode >= 6 ? int.MaxValue : seed;
            history = history * 10 + 3;
            if (mode == 3 || mode == 5) throw new ArgumentException();
            yield return mode >= 6 ? 1 : seed + 37;
            GC.Collect();
            history = history * 10 + 4;
            yield return seed + 73;"""
FAIL = "if (mode == 4 || mode == 5 || mode == 7) throw new InvalidOperationException();"
SINGLE = SOURCE.replace("INNER", INNER).replace("FINAL", FAIL)
NESTED = SOURCE.replace("INNER", """try {
                """ + INNER.replace("\n", "\n    ") + """
            } finally {
                GC.Collect();
                history = history * 10 + 5;
                """ + FAIL + """
            }""").replace("FINAL", "")

CALLER = r"""
extern alias L;
extern alias R;
using System;
using System.Collections;
using System.Collections.Generic;
using System.Linq;
using System.Reflection;
using Single = L::Shared.Items;
using Nested = R::Shared.Items;

public static class Entry {
    CASES
    public static int BadMove(int x) {
        new List<int>().AddRange(new Single(x, 3));
        return -1;
    }
    public static int BadCleanup(int x) {
        new List<int>().InsertRange(0, new Nested(x, 5));
        return -1;
    }
    public static void Main() {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var run in new Converter<int,int>[] { METHODS }) {
            Console.WriteLine($"Entry\t{run.Method.Name}\t{run.Method.MetadataToken:X8}\t" +
                string.Join("\t", Array.ConvertAll(inputs, x => {
                    try { return run(x); }
                    catch (ArgumentException) when (run == BadMove) { return 0; }
                    catch (InvalidOperationException) when (run == BadCleanup) { return 0; }
                    catch (ArgumentException) when (run == BadCleanup) { throw new Exception("cleanup skipped"); }
                })));
        }
        foreach (var source in new IEnumerable<int>[] { new Single(1, 0), new Nested(1, 0) }) {
            var a = source.GetType();
            var b = source.GetEnumerator().GetType();
            if (a == b || !a.IsSealed || !b.IsSealed || b.DeclaringType != a) throw new Exception();
            foreach (var contract in new[] {typeof(IEnumerable<int>), typeof(IEnumerator<int>),
                                           typeof(IEnumerator), typeof(IDisposable)}) {
                var owner = contract == typeof(IEnumerable<int>) ? a : b;
                var map = owner.GetInterfaceMap(contract);
                for (int i = 0; i < map.TargetMethods.Length; i++) {
                    var method = map.TargetMethods[i];
                    var declaration = map.InterfaceMethods[i];
                    if (contract == typeof(IEnumerator) && declaration.Name != "MoveNext") continue;
                    var body = method.GetMethodBody();
                    Console.Error.WriteLine($"slot\t{a.Assembly.GetName().Name}\t{owner.FullName}\t" +
                        $"{declaration.Name}\t{declaration.MetadataToken:X8}\t{method.Name}\t{method.MetadataToken:X8}\t" +
                        $"{(int)method.Attributes:X4}\t{Convert.ToHexString(body.GetILAsByteArray())}");
                }
            }
            var flags = BindingFlags.NonPublic | BindingFlags.Public | BindingFlags.DeclaredOnly | BindingFlags.Instance;
            foreach (var method in b.GetMethods(flags)) {
                var body = method.GetMethodBody();
                Console.Error.WriteLine($"body\t{a.Assembly.GetName().Name}\t{method.MetadataToken:X8}\t" +
                    $"{method.Name}\t{Convert.ToHexString(body.GetILAsByteArray())}");
                foreach (var clause in body.ExceptionHandlingClauses) {
                    Console.Error.WriteLine($"clause\t{a.Assembly.GetName().Name}\t{method.MetadataToken:X8}\t" +
                        $"{clause.Flags}\t{clause.TryOffset}\t{clause.TryLength}\t{clause.HandlerOffset}\t" +
                        $"{clause.HandlerLength}");
                }
            }
        }
    }
}
"""
MODES = ("Complete", "Empty", "Start", "Move", "Close", "Replace", "Early", "EarlyClose")
CASES = {source + call + label: (source, call, i)
         for source in ("Single", "Nested") for call in ("Add", "Insert", "Sum")
         for i, label in enumerate(MODES) if (call == "Sum") == (i >= 6)}
FAULTS = ("BadMove", "BadCleanup")
NAMES = tuple(CASES) + FAULTS


def program():
    blocks = []
    for name, (source, call, mode) in CASES.items():
        operation = {"Sum": "code = values.Sum();", "Add": "list.AddRange(values);",
                     "Insert": "list.InsertRange(1, values);"}[call]
        blocks.append(f"""public static int {name}(int x) {{
        var list = new List<int>(2) {{ 7, 11 }};
        var values = new {source}(x, {mode});
        int code = 0;
        try {{ {operation} }}
        catch (ArgumentException) {{ code = 31; }}
        catch (InvalidOperationException) {{ code = 53; }}
        catch (OverflowException) {{ code = 71; }}
        GC.Collect();
        for (int i = 0; i < list.Count; ++i) code = code * 397 + list[i];
        return code * 113 + values.History();
    }}""")
    return CALLER.replace("CASES", "\n    ".join(blocks)).replace("METHODS", ", ".join(NAMES))


def reference(work, out):
    root = work / "ForeignRange"
    folder = root / "bin/Release/net10.0"
    caller = folder / "ForeignRange.dll"
    libraries = [folder / "LeftItems.dll", folder / "RightItems.dll"]
    for name, code in (("LeftItems", SINGLE), ("RightItems", NESTED), ("ForeignRange", program())):
        for ext, expected in ((".cs", code), (".csproj", project(name))):
            file = work / name / (name + ext)
            if caller.exists():
                require(file.read_text(encoding="utf-8") == expected, "cached project changed")
            else:
                file.parent.mkdir(parents=True, exist_ok=True)
                file.write_text(expected, encoding="utf-8")
    if not caller.exists():
        require(subprocess.check_output(["dotnet", "--version"], cwd=root, text=True).strip() ==
                "10.0.403", "SDK changed")
        subprocess.run(["dotnet", "build", "-c", "Release", "-m:1", "--nologo"],
                       cwd=root, timeout=300, check=True)
    result = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                            check=True, timeout=150, capture_output=True)
    (out / "oracle.tsv").write_bytes(result.stdout)
    (out / "metadata.tsv").write_bytes(result.stderr)
    metadata = result.stderr.decode().splitlines()
    require(digest(Path(metadata[0])) == CORE and all(row.split("\t")[0] in ("slot", "body", "clause")
            for row in metadata[1:]), "unexpected metadata or runtime")
    oracle, roots = {}, {}
    for line in result.stdout.decode().splitlines():
        entry, method, token, *values = line.split("\t")
        require(entry == "Entry" and len(values) == len(INPUTS) and method not in oracle, "invalid oracle")
        roots[method] = token
        oracle[method] = list(map(int, values))
    require(tuple(oracle) == NAMES, "unexpected reference methods")
    return caller, libraries, oracle, roots, metadata[1:]


def targets(libraries, metadata):
    # Cross-check each reflection mapping against the physical MethodDef
    # and IL. The fixture refers to each source but never names its iterator.
    bindings = {}
    for image in libraries:
        slots = {}
        for row in metadata:
            fields = row.split("\t")
            if fields[:2] != ["slot", image.assembly]:
                continue
            _, _, owner, method, slot, implementation, token, flags, il = fields
            body = image.method(token)
            key, = [key for key, shape in SLOTS.items() if (slot, method) == shape[3:5]]
            require(key not in slots and body.ordinary_il() and body.owner == owner and
                    (body.name, body.flags, body.code) == (implementation, int(flags, 16), bytes.fromhex(il)),
                    "unverified implementation")
            slots[key] = token, body.full_name
        require(set(slots) == set(FACES), "incomplete interface map")
        source = image.method(slots["O"][0]).owner
        iterator, = {image.method(slots[k][0]).owner for k in "MCD"}
        require(iterator.startswith(source + "+"), "expected nested iterator")
        bindings[image.sha] = slots
    return bindings


def start(image, method):
    header = image.offset(method.rva)
    return header + (1 if image.data[header] & 3 == 2 else 4 * (image.u16(header) >> 12))


def clauses(image, token):
    method = image.method(token)
    section = (start(image, method) + len(method.code) + 3) & ~3
    kind = image.data[section]
    require(kind in (1, 65), "unexpected cleanup section")
    fmt = "<IIIIII" if kind == 65 else "<HHBHBI"
    stride = struct.calcsize(fmt)
    size = image.u32(section) >> 8
    require(size > 4 and (size - 4) % stride == 0, "invalid cleanup table size")
    for pos in range(section + 4, section + size, stride):
        flags, first, length, handler, count, extra = struct.unpack(fmt, image.block(pos, stride))
        require(flags in (2, 4) and not extra and method.code[handler + count - 1] == 0xdc,
                "unsupported cleanup region")
        yield pos, ("Fault" if flags == 4 else "Finally", first, length, handler, count)


def metadata_check(image, slots, metadata, nested):
    helpers, actual = {}, []
    owner = image.method(slots["D"][0]).owner
    for row in metadata:
        kind, assembly, token, *fields = row.split("\t")
        if assembly != image.assembly or kind == "slot":
            continue
        if kind == "clause":
            actual.append((token, fields[0], *map(int, fields[1:])))
            continue
        body = image.method(token)
        require(kind == "body" and body.owner == owner and body.ordinary_il() and
                (body.name, body.code) == (fields[0], bytes.fromhex(fields[1])), "wrong iterator body")
        if body.name.startswith("<>m__Finally"):
            require(body.flags & 0x857 == 1 and body.signature == bytes.fromhex("20 00 01"),
                    "wrong cleanup helper signature")
            helpers[body.name] = token
    expected = [(slots[key][0], *region) for key in "DM" for _, region in clauses(image, slots[key][0])]
    require(actual == expected and [r[1] for r in actual] == ["Finally"] * (1 + nested) + ["Fault"],
            "unexpected C# exception clauses")
    require(set(helpers) == {"<>m__Finally" + str(i) for i in range(1, 2 + nested)}, "missing cleanup")
    return helpers


def mutations(image, slots):
    move, dispose = (slots[key][0] for key in "MD")
    for token, flags, label in ((move, 2, "move-finally"), (dispose, 4, "dispose-fault")):
        pos, _ = next(clauses(image, token))
        data = bytearray(image.data)
        data[pos] = flags
        yield label, data, 5
    # Redirect a private write to another int field with initonly set.
    body = image.method(move)
    offset = start(image, body)
    data = bytearray(image.data)
    pos = offset + body.code.index(bytes.fromhex("7d 03 00 00 04")) + 1
    require(image.row(4, 1)[0] & 0x20 and image.row(4, 3)[0] == 1, "changed field flags")
    data[pos] = 1
    yield "readonly", data, 3
    # Keep the EH table intact but corrupt the stack at endfinally.
    data = bytearray(image.data)
    _, (_, _, _, handler, count) = next(clauses(image, move))
    data[offset + handler + count - 1] = 0x26
    yield "fault-pop", data, 3


SUM = "System.Linq.Enumerable::Sum"
LINQ = "1c6886fb239a6af59da0dc1561d9f010e2e983a1e826d6e8f8a61f7ea42a3af1"
SUM_SITES = {"O": ("IL_0028", "0A000043"), "M": ("IL_0051", "0A000026"),
             "C": ("IL_0031", "0A000044"), "D": ("IL_005E", "0A000027")}
ROUTES = {**CASES, "BadMove": ("Single", "Add", 3), "BadCleanup": ("Nested", "Insert", 5)}


def public_target(call):
    if call == "Sum":
        return LINQ, "0600010D", SUM
    name = APPEND if call == "Add" else INSERT
    return CORE, TARGETS[name], name


def check_calls(frame, call, mode, image, slots):
    # P marks a mutation, T the second checked addition overflowing before
    # the third MoveNext. Lowercase means the callback unwound.
    count = (3, 0, 0, 1, 3, 1, 2, 2)[mode]
    total = call == "Sum"
    path = "O" + ("MC" if total else "MCP") * count
    path += ("Td" if mode == 7 else "TD") if total else ("MD" if mode < 2 else "mD")
    require(frame.outcome == ("return" if mode < 2 else "unwind"), "wrong public outcome")
    source = (LINQ, "06000112") if total else (CORE, frame.row[6])
    events = [e for e in frame.events() if
              (e.row[1:3] == source and (not total or e.event.startswith("callback") or
               (e.event == "service" and e.row[7] in FACES.values()))) or
              (total and e.event == "throw" and e.row[1:3] == (CORE, "0600167F"))]
    used = 0
    for symbol in path:
        if symbol == "T":
            require(events[used].row[3:7] == ("IL_0002", "00000000", CORE, "0600167F"),
                    "expected checked addition overflow before cleanup")
            used += 1
            continue
        if symbol == "P":
            mutation = ("IL_007E", "0A0012BD", CORE, "0600A450", LIST + "Add") if call == "Add" else (
                "IL_00EE", "0A002061", CORE, "0600A478", LIST + "Insert")
            require([(e.event, e.row[3:]) for e in events[used:used + 2]] ==
                    [("enter", mutation), ("return", mutation)], "missing nested list mutation")
            used += 2
            continue
        key = symbol.upper()
        a, i, operand, token, _, _ = SLOTS[key]
        site = SUM_SITES[key] if total else (f"IL_{a if call == 'Add' else i:04X}", operand)
        service, begin, end = events[used:used + 3]
        require(service.event == "service" and service.row[3:] == (*site, CORE, token, FACES[key]) and
                begin.event == "callback" and begin.row[:5] == service.row[:5] and
                begin.row[5:] == (image.sha, *slots[key]) and begin.row == end.row and
                end.event == ("callback-return" if symbol == key else "callback-unwind"), "wrong cursor dispatch")
        used += 3
    require(used == len(events), "trailing cursor event")


def cleanup_calls(nested, mode):
    # Every transition corresponds to a physical call or newobj. A fault
    # during the last MoveNext runs Dispose after the failing helper has
    # advanced the state. A second Dispose must never repeat its work.
    last = "2" if nested else "1"
    result = [("O", "N", "return")]
    if mode < 2:
        if nested and mode == 0:
            result.append(("M", "2", "return"))
        return result + [("M", "1", "return")]
    if mode == 4:
        result.append(("M", last, "unwind"))
    if mode < 6:
        result.append(("M", "D", "unwind" if mode == 5 else "return"))
    if nested and mode not in (2, 4):
        result.append(("D", "2", "unwind" if mode in (5, 7) else "return"))
    if nested or mode != 4:
        result.append(("D", "1", "unwind" if not nested and mode in (5, 7) else "return"))
    return result


def audit(data, selected, caller, sources, roots, slots, helpers):
    dispatch, managed, report = data
    require(not native(dispatch) and not any(r[2:4] == ["1002F", "00000006"] for r in dispatch),
            "native range or Sum dispatch")
    allowed, expected, calls = set(), [], []
    collects = Counter()
    for name in selected:
        source, call, mode = ROUTES[name]
        nested = source == "Nested"
        image = sources[nested]
        methods = slots[image.sha]
        target = public_target(call)
        for key, method in methods.items():
            allowed.add(((caller.sha, roots[name]), target[:2],
                         (CORE, SLOTS[key][3], FACES[key]), (image.sha, *method)))
        tokens = {key: row[0] for key, row in methods.items()}
        tokens.update({key[-1]: token for key, token in helpers[image.sha].items()})
        for _ in INPUTS:
            expected.append((name, call, mode, image))
            for parent, child, outcome in cleanup_calls(nested, mode):
                calls.append(("Entry::" + name, image.sha, tokens[parent], tokens.get(child), outcome))
                if child in "12":
                    collects["Entry::" + name, image.method(tokens[child]).full_name] += 1
            moves = int(mode not in (1, 2)) + int(mode in (0, 4))
            collects["Entry::" + name, methods["M"][1]] += moves
            if name not in FAULTS:
                collects["Entry::" + name, "Entry::" + name] += 1
    frames = list(parse_events(managed, imported_cursors=allowed))
    public = [f for f in frames if f.row[7] in (*TARGETS, SUM) and f.row[1] == caller.sha]
    for frame, (name, call, mode, image) in zip(public, expected, strict=True):
        row = frame.row
        require(row[:3] == ("Entry::" + name, caller.sha, roots[name]) and row[4].startswith("0A") and
                row[5:] == public_target(call), "unverified public caller")
        opcode, reference = caller.site(*row[2:5])
        require(opcode.startswith("28" if call == "Sum" or name in FAULTS else "6f") and
                reference[0] == row[7].split("::")[1], "wrong direct or virtual call")
        check_calls(frame, call, mode, image, slots[image.sha])

    # Inspect private calls even when nested inside another managed frame.
    actual = []
    for frame in frames:
        if frame.row[1] not in slots:
            continue
        pending = [frame]
        while pending:
            current = pending.pop()
            row = current.row
            image, = [src for src in sources if src.sha == row[1]]
            code, _ = image.site(*row[2:5])
            method = image.method(row[6])
            require(row[4] == row[6] and row[1] == row[5] and row[7] == method.full_name, "bad private call")
            constructor = method.name == ".ctor"
            require(code.startswith("73" if constructor else "28") and
                    method.owner == image.method(slots[image.sha]["M"][0]).owner, "wrong cleanup owner")
            actual.append((*row[:3], None if constructor else row[6], current.outcome))
            pending.extend(child for child in reversed(current.children) if hasattr(child, "outcome"))
    require(actual == calls, "wrong iterator cleanup order or outcome")
    gc = Counter((r[4], r[0]) for r in dispatch if r[2:4] == ["10079", "00000000"])
    require(gc == collects, "unexpected number of explicit collections")
    if tuple(selected) == FAULTS:
        for image, token, name in ((sources[0], slots[sources[0].sha]["M"][0], "ArgumentException"),
                                   (sources[1], helpers[sources[1].sha]["<>m__Finally2"], "InvalidOperationException")):
            method = image.method(token)
            identity = f"System.{name} [{image.file}!{method.owner}.{method.name}]"
            sites = re.findall(r"0x" + token + r" IL_([0-9A-F]+): " + re.escape(identity), report)
            require(len(sites) == len(INPUTS) and len(set(sites)) == 1 and
                    method.code[int(sites[0], 16)] == 0x7a, "wrong unhandled exception origin")
    print(f"public={len(public)} callbacks={sum(r[-1] == 'callback' for r in managed)} "
          f"private_calls={len(actual)} gc={sum(gc.values())} native=0", flush=True)
    return allowed


def tampering(rows, allowed):
    rows = [r for r in rows if r[0] == "Entry::NestedSumEarlyClose"]

    def reject(data, bindings):
        try:
            list(parse_events(data, imported_cursors=bindings))
        except ValueError:
            return
        raise ValueError("accepted altered iterator events")

    reject(rows, ())
    for name, event, column, value in (("Dispose", "callback", 5, rows[0][1]),
                                       ("Finally2", "enter", 2, "06000007"),
                                       ("Finally1", "return", 3, "IL_0000")):
        copy = [list(r) for r in rows]
        item = next(r for r in copy if r[7].endswith(name) and r[-1] == event)
        item[column] = value
        reject(copy, allowed)
    print("PASS missing binding and three altered callbacks or cleanup calls")


FRAMEWORK = {
    **IMAGES,
    "System.Collections.dll": COLLECTIONS,
    "System.Linq.dll": LINQ,
    "System.Memory.dll": "5bbec55d9b01c664055180840b651b1b1f01c15f7f45ee84192b95a09f2c355b",
    "System.Numerics.Vectors.dll": "2025fbc96c75d61d82cee26ccacb100d773a4e393630e2697a5c7bc6c4ee5a8e",
    "System.Runtime.InteropServices.dll": "bde2bb33524a73e2964cd47ddf753150d685b31ebb1c4779e66ca426b2b419bf",
    "System.Runtime.Intrinsics.dll": "61cedf60e24e672bbde2869ceaee84342d22823315aae7fb7b768e9a6e6893a2",
}


def verify(hosts, runtime, out, baseline=None, cache=None):
    out.mkdir(parents=True)
    fx = [runtime / name for name in FRAMEWORK]
    require(all(digest(file) == FRAMEWORK[file.name] for file in fx), "framework drift")
    caller, libraries, oracle, roots, metadata = reference(cache or out, out)
    if baseline:
        for total, status in ((False, 5), (True, 3)):
            selected = tuple(n for n in NAMES if ("Sum" in n) == total)
            capture(baseline, fx + libraries, caller, out, "before-" + str(status), selected, oracle, status)
    images = []
    try:
        for file in [caller, *libraries]:
            images.append(Image(file, digest(file)))
        app, *sources = images
        slots = targets(sources, metadata)
        helpers = {img.sha: metadata_check(img, slots[img.sha], metadata, i) for i, img in enumerate(sources)}
        for label, order in (("forward", fx + libraries), ("reverse", (fx + libraries)[::-1])):
            for group, selected, status in ((label, tuple(CASES), 0), (label + "-faults", FAULTS, 6)):
                data = capture(hosts, order, caller, out, group, selected, oracle, status)
                ledger = audit(data, selected, app, sources, roots, slots, helpers)
                if group == "forward":
                    tampering(data[1], ledger)
        selected = ("SingleAddComplete", "SingleInsertComplete", "SingleSumEarly")
        for case, bad, status in mutations(sources[0], slots[sources[0].sha]):
            directory = out / case
            directory.mkdir()
            invalid = directory / sources[0].file
            invalid.write_bytes(bad)
            dispatch, managed, report = capture(hosts, fx + [invalid, libraries[1]], caller, out,
                                                 case, selected, oracle, status)
            require(not managed and not dispatch, "malformed iterator started executing")
            require(report.count("[" + invalid.name + "!") == len(selected) * len(INPUTS), "lost fault image")
    finally:
        for image in images:
            image.close()
    print("PASS C# iterator fault/finally, both load orders, early disposal, GC and invalid bodies")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out", "baseline", "cache"):
        parser.add_argument("--" + key, type=Path, required=key in ("hosts", "runtime", "out"))
    verify(**{k: v.resolve() if v else None for k, v in vars(parser.parse_args()).items()})
