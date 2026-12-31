"""Build and cross-check the Windows .NET oracle for array failure behavior."""
from pathlib import Path
import json
import shutil
import subprocess
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "coverage/csharp"))
from reference import FX, MODES, SDK, digest, require, write

# Each input is paired with an independently specified exception and parameter.
CASES = {
    "CUSTOM": [(0, 1, None)],
    "CUSTOM_CAST": [(0, 1, None)],
    "START": [(i, 2, "startIndex") for i in (-1, 4, 2147483647)],
    "COUNT": [(i, 2, "count") for i in (-1, 3, 2147483647)],
    "COVARIANT": [(2, 3, None)],
    "PARTIAL": [(2, 4, None)],
    "RELIABLE": [(2, 3, None)],
    "MISMATCH": [(0, 3, None)],
    "COPY_START": [(-1, 2, "sourceIndex")],
    "COPY_DESTINATION": [(-1, 2, "destinationIndex"), (3, 5, "destinationArray")],
    "COPY_LENGTH": [(-1, 2, "length"), (4, 5, "sourceArray")],
}
TYPES = {
    1: ("Faults.Cases+Notice", 0x80131500),
    2: ("System.ArgumentOutOfRangeException", 0x80131502),
    3: ("System.ArrayTypeMismatchException", 0x80131503),
    4: ("System.InvalidCastException", 0x80004002),
    5: ("System.ArgumentException", 0x80070057),
}
DEPTH = 7
CELLS = 5
ORDER = 1234567
FOLLOW_UP = 29
MAX_UNITS = 4096


def run(folder, label, command):
    with (folder / (label + ".out")).open("xb") as out, (folder / (label + ".err")).open("xb") as err:
        result = subprocess.run(command, cwd=folder, stdout=out, stderr=err, timeout=90)
    write(folder / (label + ".json"), dict(command=list(map(str, command)), exit_code=result.returncode))
    result.check_returncode()


def build_reference(root, observer):
    dotnet = Path(shutil.which("dotnet")).resolve()
    csc = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    pack = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    runtime, console = (pack / f"System.{name}.dll" for name in ("Runtime", "Console"))
    files = (dotnet, csc, runtime, console)
    if observer == "snapshot":
        files += (pack / "System.Memory.dll",)
    inputs = {str(p): digest(p) for p in files}
    for mode in MODES:
        for case, tests in CASES.items():
            folder = root / mode / case
            folder.mkdir(parents=True)
            for name in ("Cases.cs", "Oracle.cs"):
                shutil.copyfile(HERE / name, folder / name)
            common = [dotnet, csc, "/nologo", "/nostdlib", "/noconfig", "/warnaserror+",
                      "/langversion:14", "/deterministic+", f"/r:{runtime}",
                      "/optimize+" if mode == "Release" else "/optimize-"]
            if observer == "snapshot":
                common.extend(["/define:SNAPSHOT", f"/r:{pack / 'System.Memory.dll'}"])
            run(folder, "library", [*common, "/target:library", f"/define:{case}", "/out:Cases.dll", "Cases.cs"])
            run(folder, "oracle", [*common, "/target:exe", "/r:Cases.dll", f"/r:{console}",
                                   "/out:Oracle.dll", "Oracle.cs"])
            framework = dict(name="Microsoft.NETCore.App", version=FX)
            write(folder / "Oracle.runtimeconfig.json",
                  dict(runtimeOptions=dict(tfm="net10.0", framework=framework, rollForward="Disable")))
            arguments = [str(t[0]) for t in tests]
            run(folder, "reference", [dotnet, "Oracle.dll", *arguments, *arguments])
    require(inputs == {str(p): digest(p) for p in files}, "Changed reference toolchain")
    write(root / "toolchain.json", inputs)


def units(text):
    if text == "-":
        return None
    require(len(text) % 4 == 0 and len(text) <= MAX_UNITS * 4, "Bad UTF-16 length")
    require(all(c in "0123456789ABCDEF" for c in text), "Malformed UTF-16 units")
    return [int(text[i:i + 4], 16) for i in range(0, len(text), 4)]


def expected(case, test, line):
    argument, type_code, name = test
    value, order, exception, code, status, parameter, message, state, after = line.split("\t")
    require(int(value) == argument and int(order) == ORDER and int(after) == ORDER + FOLLOW_UP, case)
    actual = int(code)
    require(type_code == actual and -(2**31) <= int(status) < 0, case)
    require((exception, int(status) & 0xFFFFFFFF) == TYPES[actual], case)
    param, text = units(parameter), units(message)
    require(param == (list(map(ord, name)) if name else None), case)
    require(text and (type_code != 1 or text == [88, 0, 0x4E2D, 0xD800, 33, 0xDC00]), case)
    slots = list(map(int, state.split(",")))
    before = [1, 2, 3, 4, 5]
    after_write = [1, 2, 1, 4, 5] if case in ("CUSTOM", "CUSTOM_CAST", "PARTIAL") else before
    require(slots == before + after_write * (DEPTH - 1), f"Unexpected writes in {case}")
    return dict(input=argument, order=int(order), type_code=actual, exception=exception,
                argument_exception=int(type_code in (2, 5)), hresult=int(status), parameter=param, message=text,
                slots=slots, follow_up=int(after))


def inspect(root, observer):
    names = ("Cases.cs", "Oracle.cs")
    contents = {name: digest(HERE / name) for name in names}
    images, events, cultures = {}, {}, set()
    for mode in MODES:
        for case, tests in CASES.items():
            folder = root / mode / case
            require({name: digest(folder / name) for name in names} == contents, "Source mismatch")
            command = json.loads((folder / "library.json").read_text(encoding="utf-8"))
            args = command["command"]
            symbols = [item for item in args if item.startswith("/define:")]
            wanted = ["/define:SNAPSHOT"] if observer == "snapshot" else []
            optimize = "/optimize+" if mode == "Release" else "/optimize-"
            require(command["exit_code"] == 0 and symbols == wanted + ["/define:" + case], "Wrong operation")
            require(optimize in args and "/langversion:14" in args, "Wrong build mode")
            require(any(arg.endswith("System.Memory.dll") for arg in args) == bool(wanted), "Wrong observer")
            lines = (folder / "reference.out").read_text(encoding="utf-8").splitlines()
            runtime, culture, ui = lines[0].split("\t")
            require(runtime == FX, "Unexpected runtime")
            cultures.add((culture, ui))
            records = [expected(case, test, line) for test, line in zip(tests * 2, lines[1:], strict=True)]
            n = len(tests)
            require(records[:n] == records[n:], "Unstable reference")
            require(events.setdefault(case, records[:n]) == records[:n], "Optimization drift")
            label = f"{mode}/{case}"
            images[label] = {name: digest(folder / name) for name in
                             ("Cases.dll", "Oracle.dll", "Oracle.runtimeconfig.json", "reference.out")}
    require(len(cultures) == 1, "Mixed cultures")
    require(len({i["Cases.dll"] for i in images.values()}) == len(images), "Duplicate input")
    culture, ui = cultures.pop()
    return dict(observer=observer, executor="Microsoft .NET", runtime=FX, sdk=SDK, target="win-x64", culture=culture,
                ui_culture=ui, sources=contents, toolchain=digest(root / "toolchain.json"),
                images=images, events=events)


def oracle(root, reuse, observer):
    if not reuse:
        build_reference(root, observer)
    data = inspect(root, observer)
    path = root / "reference.json"
    if reuse:
        require(json.loads(path.read_text(encoding="utf-8")) == data, "Altered reference")
    else:
        write(path, data)
    return data
