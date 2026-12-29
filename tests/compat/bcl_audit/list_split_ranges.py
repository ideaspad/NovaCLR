"""Independent imported IEnumerator<int> bodies and compiler-generated iterators."""
import argparse
from collections import Counter
from pathlib import Path
import subprocess
import re

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import parse_events
from list_add import COLLECTIONS
from list_range_images import capture, project
from list_range_linked import APPEND, INSERT, LIST, SLOTS, TARGETS, native
from joint_pe import Image
from migration import require

HEADER = r"""
using System;
using System.Collections;
using System.Collections.Generic;

namespace Shared;
public sealed class Items : IEnumerable<int> {
    readonly int seed;
    readonly int mode;
    public Items(int x, int m) { seed = x; mode = m; }
    IEnumerator IEnumerable.GetEnumerator() => GetEnumerator();
"""
SPLIT = HEADER + r"""
    public IEnumerator<int> GetEnumerator() {
        if (mode == 2) throw new ArgumentException();
        return new Cursor(seed, mode);
    }
}
internal sealed class Cursor : IEnumerator<int> {
    readonly int seed;
    readonly int mode;
    int position;
    internal Cursor(int x, int m) { seed = x; mode = m; }
    public bool MoveNext() {
        if (mode == 7) GC.Collect();
        ++position;
        if (position == 2 && (mode == 3 || mode == 6)) throw new ArgumentException();
        return mode != 1 && position <= 3;
    }
    public int Current {
        get {
            if (mode == 7) GC.Collect();
            if (mode == 4 && position == 2) throw new ArgumentException();
            return seed + position * 17;
        }
    }
    object IEnumerator.Current => Current;
    public void Reset() => throw new NotSupportedException();
    public void Dispose() => throw new ArgumentException();
    void IDisposable.Dispose() {
        if (mode == 7) GC.Collect();
        if (mode == 5 || mode == 6) throw new InvalidOperationException();
    }
}
"""
YIELD = HEADER + r"""
    public IEnumerator<int> GetEnumerator() {
        if (mode == 1) yield break;
        if (mode == 2) throw new ArgumentException();
        for (int i = 1; i <= 3; i++) {
            if (mode == 7) GC.Collect();
            if (mode == 3 && i == 2) throw new ArgumentException();
            yield return seed + i * 101;
        }
    }
}
"""
CALLER = r"""
extern alias L;
extern alias R;
using System;
using System.Collections;
using System.Collections.Generic;
using System.Reflection;
using Left = L::Shared.Items;
using Right = R::Shared.Items;

public static class Entry {
    CASES
    public static int Both(int x) {
        var items = new List<int>(1) { 11 };
        items.AddRange(new Left(x, 7));
        GC.Collect();
        items.InsertRange(1, new Right(~x, 7));
        items.InsertRange(0, new Left(5, 0));
        items.AddRange(new Right(x + 1, 0));
        int sum = 0;
        for (int i = 0; i < items.Count; ++i) sum = sum * 397 + items[i];
        return sum;
    }
    public static int Bounds(int x) {
        var items = new List<int>();
        try { items.InsertRange(1, new Left(x, 2)); return 0; }
        catch (ArgumentOutOfRangeException) { return items.Count; }
    }
    public static int BadMove(int x) {
        new List<int>().AddRange(new Right(x, 3));
        return -1;
    }
    public static int BadRead(int x) {
        new List<int>().InsertRange(0, new Left(x, 4));
        return -1;
    }
    public static int BadDispose(int x) {
        new List<int>().AddRange(new Left(x, 6));
        return -1;
    }
    public static int Calls(int x) {
        new List<int>().AddRange(new Left(x, 7));
        var a = new List<int>();
        a.AddRange(new Right(x, 7));
        a.InsertRange(1, new Left(x, 7));
        new List<int>().InsertRange(0, new Right(x, 7));
        return a.Count + a[1];
    }
    public static void Main() {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var run in new Converter<int,int>[] { METHODS }) {
            Console.WriteLine($"Entry\t{run.Method.Name}\t{run.Method.MetadataToken:X8}\t" +
                string.Join("\t", Array.ConvertAll(inputs, x => {
                    try { return run(x); }
                    catch (ArgumentException) when (run == BadMove || run == BadRead) { return 0; }
                    catch (InvalidOperationException) when (run == BadDispose) { return 0; }
                    catch (ArgumentException) when (run == BadDispose) { throw new Exception("cleanup skipped"); }
                })));
        }
        foreach (var source in new IEnumerable<int>[] { new Left(1, 0), new Right(1, 0) }) {
            var a = source.GetType();
            var b = source.GetEnumerator().GetType();
            if (a == b || !a.IsSealed || !b.IsSealed || b.Assembly != a.Assembly) throw new Exception();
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
            foreach (var t in new[] {a, b}) {
                var flags = BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Instance | BindingFlags.DeclaredOnly;
                foreach (var f in t.GetFields(flags)) Console.Error.WriteLine(
                    $"field\t{t.FullName}\t{f.MetadataToken:X8}\t{f.Name}\t{f.FieldType}\t{(int)f.Attributes:X4}");
                foreach (var m in t.GetConstructors(flags)) Console.Error.WriteLine(
                    $"ctor\t{t.FullName}\t{m.MetadataToken:X8}\t{(int)m.Attributes:X4}\t" +
                    Convert.ToHexString(m.GetMethodBody().GetILAsByteArray()));
            }
        }
    }
}
"""
MODES = ("Normal", "Empty", "Start", "Move", "Read", "Close", "Replace", "Reclaim")
REGULAR = tuple((cls + call + mode, cls, call, number)
                for cls in ("Left", "Right") for call in ("Add", "Insert")
                for number, mode in enumerate(MODES) if cls == "Left" or number in (0, 1, 2, 3, 7))
NORMAL = tuple(name for name, *_ in REGULAR) + ("Both", "Bounds", "Calls")
FAULTS = ("BadMove", "BadRead", "BadDispose")
NAMES = NORMAL + FAULTS


def program():
    code = []
    for name, source, call, mode in REGULAR:
        operation = "AddRange(" if call == "Add" else "InsertRange(1, "
        code.append(f"""public static int {name}(int x) {{
        var a = new List<int>(2) {{ 7, 11 }};
        int sum = 0;
        try {{ a.{operation}new {source}(x, {mode})); }}
        catch (ArgumentException) {{ sum = 37; }}
        catch (InvalidOperationException) {{ sum = 53; }}
        GC.Collect();
        for (int i = 0; i < a.Count; ++i) sum = sum * 31 + a[i];
        return sum + a.Capacity;
    }}""")
    return CALLER.replace("CASES", "\n    ".join(code)).replace("METHODS", ", ".join(NAMES))


def reference(work, out):
    root = work / "ForeignRange"
    folder = root / "bin/Release/net10.0"
    caller = folder / "ForeignRange.dll"
    libraries = [folder / "LeftItems.dll", folder / "RightItems.dll"]
    for name, code in (("LeftItems", SPLIT), ("RightItems", YIELD), ("ForeignRange", program())):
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
    require(digest(Path(metadata[0])) == CORE and all(row.split("\t")[0] in ("slot", "field", "ctor")
            for row in metadata[1:]), "unexpected metadata or runtime")
    oracle, roots = {}, {}
    for line in result.stdout.decode().splitlines():
        entry, method, token, *values = line.split("\t")
        require(entry == "Entry" and len(values) == len(INPUTS) and method not in oracle, "invalid oracle")
        roots[method] = token
        oracle[method] = list(map(int, values))
    require(tuple(oracle) == NAMES, "unexpected reference methods")
    return caller, libraries, oracle, roots, metadata[1:]


FACES = {"O": "System.Collections.Generic.IEnumerable`1::GetEnumerator",
         "M": "System.Collections.IEnumerator::MoveNext",
         "C": "System.Collections.Generic.IEnumerator`1::get_Current",
         "D": "System.IDisposable::Dispose"}


def targets(libraries, metadata):
    # Cross-check each reflection mapping against the physical MethodDef
    # and IL. The fixture refers to each source but never names its iterator.
    bindings = {}
    for index, image in enumerate(libraries):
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
        require(source != iterator and (iterator.startswith(source + "+") == bool(index)),
                "unexpected iterator shape")
        bindings[image.sha] = slots
    return bindings


def routes(name, libraries):
    left, right = libraries
    if name == "Both":
        return ((APPEND, left, 7), (INSERT, right, 7), (INSERT, left, 0), (APPEND, right, 0))
    if name == "Calls":
        return ((APPEND, left, 7), (APPEND, right, 7), (INSERT, left, 7), (INSERT, right, 7))
    if name == "Bounds":
        return ((INSERT, left, -1),)
    if name == "BadMove":
        return ((APPEND, right, 3),)
    if name == "BadRead":
        return ((INSERT, left, 4),)
    if name == "BadDispose":
        return ((APPEND, left, 6),)
    item, = [case for case in REGULAR if case[0] == name]
    _, source, call, mode = item
    return ((APPEND if call == "Add" else INSERT, left if source == "Left" else right, mode),)


def path(mode, generated):
    if mode == 2:
        # The first instruction of an iterator body executes at MoveNext.
        return "OmD" if generated else "o"
    return {-1: "", 1: "OMD", 3: "OMCPmD", 4: "OMCPMcD", 5: "OMCPMCPMCPMd",
            6: "OMCPmd"}.get(mode, "OMCPMCPMCPMD")


def check_slots(frame, items, generated, public, mode):
    expected = path(mode, generated)
    require(frame.outcome == ("return" if expected and expected.isupper() else "unwind"),
            "incorrect range outcome")
    events = [e for e in frame.events() if e.row[1:3] == (CORE, frame.row[6])]
    if mode == -1:
        helper = ("IL_0013", "06002453", CORE, "06002453",
                  "System.ThrowHelper::ThrowArgumentOutOfRange_IndexMustBeLessOrEqualException")
        require([(e.event, e.row[3:]) for e in events] == [("enter", helper), ("unwind", helper)] and
                not any(e.event == "callback" for e in frame.events()), "opened out-of-range source")
        return 0
    used = count = 0
    append = public == APPEND
    for operation in expected:
        if operation == "P":
            mutation = ("IL_007E", "0A0012BD", CORE, "0600A450", LIST + "Add") if append else (
                "IL_00EE", "0A002061", CORE, "0600A478", LIST + "Insert")
            require([(e.event, e.row[3:]) for e in events[used:used + 2]] ==
                    [("enter", mutation), ("return", mutation)], "wrong nested mutation")
            used += 2
            continue
        key = operation.upper()
        a, i, operand, slot, _, _ = SLOTS[key]
        service, begin, end = events[used:used + 3]
        require(service.event == "service" and service.row[3:] ==
                (f"IL_{a if append else i:04X}", operand, CORE, slot, FACES[key]), "invalid service")
        require(begin.event == "callback" and begin.row[:5] == service.row[:5] and
                begin.row[5:] == items[key] and begin.row == end.row and
                end.event == ("callback-return" if key == operation else "callback-unwind"),
                "wrong concrete iterator callback")
        used += 3
        count += 1
    require(used == len(events), "unmatched operations")
    return count


def audit(data, selected, caller, libraries, roots, slots):
    dispatch, managed, report = data
    require(not native(dispatch), "native range dispatch")
    allowed = set()
    wanted = []
    for name in selected:
        for public, library, mode in routes(name, libraries):
            for key, method in slots[library.sha].items():
                allowed.add(((caller.sha, roots[name]), (CORE, TARGETS[public]),
                             (CORE, SLOTS[key][3], FACES[key]), (library.sha, *method)))
        for _ in INPUTS:
            wanted.extend((name, *route) for route in routes(name, libraries))
    frames = list(parse_events(managed, imported_cursors=allowed))
    public = [f for f in frames if f.row[7] in TARGETS]
    constructors = Counter()
    callbacks = direct = 0
    for frame, (name, method, library, mode) in zip(public, wanted, strict=True):
        row = frame.row
        require(row[:3] == ("Entry::" + name, caller.sha, roots[name]) and row[4].startswith("0A") and
                row[5:] == (CORE, TARGETS[method], method), "wrong range root")
        physical, reference = caller.site(*row[2:5])
        direct += physical.startswith("28")
        require(reference[0] == method.split("::")[1], "wrong public MemberRef")
        bound = {k: (library.sha, *v) for k, v in slots[library.sha].items()}
        generated = library is libraries[1]
        callbacks += check_slots(frame, bound, generated, method, mode)
        if mode != -1 and (generated or mode != 2):
            constructors[row[0], library.sha] += 1
    actual = Counter()
    for frame in frames:
        row = frame.row
        if row[1] not in slots:
            continue
        image, = [image for image in libraries if image.sha == row[1]]
        constructor = image.method(row[6])
        factory = slots[image.sha]["O"][0]
        target = image.method(slots[image.sha]["M"][0]).owner
        require(row[2] == factory and row[4] == row[6] and row[5] == image.sha and
                row[7] == constructor.full_name and (constructor.owner, constructor.name) == (target, ".ctor") and
                frame.outcome == "return" and image.site(*row[2:5])[0].startswith("73"),
                "unverified constructor call")
        actual[row[0], image.sha] += 1
    require(actual == constructors, "wrong constructor count")
    if tuple(selected) == FAULTS:
        for index, key, error in ((1, "M", "ArgumentException"), (0, "C", "ArgumentException"),
                                  (0, "D", "InvalidOperationException")):
            image = libraries[index]
            token, _ = slots[image.sha][key]
            method = image.method(token)
            identity = f"System.{error} [{image.file}!{method.owner}.{method.name}]"
            sites = re.findall(r"0x" + token + r" IL_([0-9A-F]+): " + re.escape(identity), report)
            require(len(sites) == len(INPUTS) and len(set(sites)) == 1 and
                    method.code[int(sites[0], 16)] == 0x7a, "wrong physical throw")
    expected_calls = 2 * ("Calls" in selected) + len(set(selected) & set(FAULTS))
    require(direct == expected_calls * len(INPUTS), "missing direct call")
    print(f"verified ranges={len(public)} direct={direct} constructors={sum(actual.values())} "
          f"callbacks={callbacks} native=0",
          flush=True)
    return allowed


def tampering(rows, ledger):
    rows = [row for row in rows if row[0] == "Entry::RightAddNormal"]

    def rejected(data, mapping):
        try:
            list(parse_events(data, imported_cursors=mapping))
        except ValueError:
            return
        raise ValueError("forged iterator evidence accepted")

    rejected(rows, ())
    for name, column, changed in (("MoveNext", 6, "06000003"),
                                  ("get_Current", 7, "Shared.Items::get_Current"),
                                  ("Dispose", 5, rows[0][1]),
                                  (".ctor", 2, "06000006")):
        altered = [list(row) for row in rows]
        index = next(i for i, row in enumerate(rows) if row[7].endswith(name) and
                     ((name != ".ctor" and row[8] == "callback") or
                      (name == ".ctor" and row[8] == "enter" and row[4].startswith("06"))))
        for row in altered[index:index + 2]:
            row[column] = changed
        rejected(altered, ledger)
    print("PASS missing map and four forged iterator events")


def mutations(image, slots):
    def method(key, before, after):
        body = image.method(slots[key][0])
        require(len(before) == len(after) and body.code.count(before) == 1, "unexpected IL")
        header = image.offset(body.rva)
        start = header + (1 if image.data[header] & 3 == 2 else 4 * (image.u16(header) >> 12))
        pos = start + body.code.index(before)
        require(image.block(pos, len(before)) == before, "wrong mutation offset")
        data = bytearray(image.data)
        data[pos:pos + len(before)] = after
        return data

    if image.assembly == "LeftItems":
        # The two constructors have the same argument shape. A factory
        # returning the enumerable itself cannot satisfy IEnumerator<int>.
        yield "wrong-owner", method("O", bytes.fromhex("73 04 00 00 06"), bytes.fromhex("73 01 00 00 06"))
        return
    # Construct the expected type but return the source. This requires full
    # stack verification of the ret, independently of constructor discovery.
    yield "wrong-return", method("O", bytes.fromhex("25 02 7D 05 00 00 04"),
                                 bytes.fromhex("26 02 00 00 00 00 00"))
    # Instead of returning the integer Current, load the captured reference.
    yield "wrong-field", method("C", bytes.fromhex("7B 04 00 00 04"), bytes.fromhex("7B 05 00 00 04"))
    # Redirect the actual MethodImpl body to another method on this iterator.
    start, stride, widths = image.tables[25]
    current = int(slots["C"][0][2:], 16) << 1
    move = int(slots["M"][0][2:], 16) << 1
    rid, = [i for i in range(1, image.counts[25] + 1) if image.row(25, i)[1] == current]
    pos = start + (rid - 1) * stride + widths[0]
    data = bytearray(image.data)
    data[pos:pos + widths[1]] = move.to_bytes(widths[1], "little")
    yield "wrong-slot", data


def verify(hosts, runtime, out, baseline=None, cache=None):
    out.mkdir(parents=True)
    required = {**IMAGES, "System.Collections.dll": COLLECTIONS}
    fx = [runtime / name for name in required]
    require(all(digest(file) == required[file.name] for file in fx), "framework drift")
    caller, libraries, oracle, roots, metadata = reference(cache or out, out)
    if baseline:
        capture(baseline, fx + libraries, caller, out, "before", NAMES, oracle, 3)
    images = []
    try:
        for file in [caller, *libraries]:
            images.append(Image(file, digest(file)))
        app, *sources = images
        slots = targets(sources, metadata)
        for label, order in (("forward", fx + libraries), ("reverse", (fx + libraries)[::-1])):
            for group, selected, status in ((label, NORMAL, 0), (label + "-faults", FAULTS, 6)):
                data = capture(hosts, order, caller, out, group, selected, oracle, status)
                ledger = audit(data, selected, app, sources, roots, slots)
                if group == "forward":
                    tampering(data[1], ledger)
        for index, image in enumerate(sources):
            prefix = "Right" if index else "Left"
            selected = (prefix + "AddNormal", prefix + "InsertNormal")
            capture(hosts, fx + [libraries[1 - index]], caller, out, "missing-" + prefix, selected, oracle, 5)
            for case, bad in mutations(image, slots[image.sha]):
                directory = out / case
                directory.mkdir()
                invalid = directory / image.file
                invalid.write_bytes(bad)
                order = list(libraries)
                order[index] = invalid
                capture(hosts, fx + order, caller, out, case, selected, oracle, 3)
    finally:
        for image in images:
            image.close()
    print("PASS split and generated iterators, both load orders, exceptions and malformed images")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out", "baseline", "cache"):
        parser.add_argument("--" + key, type=Path, required=key in ("hosts", "runtime", "out"))
    verify(**{k: v.resolve() if v else None for k, v in vars(parser.parse_args()).items()})
