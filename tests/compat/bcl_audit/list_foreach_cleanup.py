"""Exercise real C# foreach, including early disposal of imported iterators."""
import argparse
from collections import Counter
from pathlib import Path
import re
import subprocess

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import parse_events
from joint_pe import Image
from list_range_images import capture, project
from list_yield_cleanup import CALLER, SINGLE, NESTED, targets, metadata_check, mutations
from migration import require

CASES = {
    "Complete": ("Single", 0, ""),
    "Break": ("Nested", 0, "break;"),
    "Throw": ("Nested", 3, ""),
    "Close": ("Single", 4, "break;"),
    "Replace": ("Nested", 5, ""),
    "Consumer": ("Nested", 0, "throw new ArgumentException();"),
    "EarlyReturn": ("Nested", 4, "return -11;"),
    "AsInterface": ("Single", 0, "break;"),
}
EXTRA = r"""
    public static int Both(int x) {
        var a = new Single(x, 0);
        var b = new Nested(~x, 0);
        int code = 0;
        foreach (var i in a) {
            foreach (var j in b) {
                GC.Collect();
                code = code * 397 + i + j * 11;
                break;
            }
            if (i != x) break;
        }
        GC.Collect();
        return code * 73 + a.History() + 17 * b.History();
    }
    public static int Direct(int x) {
        int value = 0;
        foreach (var item in new Nested(x, 0)) {
            GC.Collect();
            value = value * 37 + item;
        }
        return value;
    }
"""
NAMES = (*CASES, "Both", "Direct")


def program():
    source = CALLER.split("    CASES")[0].replace("using System.Linq;\n", "")
    for name, (kind, mode, action) in CASES.items():
        item = "(IEnumerable<int>)values" if name == "AsInterface" else "values"
        source += f"""    public static int {name}(int x) {{
        var values = new {kind}(x, {mode});
        int code = 0;
        try {{
            foreach (var value in {item}) {{
                GC.Collect();
                code = code * 31 + value;
                {action}
            }}
        }}
        catch (ArgumentException) {{ code = code * 73 + 13; }}
        catch (InvalidOperationException) {{ code = code * 73 + 23; }}
        GC.Collect();
        return code * 397 + values.History();
    }}
"""
    main = "    public static void Main()" + CALLER.split("    public static void Main()")[1]
    values = 'string.Join("\\t", Array.ConvertAll(inputs, run)));\n'
    main = main[:main.index("string.Join")] + values + main[main.index("        }\n        foreach (var source"):]
    return source + EXTRA + main.replace("METHODS", ", ".join(NAMES))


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


# The letters are actual interface dispatches. Lowercase means the method
# unwound. The two assemblies use the same namespace and nested type name.
ROUTES = {
    "Complete": ((0, "OMCMCMCMD"),),
    "Break": ((1, "OMCD"),),
    "Throw": ((1, "OMCmD"),),
    "Close": ((0, "OMCd"),),
    "Replace": ((1, "OMCmD"),),
    "Consumer": ((1, "OMCD"),),
    "EarlyReturn": ((1, "OMCd"),),
    "AsInterface": ((0, "OMCD"),),
    "Both": ((0, "OMC"), (1, "OMCD"), (0, "MC"), (1, "OMCD"), (0, "D")),
    "Direct": ((1, "OMCMCMCMD"),),
}
COLLECTIONS = (7, 5, 5, 4, 5, 5, 5, 4, 11, 7)


def audit(data, app, libs, roots, slots):
    dispatch, managed, _ = data
    require(not any(r[-1].startswith("callback") for r in managed), "unexpected framework callback")
    expected = []
    for name, parts in ROUTES.items():
        for _ in INPUTS:
            for index, path in parts:
                image = libs[index]
                for op in path:
                    key = op.upper()
                    expected.append(("Entry::" + name, roots[name], image.sha, *slots[image.sha][key],
                                     "return" if op == key else "unwind"))
    actual = []
    helpers = 0
    images = {lib.sha: lib for lib in libs}
    for frame in parse_events(managed):
        row = frame.row
        require(row[1] == app.sha and row[5] in images, "wrong direct caller or target image")
        image = images[row[5]]
        method = image.method(row[6])
        require(method.full_name == row[7] and method.ordinary_il(), "wrong MethodDef")
        opcode, reference = app.site(*row[2:5])
        if method.name in (".ctor", "History"):
            require(reference[0] == method.name and frame.outcome == "return", "bad source preparation")
            continue
        require(opcode.startswith("28" if row[0] == "Entry::Direct" and method.name == "GetEnumerator"
                                  else "6f"), "wrong concrete or virtual call")
        require(reference[0] == method.name.split(".")[-1], "mismatched method name")
        actual.append((row[0], row[2], *row[5:8], frame.outcome))
        for event in frame.events():
            edge = event.row
            if event.event == "enter" and edge[1] == image.sha:
                image.site(*edge[2:5])
                require(edge[5] == image.sha and edge[4] == edge[6] and
                        image.method(edge[6]).full_name == edge[7], "wrong nested iterator call")
                helpers += int(edge[7].split("::")[1].startswith("<>m__Finally"))
    require(actual == expected, "unexpected application foreach order or outcome")
    gc = Counter(r[4] for r in dispatch if r[2:4] == ["10079", "00000000"])
    require(gc == Counter({"Entry::" + n: k * len(INPUTS) for n, k in zip(NAMES, COLLECTIONS, strict=True)}),
            "wrong explicit collection count")
    per_input = sum((index + 1) * code.upper().count("D") for parts in ROUTES.values() for index, code in parts)
    require(helpers == per_input * len(INPUTS), "missing or repeated cleanup")
    print(f"iterator calls={len(actual)} cleanup={helpers} explicit collections={sum(gc.values())}")


def verify(hosts, runtime, out, cache=None, libs=None):
    out.mkdir(parents=True)
    fx = [runtime / name for name in IMAGES]
    require(all(digest(f) == IMAGES[f.name] for f in fx), "wrong framework build")
    caller, dependencies, roots, oracle, metadata = reference(cache or out, out, libs)
    images = []
    try:
        for path in [caller, *dependencies]:
            images.append(Image(path, digest(path)))
        app, *sources = images
        slots = targets(sources, metadata)
        for i, image in enumerate(sources):
            metadata_check(image, slots[image.sha], metadata, i)
        data = capture(hosts, fx + dependencies, caller, out, "foreach", NAMES, oracle, 0)
        audit(data, app, sources, roots, slots)
        capture(hosts, fx + dependencies[:1], caller, out, "missing", ("Break",), oracle, 5)
        _, broken, status = next(case for case in mutations(sources[0], slots[sources[0].sha])
                                 if case[0] == "readonly")
        changed = out / dependencies[0].name
        changed.write_bytes(broken)
        capture(hosts, fx + [changed, dependencies[1]], caller, out, "readonly", ("Complete",), oracle, status)
    finally:
        for image in images:
            image.close()
    print("PASS direct and interface foreach, cleanup on break, return and exception")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out", "cache", "libs"):
        parser.add_argument("--" + key, type=Path, required=key in ("hosts", "runtime", "out"))
    verify(**{key: value.resolve() if value else None for key, value in vars(parser.parse_args()).items()})
