"""A public Message getter can commit state and throw before the observer sees text."""
import argparse
from collections import Counter
from pathlib import Path
import shutil
import subprocess
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "coverage/csharp"))
from observe import FRAMEWORK, build, compare
from reference import FX, MODES, SDK, digest, require, write

MEMORY = "5bbec55d9b01c664055180840b651b1b1f01c15f7f45ee84192b95a09f2c355b"
FAULT = 0x80131500 - (1 << 32)


def invoke(folder, label, cmd, data=None):
    if data is not None:
        (folder / (label + ".in")).write_bytes(data)
    result = subprocess.run(cmd, cwd=folder, input=data, capture_output=True, timeout=120)
    (folder / (label + ".out")).write_bytes(result.stdout)
    (folder / (label + ".err")).write_bytes(result.stderr)
    write(folder / (label + ".json"), dict(command=list(map(str, cmd)), status=result.returncode))
    result.check_returncode()
    require(not result.stderr, "Unexpected stderr")
    return result.stdout.decode("utf-8").splitlines()


def reference(folder, dotnet, profile, mode):
    folder.mkdir(parents=True)
    csc = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    pack = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    common = [dotnet, csc, "/nologo", "/nostdlib", "/noconfig", "/warnaserror+", "/langversion:14",
              "/deterministic+", "/optimize+" if mode == "Release" else "/optimize-",
              f"/r:{pack / 'System.Runtime.dll'}"]
    for name in ("Probe.cs", "Oracle.cs"):
        shutil.copyfile(HERE / name, folder / name)
    if profile == "snapshot":
        common.extend(["/define:SNAPSHOT", f"/r:{pack / 'System.Memory.dll'}"])
    invoke(folder, "compile", [*common, "/target:library", "/out:Probe.dll", "Probe.cs"])
    invoke(folder, "link", [*common, "/target:exe", "/out:Oracle.dll", f"/r:{pack / 'System.Console.dll'}",
                            "/r:Probe.dll", "Oracle.cs"])
    framework = dict(name="Microsoft.NETCore.App", version=FX)
    runtime = dict(tfm="net10.0", rollForward="Disable", framework=framework)
    write(folder / "Oracle.runtimeconfig.json", dict(runtimeOptions=runtime))
    observations = {}
    cultures = set()
    for value in (0, 1):
        args = [dotnet, "Oracle.dll", str(value)]
        normal = invoke(folder, f"input-{value}", args)
        control = invoke(folder, f"early-{value}", [*args, "early"])
        runtime_name, data, ui = normal[0].split("\t")
        require(runtime_name == FX, "Wrong runtime")
        cultures.add((data, ui))
        expected = [normal[0], f"Begin\t{value}\t0"]
        changed = expected.copy()
        for n in range(2):
            error = value == 1 and n == 0
            first, second = [65, 0, 0xD800], [66, 67, 0xDC00, 0]
            units = first if n == 0 else second
            state = 110 * (n + 1) + value
            expected.extend([f"Read\t-\t{-1 if error else len(units)}", f"State\t-\t{state}",
                             f"Code\t-\t{FAULT if error else 0}"])
            changed.extend(["Read\t-\t4", f"State\t-\t{110 * (n + 1) + 100}", "Code\t-\t0"])
            if profile == "snapshot":
                if not error:
                    expected.extend(f"Unit\t{i}\t{unit}" for i, unit in enumerate(units))
                changed.extend(f"Unit\t{i}\t{unit}" for i, unit in enumerate(second))
            text = "-" if error else "".join(f"{unit:04X}" for unit in units)
            expected.append(f"Stored\t{n}\t{text}")
            changed.append(f"Stored\t{n}\t00420043DC000000")
        expected.append(f"State\t-\t{220 + value}")
        changed.append("State\t-\t320")
        require(normal == expected and normal != control and control == changed, "Wrong oracle or missed side effect")
        observations[value] = [row.split("\t") for row in normal[1:] if not row.startswith("Stored\t")]
    require(len(cultures) == 1, "Mixed reference cultures")
    data, ui = cultures.pop()
    sources = {name: digest(folder / name) for name in ("Probe.cs", "Oracle.cs", "Oracle.dll", "Probe.dll",
                                                         "Oracle.runtimeconfig.json")}
    return dict(executor="Microsoft .NET", runtime=FX, sdk=SDK, culture=data, ui_culture=ui,
                observations=observations, image=sources["Probe.dll"], sources=sources)


def exercise(folder, prefix, profile, mode, runtime, root, refs):
    host = build(folder, prefix, mode, True)
    framework = dict(FRAMEWORK)
    if profile == "snapshot":
        framework["System.Memory.dll"] = MEMORY
        shutil.copyfile(runtime / "System.Memory.dll", folder / "System.Memory.dll")
    require(all(digest(folder / name) == sha for name, sha in framework.items()), "Framework changed")
    results = []
    for managed, ref in refs.items():
        image = folder / (managed + ".dll")
        shutil.copyfile(root / managed / "Probe.dll", image)
        require(digest(image) == ref["image"], "DLL changed")
        for value, calls in ref["observations"].items():
            data = "".join(f"Lazy.Probe {name} {arg}\n" for name, arg, result in calls)
            label = f"{managed}-{value}"
            raw = invoke(folder, label, [host, image.name, *framework], data.encode("ascii"))
            recorded = []
            for (name, arg, result), line in zip(calls, raw, strict=True):
                request = dict(entry="Lazy.Probe::" + name, argument=None if arg == "-" else int(arg),
                               expected=int(result))
                event = compare(request, line)
                if not event["code"]:
                    require(event["operation"] == "invoke" and line.split("\t")[5:] == ["0"] * 8 + ["", ""],
                            "Unexpected success fields")
                recorded.append(dict(request=request, **event))
            failed = next((entry for entry in recorded if entry["verdict"] != "match"), None)
            results.append(dict(executor="NovaCLR", backend="interpreter", configuration=mode,
                                optimization=managed, image=digest(image), input=value, events=recorded,
                                stream=digest(folder / (label + ".out")), failed=failed))
        require(digest(image) == ref["image"], "Input changed after execution")
    require(all(digest(folder / name) == sha for name, sha in framework.items()), "Framework changed")
    write(folder / "events.json", results)
    return results


def run():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--debug", type=Path, required=True)
    parser.add_argument("--release", type=Path, required=True)
    args = parser.parse_args()
    out = args.output.resolve()
    out.mkdir(parents=True)
    prefixes = {mode: getattr(args, mode.lower()).resolve() for mode in MODES}
    require(len({digest(path / "lib/novaclr.lib") for path in prefixes.values()}) == 2, "Repeated library")
    dotnet = Path(shutil.which("dotnet")).resolve()
    runtime = dotnet.parent / "shared/Microsoft.NETCore.App" / FX
    tools = [dotnet, dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"]
    pack = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    tools.extend(pack / f"System.{name}.dll" for name in ("Runtime", "Console", "Memory"))
    tools.extend(HERE / name for name in ("Probe.cs", "Oracle.cs", "run.py"))
    pins = {str(p): digest(p) for p in tools}
    summary = {}
    cultures = set()
    ok = True
    for profile in ("trio", "snapshot"):
        folder = out / profile
        root = folder / "reference"
        refs = {mode: reference(root / mode, dotnet, profile, mode) for mode in MODES}
        require(refs["Debug"]["observations"] == refs["Release"]["observations"], "Optimization drift")
        cultures.update((ref["culture"], ref["ui_culture"]) for ref in refs.values())
        require(len(cultures) == 1, "Default culture drift")
        write(root / "reference.json", refs)
        summary[profile] = dict(reference=digest(root / "reference.json"))
        equality = None
        for mode in MODES:
            records = exercise(folder / mode, prefixes[mode], profile, mode, runtime, root, refs)
            comparable = [{k: v for k, v in row.items() if k != "configuration"} for row in records]
            if equality is not None:
                require(equality == comparable, "Native drift")
            equality = comparable
            failures = [entry["failed"] for entry in records if entry["failed"]]
            counts = Counter(entry["diagnostic"] or "value mismatch" for entry in failures)
            calls = sum(len(row["events"]) for row in records)
            hits = len(records) - len(failures)
            summary[profile][mode] = dict(hits=hits, total=len(records), calls=calls, failures=dict(counts),
                                          build=digest(folder / mode / "build.json"),
                                          rows=digest(folder / mode / "events.json"))
            print(profile, mode, hits, "of", len(records), calls, "calls", counts, flush=True)
            ok &= not failures
    require(pins == {str(p): digest(p) for p in tools}, "Toolchain or source drift")
    write(out / "summary.json", dict(passed=ok, target="win-x64", inputs=pins, results=summary))
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(run())
