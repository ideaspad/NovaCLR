"""Exercise external generic iterator MethodSpecs, filters and nested finally clauses."""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import parse_events
from joint_pe import Image
from list_range_images import capture, project
from list_range_linked import SLOTS
from list_yield_cleanup import metadata_check
from migration import require

LIBRARY = r"""
using System;
using System.Collections.Generic;
namespace Shared;

public sealed class Items {
    int history;
    public Items(int seed) { history = seed; }
    public int History() => history;
    public IEnumerator<T> Read<T>(T first, T second, int mode) {
        try {
            try {
                try {
                    history = history * 10 + 1;
                    yield return first;
                    if (mode == 1 || mode == 2 || mode == 3) throw new ArgumentException();
                    history = history * 10 + 2;
                    yield return second;
                } finally {
                    GC.Collect();
                    history = history * 10 + 3;
                    if (mode == 2 || mode == 3 || mode == 4) throw new InvalidOperationException();
                }
            } finally {
                GC.Collect();
                history = history * 10 + 4;
                if (mode == 3) throw new NullReferenceException();
            }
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
    "Complete": ("Left", 0, ""),
    "Break": ("Right", 0, "break;"),
    "Consumer": ("Left", 0, "throw new ArgumentException();"),
    "Move": ("Right", 1, ""),
    "FilterThrows": ("Left", 1, ""),
    "Replace": ("Left", 2, ""),
    "Outer": ("Right", 3, ""),
    "Leave": ("Left", 4, "return -13;"),
}
NAMES = (*CASES, "Both")


def program():
    source = r"""
extern alias L;
extern alias R;
using System;
using System.Collections.Generic;
using System.Reflection;
using Left = L::Shared.Items;
using Right = R::Shared.Items;
public static class Entry {
    static bool Reject(int value) {
        GC.Collect();
        if (value == 1) throw new InvalidOperationException();
        return true;
    }
"""
    for name, (kind, mode, action) in CASES.items():
        predicate = "Reject(values.History())" if name == "FilterThrows" else "values.History() == 1"
        source += f"""    public static int {name}(int x) {{
        var values = new {kind}(0);
        int code = 0;
        try {{
            using var cursor = values.Read<int>(x, ~x, {mode});
            while (cursor.MoveNext()) {{
                GC.Collect();
                code = code * 31 + cursor.Current;
                {action}
            }}
        }}
        catch (ArgumentException) when ({predicate}) {{ code = code * 73 + 11; }}
        catch (ArgumentException) {{ code = code * 73 + 13; }}
        catch (InvalidOperationException) when (values.History() == 13) {{ code = code * 73 + 17; }}
        catch (InvalidOperationException) {{ code = code * 73 + 19; }}
        catch (NullReferenceException) {{ code = code * 73 + 23; }}
        GC.Collect();
        return code * 397 + values.History();
    }}
"""
    return source + r"""
    public static int Both(int x) {
        var left = new Left(0);
        var right = new Right(0);
        int code = 0;
        try {
            using var first = left.Read<int>(x, ~x, 0);
            if (first.MoveNext()) {
                using var second = right.Read<int>(~x, x, 4);
                if (second.MoveNext()) {
                    GC.Collect();
                    code = first.Current * 31 + second.Current;
                    throw new ArgumentException();
                }
            }
        }
        catch (ArgumentException) { code += 7; }
        catch (InvalidOperationException) when (left.History() == 1 && right.History() == 13) { code += 13; }
        catch (InvalidOperationException) { code += 17; }
        GC.Collect();
        return code * 397 + left.History() * 71 + right.History();
    }
    public static void Main() {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var run in new Converter<int,int>[] { METHODS }) {
            Console.WriteLine($"Entry\t{run.Method.Name}\t{run.Method.MetadataToken:X8}\t" +
                string.Join("\t", Array.ConvertAll(inputs, run)));
        }
        foreach (var cursor in new [] { new Left(0).Read<int>(1, 2, 0), new Right(0).Read<int>(1, 2, 0) }) {
            var b = cursor.GetType();
            var a = b.DeclaringType;
            if (!b.IsSealed || !b.IsConstructedGenericType || b.ContainsGenericParameters) throw new Exception();
            foreach (var contract in new[] {typeof(IEnumerator<int>), typeof(System.Collections.IEnumerator),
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


# S and K are the source and iterator constructors, F is the generic
# factory, M/C/D are interface calls and H is the externally observed history.
# Digits are the nested finally helpers. A leading ! denotes an unwind.
PATHS = {
    "Complete": "S F K M C M C M 3 2 1 D H",
    "Break": "S F K M C D 3 2 1 H",
    "Consumer": "S F K M C H D 3 2 1 H",
    "Move": "S F K M C M H D 3 2 1 !M D H",
    "FilterThrows": "S F K M C M H D 3 2 1 !M D H",
    "Replace": "S F K M C M H D 3 H !3 2 1 !D !M D H",
    "Outer": "S F K M C M H D 3 H !3 2 !2 1 !D !M D H",
    "Leave": "S F K M C D 3 H !3 2 1 !D H",
    "Both": "LS RS LF LK LM RF RK RM LC RC RD R3 LH RH R!3 R2 R1 R!D LD L3 L2 L1 LH RH",
}


def mapping(image, metadata):
    slots = {}
    for row in metadata:
        fields = row.split("\t")
        if fields[:2] != ["slot", image.assembly]:
            continue
        _, _, owner, name, declaration, implementation, token, flags, il = fields
        key, = [k for k in "MCD" if SLOTS[k][3:5] == (declaration, name)]
        method = image.method(token)
        require(key not in slots and method.ordinary_il() and
                owner.startswith(method.owner + "[[System.Int32, ") and
                (method.name, method.flags, method.code) == (implementation, int(flags, 16), bytes.fromhex(il)),
                "iterator slot differs from the physical image")
        slots[key] = token, method.full_name
    require(set(slots) == set("MCD"), "missing enumerator slot")
    helpers = metadata_check(image, slots, metadata, 2)
    labels = {token: k for k, (token, _) in slots.items()}
    labels.update({token: name[-1] for name, token in helpers.items()})
    iterator = image.method(slots["M"][0]).owner
    for rid in range(1, image.counts[6] + 1):
        token = f"06{rid:06X}"
        method = image.method(token)
        if method.owner == "Shared.Items":
            labels[token] = {".ctor": "S", "Read": "F", "History": "H"}[method.name]
        elif method.owner == iterator and method.name == ".ctor":
            labels[token] = "K"
    require(sorted(labels.values()) == sorted("SFKMCDH123"), "incomplete fixture")
    return labels


def audit(data, app, libs, roots, labels):
    dispatch, managed, _ = data
    # Validate nested transitions, including filter suspension and resumption.
    list(parse_events(managed))
    images = {lib.sha: lib for lib in libs}
    observed = {name: [] for name in NAMES}
    for row in managed:
        case, source, caller, offset, operand, target, token, fullname, event = row
        name = case.removeprefix("Entry::")
        require(target in images and source in (app.sha, target), "wrong assembly")
        method = images[target].method(token)
        require(method.full_name == fullname and method.ordinary_il(), "wrong target MethodDef")
        key = labels[target][token]
        if event not in ("enter", "unwind"):
            continue
        if event == "enter":
            sender = app if source == app.sha else images[target]
            op, (member, _, args) = sender.site(caller, offset, operand)
            if sender is app:
                require(caller == roots[name] and key in "SFMCDH", "invalid caller")
                require(member in (method.name, method.name.split(".")[-1]), "wrong interface resolution")
            else:
                require(member == method.name and key in "KD123", "unexpected private call")
            require((op[:2] == "73") if key in "SK" else op[:2] in ("28", "6f"), "bad call opcode")
            require(args == ("0a0108" if key == "F" else ""), "unexpected MethodSpec argument")
        prefix = images[target].assembly[0]
        observed[name].append(prefix + ("!" if event == "unwind" else "") + key)
    for name, path in PATHS.items():
        prefix = "" if name == "Both" else CASES[name][0][0]
        expected = [prefix + key for key in path.split()] * len(INPUTS)
        require(observed[name] == expected, "wrong iteration, filter or cleanup order in " + name)
    gc = Counter(r[4] for r in dispatch if r[2:4] == ["10079", "00000000"])
    require(gc == Counter({"Entry::" + name: len(INPUTS) * count
                           for name, count in zip(NAMES, (6, 5, 5, 5, 6, 5, 5, 5, 8), strict=True)}),
            "wrong number of explicit collections")
    print(f"factories={sum(row.endswith('F') for events in observed.values() for row in events)} "
          f"cleanup={sum(row[-1].isdigit() and '!' not in row for events in observed.values() for row in events)} "
          f"collections={sum(gc.values())}")


def corrupt(image):
    # The outer factory's constructed type must use !!0, not the enclosing
    # class's !0. Alter the actual TypeSpec without moving any row or offset.
    offsets = []
    for rid in range(1, image.counts[27] + 1):
        index, = image.row(27, rid)
        blob = image.blob(index)
        if blob.startswith(b"\x15\x12") and blob.endswith(b"\x01\x1e\x00"):
            require(len(blob) < 128, "unexpected compressed width")
            offsets.append(image.streams["#Blob"][0] + index + len(blob) - 1)
    pos, = offsets
    broken = bytearray(image.data)
    require(broken[pos] == 0x1e, "wrong factory type slot")
    broken[pos] = 0x13
    yield "scope", broken
    # The source field remains writable in the constructor. Its iterator
    # must not acquire permission to write it through a private capture.
    broken = bytearray(image.data)
    pos, _, _ = image.tables[4]
    require(image.row(4, 1)[0] == 1 and image.string(image.row(4, 1)[1]) == "history", "wrong source field")
    broken[pos] |= 0x20
    yield "readonly", broken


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
        capture(hosts, fx + dependencies[:1], caller, out, "missing", ("Both",), oracle, 5)
        for label, broken in corrupt(sources[0]):
            path = out / label / dependencies[0].name
            path.parent.mkdir()
            path.write_bytes(broken)
            capture(hosts, fx + [path, dependencies[1]], caller, out, label, ("Complete",), oracle, 3)
    finally:
        for image in images:
            image.close()
    print("PASS generic iterator closure, two image orders, nested cleanup and filters")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out", "cache"):
        parser.add_argument("--" + key, type=Path, required=key != "cache")
    verify(**{key: value.resolve() if value else None for key, value in vars(parser.parse_args()).items()})
