"""Exercise repeatable external generic sequence factories and independent cursors."""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import parse_events
from joint_pe import Image
from list_range_images import capture, project
from list_range_linked import SLOTS
from list_yield_cleanup import clauses
from generic_iterator_cleanup import LIBRARY as CURSOR
from migration import require

LIBRARY = CURSOR.replace("public IEnumerator<T> Read<T>", """
    public IEnumerable<T> Forward<T>(T first, T second, int mode) => Read<T>(first, second, mode);
    public IEnumerator<T> Open<T>(T first, T second, int mode) => Read<T>(first, second, mode).GetEnumerator();
    public IEnumerable<T> Read<T>""") + r"""
public sealed class Shelf<T> {
    public int history;
    T seed;
    public Shelf(T x) { seed = x; }
    public IEnumerable<T> Read(T second, int mode) {
        try {
            history = history * 10 + 1;
            GC.Collect();
            yield return seed;
            if (mode == 1) throw new ArgumentException();
            yield return second;
        } finally {
            GC.Collect();
            history = history * 10 + LAST;
        }
    }
}
"""
SINGLE = LIBRARY.replace("LAST", "5")
NESTED = LIBRARY.replace("LAST", "6")

CASES = {
    "Direct": ("Left", "Read", 0, ""),
    "Break": ("Right", "Read", 0, "break;"),
    "Forward": ("Left", "Forward", 0, ""),
    "Fail": ("Right", "Read", 1, ""),
    "Replace": ("Left", "Read", 3, ""),
    "Return": ("Right", "Read", 4, "return -7;"),
}
NAMES = (*CASES, "Restart", "Overlap", "Nested", "Closed", "Cross", "Open")


def program():
    source = r"""
extern alias L;
extern alias R;
using System;
using System.Collections.Generic;
using System.Reflection;
using Left = L::Shared.Items;
using Right = R::Shared.Items;
using LeftShelf = L::Shared.Shelf<int>;
using RightShelf = R::Shared.Shelf<int>;

public static class Entry {
"""
    for name, (kind, factory, mode, action) in CASES.items():
        source += f"""    public static int {name}(int x) {{
        var values = new {kind}(0);
        int code = 0;
        try {{
            foreach (var item in values.{factory}<int>(x, ~x, {mode})) {{
                GC.Collect();
                code = code * 31 + item;
                {action}
            }}
        }}
        catch (ArgumentException) when (values.History() == 1) {{ code += 11; }}
        catch (ArgumentException) {{ code += 13; }}
        catch (InvalidOperationException) when (values.History() == 13) {{ code += 17; }}
        catch (InvalidOperationException) {{ code += 19; }}
        catch (NullReferenceException) {{ code += 23; }}
        GC.Collect();
        return code * 397 + values.History();
    }}
"""
    return source + r"""
    public static int Open(int x) {
        var left = new Left(0);
        int code = 0;
        try {
            using var it = left.Open<int>(x, ~x, 2);
            while (it.MoveNext()) {
                GC.Collect();
                code = code * 17 + it.Current;
            }
        }
        catch (ArgumentException) { code += 7; }
        catch (InvalidOperationException) when (left.History() == 13) { code += 17; }
        catch (InvalidOperationException) { code += 19; }
        return code * 397 + left.History();
    }
    public static int Restart(int x) {
        var left = new Left(0);
        var seq = left.Read<int>(x, x + 33, 0);
        int code = 0;
        foreach (var item in seq) {
            code = code * 37 + item;
            break;
        }
        GC.Collect();
        foreach (var item in seq) code = code * 37 + item;
        GC.Collect();
        return code * 131 + left.History();
    }
    public static int Overlap(int x) {
        var right = new Right(0);
        var seq = right.Read<int>(x, x + 17, 0);
        int code = 0;
        using (var a = seq.GetEnumerator())
        using (var b = seq.GetEnumerator()) {
            if (!object.ReferenceEquals(seq, a) || object.ReferenceEquals(a, b)) return -11;
            if (!a.MoveNext()) return -13;
            GC.Collect();
            if (!b.MoveNext()) return -17;
            if (!a.MoveNext()) return -19;
            code = a.Current * 47 + b.Current;
        }
        return code * 131 + right.History();
    }
    public static int Nested(int x) {
        var right = new Right(0);
        var seq = right.Read<int>(x, x + 19, 0);
        int code = 0;
        foreach (var first in seq) {
            foreach (var second in seq) {
                GC.Collect();
                code = code * 67 + first * 7 + second;
                if (first != x) break;
            }
        }
        return code * 131 + right.History();
    }
    public static int Closed(int x) {
        var left = new LeftShelf(x);
        var seq = left.Read(x + 89, 0);
        int code = 0;
        foreach (var item in seq) code = code * 41 + item;
        GC.Collect();
        foreach (var item in seq) {
            code = code * 41 + item;
            break;
        }
        return code * 131 + left.history;
    }
    public static int Cross(int x) {
        var left = new LeftShelf(x);
        var right = new RightShelf(~x);
        int code = 0;
        try {
            foreach (var a in left.Read(11, 0)) {
                foreach (var b in right.Read(31, 1)) {
                    GC.Collect();
                    code = code * 7 + a + b * 5;
                }
            }
        }
        catch (ArgumentException) when (left.history == 1 && right.history == 1) { code += 11; }
        catch (ArgumentException) { code += 13; }
        return code * 131 + left.history * 73 + right.history;
    }
    public static void Main() {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var run in new Converter<int,int>[] { METHODS }) {
            Console.WriteLine($"Entry\t{run.Method.Name}\t{run.Method.MetadataToken:X8}\t" +
                string.Join("\t", Array.ConvertAll(inputs, run)));
        }
        foreach (var seq in new [] {
            new Left(0).Read<int>(1, 2, 0), new Right(0).Read<int>(1, 2, 0),
            new LeftShelf(1).Read(2, 0), new RightShelf(1).Read(2, 0) }) {
            using var first = seq.GetEnumerator();
            using var second = seq.GetEnumerator();
            var b = seq.GetType();
            if (!ReferenceEquals(seq, first) || ReferenceEquals(first, second) || second.GetType() != b)
                throw new Exception();
            var a = b.DeclaringType;
            if (!b.IsSealed || !b.IsConstructedGenericType || b.ContainsGenericParameters) throw new Exception();
            foreach (var contract in new[] {typeof(IEnumerable<int>), typeof(IEnumerator<int>),
                                           typeof(System.Collections.IEnumerator),
                                           typeof(IDisposable)}) {
                var owner = b;
                var map = owner.GetInterfaceMap(contract);
                for (int i = 0; i < map.TargetMethods.Length; i++) {
                    var method = map.TargetMethods[i];
                    var declaration = map.InterfaceMethods[i];
                    if (contract == typeof(System.Collections.IEnumerator) && declaration.Name != "MoveNext") continue;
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
""".replace("METHODS", ", ".join(NAMES))


def compile_caller(root, libs=None):
    folder = root / "bin/Release/net10.0"
    caller = folder / "ForeignRange.dll"
    proj = project("ForeignRange")
    projects = {}
    for prefix in ("Left", "Right"):
        key = prefix + "Items"
        if libs:
            dll = (libs / (key + ".dll")).resolve()
            require(dll.is_file(), "compiled source library missing")
            proj = proj.replace(f'<ProjectReference Include="../{key}/{key}.csproj"', f'<Reference Include="{dll}"')
        else:
            projects[root.parent / key] = (project(key), SINGLE if prefix == "Left" else NESTED)
    projects[root] = (proj, program())
    for directory, (prj, code) in projects.items():
        for ext, content in ((".csproj", prj), (".cs", code)):
            path = directory / (directory.name + ext)
            if caller.exists():
                require(path.read_text("utf8") == content, "cached fixture differs")
            else:
                directory.mkdir(exist_ok=True, parents=True)
                path.write_text(content, encoding="utf8")
    if not caller.exists():
        require(subprocess.check_output(["dotnet", "--version"], cwd=root, text=True).strip() ==
                "10.0.403", "SDK changed")
        subprocess.run(["dotnet", "build", "-c", "Release", "-m:1", "--nologo"],
                       cwd=root, timeout=240, check=True)
    images = [folder / f"{prefix}Items.dll" for prefix in ("Left", "Right")]
    if libs:
        require(all(digest(f) == digest(libs / f.name) for f in images), "library changed")
    return caller, images


def reference(work, out, libs):
    caller, images = compile_caller(work / "ForeignRange", libs)
    result = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                            check=True, timeout=120, capture_output=True)
    (out / "oracle.tsv").write_bytes(result.stdout)
    (out / "metadata.tsv").write_bytes(result.stderr)
    metadata = result.stderr.decode().splitlines()
    require(digest(Path(metadata[0])) == CORE, "wrong reference runtime")
    roots, oracle = {}, {}
    for line in result.stdout.decode().splitlines():
        entry, name, token, *values = line.split("\t")
        require(entry == "Entry" and len(values) == len(INPUTS) and name not in roots, "bad oracle")
        roots[name] = token
        oracle[name] = list(map(int, values))
    require(tuple(oracle) == NAMES, "incomplete reference")
    return caller, images, roots, oracle, metadata[1:]


# S / K are the owner and generated constructors. W forwards to factory F. P also opens it.
# O M C D are the four interface dispatches. H reads the state during a
# filter or after cleanup. Digits denote finally helpers, ! an unwind.
PATHS = {
    "Direct": "S F K O M C M C M 3 2 1 D H",
    "Open": "S P F K O M C M D 3 H !3 2 1 !D !M D H",
    "Break": "S F K O M C D 3 2 1 H",
    "Forward": "S W F K O M C M C M 3 2 1 D H",
    "Fail": "S F K O M C M H D 3 2 1 !M D H",
    "Replace": "S F K O M C M H D 3 H !3 2 !2 1 !D !M D H",
    "Return": "S F K O M C D 3 H !3 2 1 !D H",
    "Restart": "S F K O M C D 3 2 1 O M C M C M 3 2 1 D H",
    "Overlap": "S F K O O K M M M C C D 3 2 1 D 3 2 1 H",
    "Nested": "S F K O M C O K M C M C M 3 2 1 D M C O K M C D 3 2 1 M 3 2 1 D H",
    "Closed": "S F K O M C M C M 1 D O M C D 1",
    "Cross": "LS RS LF LK LO LM LC RF RK RO RM RC RM RD R1 R!M RD LD L1",
}
OWNERS = {"Shared.Items": 3, "Shared.Shelf`1": 1}
ORIGINS = {**{key: case[0][0] for key, case in CASES.items()},
           "Restart": "L", "Overlap": "R", "Nested": "R", "Closed": "L", "Cross": "", "Open": "L"}


def mapping(image, metadata):
    labels = {}
    contracts = {}
    reflected = {}
    for line in metadata:
        fields = line.split("\t")
        if fields[1] != image.assembly:
            continue
        if fields[0] == "slot":
            _, _, owner, name, declaration, implementation, token, flags, code = fields
            key, = [k for k in "OMCD" if SLOTS[k][3:5] == (declaration, name)]
            method = image.method(token)
            require(token not in labels and method.ordinary_il() and
                    owner.startswith(method.owner + "[[System.Int32, ") and
                    (method.name, method.flags, method.code) == (implementation, int(flags, 16), bytes.fromhex(code)),
                    "interface map and MethodDef disagree")
            labels[token] = key
            contracts.setdefault(method.owner, set()).add(key)
        elif fields[0] == "clause":
            reflected.setdefault(fields[2], []).append((fields[3], *map(int, fields[4:])))
        else:
            kind, _, token, name, code = fields
            method = image.method(token)
            require(kind == "body" and method.owner in contracts and method.ordinary_il() and
                    (method.name, method.code) == (name, bytes.fromhex(code)), "wrong IL body")
            if name.startswith("<>m__Finally"):
                require(method.flags & 0x857 == 1 and method.signature.hex() == "200001", "wrong cleanup helper")
                labels[token] = name[-1]
    require(len(contracts) == 2 and {owner.split("+")[0] for owner in contracts} == set(OWNERS) and
            all(slots == set("OMCD") for slots in contracts.values()), "wrong iterator contracts")
    regions = {}
    for rid in range(1, image.counts[6] + 1):
        token = f"06{rid:06X}"
        method = image.method(token)
        if method.owner in OWNERS:
            labels[token] = {".ctor": "S", "Read": "F", "Forward": "W", "Open": "P", "History": "H"}[method.name]
        elif method.owner in contracts and method.name == ".ctor":
            labels[token] = "K"
        if labels.get(token) in ("D", "M"):
            regions[token] = [region for _, region in clauses(image, token)]
            expected = ["Fault"] if labels[token] == "M" else ["Finally"] * OWNERS[method.owner.split("+")[0]]
            require([region[0] for region in regions[token]] == expected, "wrong exception regions")
    require(regions == reflected, "reflection and physical EH tables disagree")
    return labels


def audit(data, app, sources, roots, labels):
    dispatch, managed, _ = data
    list(parse_events(managed))
    libs = {image.sha: image for image in sources}
    observed = {name: [] for name in NAMES}
    for case, source, caller, offset, operand, target, token, fullname, event in managed:
        name = case.removeprefix("Entry::")
        require(target in libs and source in (app.sha, target), "wrong image identity")
        method = libs[target].method(token)
        shelf = name in ("Closed", "Cross")
        require(method.full_name == fullname and method.ordinary_il() and
                method.owner.split("+")[0] == ("Shared.Shelf`1" if shelf else "Shared.Items"),
                "wrong concrete declaring type")
        key = labels[target][token]
        if event not in ("enter", "unwind"):
            continue
        if event == "enter":
            sender = app if source == app.sha else libs[target]
            op, (member, _, args) = sender.site(caller, offset, operand)
            if sender is app:
                require(caller == roots[name] and key in "SWPFOMCDH", "unexpected public call")
                require(member in (method.name, method.name.split(".")[-1]), "wrong dispatch")
            else:
                require((member == method.name and key in "FKD123") or
                        (member == "GetEnumerator" and key == "O" and labels[target][caller] == "P"),
                        "unexpected internal call")
                if key == "F":
                    require(labels[target][caller] in ("W", "P"), "missing forwarder")
                if key == "K":
                    require(labels[target][caller] in ("O", "F"), "bad constructor site")
            require(op[:2] == "73" if key in "SK" else op[:2] in ("28", "6f"), "invalid call opcode")
            expected = ("0a0108" if sender is app else "0a011e00") if key in "FWP" and not shelf else ""
            require(args == expected, "wrong MethodSpec scope")
        observed[name].append(libs[target].assembly[0] + ("!" if event == "unwind" else "") + key)
    for name, order in PATHS.items():
        expected = [ORIGINS[name] + symbol for symbol in order.split()] * len(INPUTS)
        require(observed[name] == expected, "incorrect enumeration or cleanup order in " + name)
    for service, counts in ((["10079", "00000000"], (6, 5, 6, 5, 5, 5, 8, 7, 12, 5, 5, 4)),
                            (["10084", "00000010"], (2, 2, 2, 2, 2, 2, 3, 3, 4, 3, 4, 2))):
        actual = Counter(row[4] for row in dispatch if row[2:4] == service)
        require(actual == Counter({"Entry::" + n: len(INPUTS) * c
                                   for n, c in zip(NAMES, counts, strict=True)}), "wrong GC or thread service count")
    print(" ".join(key + "=" + str(sum(row[1:] == key for rows in observed.values() for row in rows))
                   for key in "FWPKOMCD321"), flush=True)


def corrupt(image, labels):
    # Change the generic MethodImpl body to the non-generic slot on the same type.
    open_token, = [token for token, label in labels.items() if label == "O" and
                   image.method(token).owner.startswith("Shared.Items+")]
    owner = image.method(open_token).owner
    other, = [rid for rid in range(1, image.counts[6] + 1)
              if image.method(f"06{rid:06X}").owner == owner and
              image.method(f"06{rid:06X}").name == "System.Collections.IEnumerable.GetEnumerator"]
    row, = [i for i in range(1, image.counts[25] + 1)
            if image.row(25, i)[1] == (int(open_token[2:], 16) << 1)]
    start, stride, widths = image.tables[25]
    pos = start + (row - 1) * stride + widths[0]
    data = bytearray(image.data)
    data[pos:pos + widths[1]] = (other << 1).to_bytes(widths[1], "little")
    yield "bad-open", data, "Direct", 3
    # A generic method forwarder must carry !!0, never a declaring type's !0.
    index, = {image.row(43, i)[1] for i in range(1, image.counts[43] + 1)
              if image.blob(image.row(43, i)[1]) == bytes.fromhex("0a011e00")}
    pos = image.streams["#Blob"][0] + index + 3
    data = bytearray(image.data)
    require(data[pos] == 0x1e, "bad MethodSpec layout")
    data[pos] = 0x13
    yield "bad-forward", data, "Forward", 3
    # The GetEnumerator MemberRef's owner must use the method scope (!!0).
    # Substituting !0 here is invalid even though the return signature uses it.
    owners = [image.row(10, i)[0] for i in range(1, image.counts[10] + 1)
              if image.string(image.row(10, i)[1]) == "GetEnumerator" and image.row(10, i)[0] & 7 == 4]
    index, = [image.row(27, owner >> 3)[0] for owner in owners
              if image.blob(image.row(27, owner >> 3)[0]).endswith(b"\x01\x1e\x00")]
    blob = image.blob(index)
    pos = image.streams["#Blob"][0] + index + len(blob) - 1
    data = bytearray(image.data)
    require(len(blob) < 128 and data[pos] == 0x1e, "wrong interface signature")
    data[pos] = 0x13
    yield "bad-get-enumerator", data, "Open", 3
    # Another valid Int32 Environment service cannot stand in for thread identity.
    index, = [image.row(10, i)[1] for i in range(1, image.counts[10] + 1)
              if image.string(image.row(10, i)[1]) == "get_CurrentManagedThreadId"]
    pos = image.streams["#Strings"][0] + index
    data = bytearray(image.data)
    changed = b"get_TickCount\0"
    data[pos:pos + len(changed)] = changed
    yield "bad-service", data, "Restart", 5


def verify(hosts, runtime, out, cache=None):
    out.mkdir(parents=True)
    fx = [runtime / name for name in IMAGES]
    require(all(digest(f) == IMAGES[f.name] for f in fx), "wrong framework build")
    caller, dependencies, roots, oracle, metadata = reference(cache or out, out, None)
    images = []
    try:
        for path in (caller, *dependencies):
            images.append(Image(path, digest(path)))
        app, *sources = images
        labels = {image.sha: mapping(image, metadata) for image in sources}
        for label, libs in (("forward", dependencies), ("reverse", dependencies[::-1])):
            data = capture(hosts, fx + libs, caller, out, label, NAMES, oracle, 0)
            audit(data, app, sources, roots, labels)
        for suffix in ("managed.tsv", "dispatch.tsv"):
            require((out / ("forward." + suffix)).read_bytes() == (out / ("reverse." + suffix)).read_bytes(),
                    "binding or execution depends on image order")
        capture(hosts, fx + dependencies[:1], caller, out, "missing", ("Cross",), oracle, 5)
        for label, data, case, status in corrupt(sources[0], labels[sources[0].sha]):
            path = out / label / dependencies[0].name
            path.parent.mkdir()
            path.write_bytes(data)
            capture(hosts, fx + [path, dependencies[1]], caller, out, label, (case,), oracle, status)
    finally:
        for image in images:
            image.close()
    print("PASS repeated and overlapping enumeration, explicit forwarding and both image orders")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out", "cache"):
        parser.add_argument("--" + key, type=Path, required=key != "cache")
    verify(**{key: value.resolve() if value else None for key, value in vars(parser.parse_args()).items()})
