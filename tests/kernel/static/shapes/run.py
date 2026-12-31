"""Compare two user DLLs in an installed interpreter, both mixed directions and full selection."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import csv
import hashlib
from pathlib import Path
import shutil
import subprocess
import sys

HERE = Path(__file__).resolve().parent
KERNEL = HERE.parents[1]
sys.path.insert(0, str(KERNEL / "coverage/csharp"))
from observe import FRAMEWORK
from reference import FX, MODES, SDK, digest, require, write

ARGUMENTS = (-8, 0, 11, -(2**31), 2**31 - 1)
ENTRIES = ("Fields", "Spread", "Closed", "Nested", "Recovery", "Handles", "Filtered", "Protected", "Cleanup")
PROGRAM = ("Consumer.dll", "Supplier.dll", "System.Private.CoreLib.dll", "System.Runtime.dll")
SELECTIONS = ("root", "callees", "all")


def run(folder, label, args, cwd=None):
    cwd = cwd or folder
    stdout, stderr = (folder / (label + ext) for ext in (".out", ".err"))
    with stdout.open("xb") as out, stderr.open("xb") as err:
        result = subprocess.run(args, cwd=cwd, stdout=out, stderr=err, timeout=150)
    write(folder / (label + ".json"), dict(command=list(map(str, args)), cwd=str(cwd),
                                                exit_code=result.returncode))
    require(result.returncode == 0, f"{label} failed ({result.returncode}) in {folder}")
    return stdout.read_text(encoding="utf-8").splitlines()


def build_inputs(root, mode, dotnet):
    folder = root / mode
    folder.mkdir()
    pack = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    csc = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    options = [dotnet, csc, "-nologo", "-noconfig", "-nostdlib+", "-unsafe+", "-langversion:14",
               "-deterministic+", "-warnaserror+", "-optimize" + ("+" if mode == "Release" else "-"),
               "-r:" + str(pack / "System.Runtime.dll")]
    for name in ("WriteConsumer.cs", "WriteSupplier.cs"):
        shutil.copyfile(KERNEL / "il" / name, folder / name)
    for name in ("Delivery.cs", "Warehouse.cs", "Oracle.cs"):
        shutil.copyfile(HERE / name, folder / name)
    run(folder, "supplier", options + ["-target:library", "-define:REFERENCE", "-out:Supplier.dll",
                                       "WriteSupplier.cs", "Warehouse.cs"])
    run(folder, "consumer", options + ["-target:library", "-r:Supplier.dll", "-out:Consumer.dll",
                                       "WriteConsumer.cs", "Delivery.cs"])
    run(folder, "oracle", options + ["-target:exe", "-r:Consumer.dll", "-r:Supplier.dll",
                                     "-r:" + str(pack / "System.Console.dll"), "-out:Oracle.dll", "Oracle.cs"])
    fx = dict(name="Microsoft.NETCore.App", version=FX)
    write(folder / "Oracle.runtimeconfig.json",
          dict(runtimeOptions=dict(tfm="net10.0", framework=fx, rollForward="Disable")))
    lines = run(folder, "reference", [dotnet, "Oracle.dll"])
    gc_token = int((folder / "reference.err").read_text(encoding="utf-8"))
    rows = list(csv.DictReader(lines))
    require([(r["method"], int(r["argument"])) for r in rows] ==
            [(entry, arg) for entry in ENTRIES for arg in ARGUMENTS], "Unexpected .NET input set")
    # Oracle.cs checks every value against its arithmetic specification on
    # .NET and records the MethodDef from that same build for trace checks.
    identities = {(r["method"], int(r["token"])) for r in rows}
    require(len(identities) == len({t for _, t in identities}) == len(ENTRIES)
            and all(0x06000000 < t < 0x07000000 for _, t in identities), "Invalid reference identities")
    for name in PROGRAM[2:]:
        shutil.copyfile(dotnet.parent / "shared/Microsoft.NETCore.App" / FX / name, folder / name)
        require(digest(folder / name) == FRAMEWORK[name], "Framework mismatch")
    inputs = {name: digest(folder / name) for name in PROGRAM}
    write(folder / "inputs.json", dict(inputs=inputs, compiler=digest(csc), runtime=digest(dotnet),
                                        reference=digest(folder / "reference.out"), collect=gc_token,
                                        sources={p.name: digest(p) for p in folder.glob("*.cs")}))
    return folder, rows, gc_token, inputs


def trace(output, rows):
    results, pending = [], []
    for row in csv.reader(output):
        values = tuple(map(int, row[1:]))
        if row[0] == "step":
            require(len(values) == 6 and values[3] in (0, 1, 2, 3, 4, 7), "Unexpected generated action")
            pending.append(values)
        else:
            require(row[0] == "result" and len(values) == 2, "Unknown line")
            results.append((values, pending))
            pending = []
    require(not pending and [v for v, _ in results] ==
            [(int(r["argument"]), int(r["expected"])) for r in rows], "Incorrect result or order")
    return [events for _, events in results]


def check_runs(runs, rows):
    entries = 0
    for root, rest, all_events, row in zip(*(runs[k] for k in SELECTIONS), rows, strict=True):
        require(root and rest and all_events and all_events[0] == root[0], "Missing static transfer")
        method, token, position = root[0][:3]
        require(token == int(row["token"]) and position == 0, "Wrong entry")
        require(all(e[0] == method for e in root) and len(root) > 1, "Missing root resumption")
        require(sum(e[2] == 0 for e in root) == 1, "Repeated root")
        require([e for e in all_events if e[0] == method] == root, "Root transfer mismatch")
        require([e for e in all_events if e[0] != method] == rest, "Callee transfer mismatch")
        require(any(e[2] == 0 for e in rest), "Callee never entered")
        entries += sum(e[2] == 0 for e in all_events)
    return entries


def installed(root, config, sdk):
    sdk = sdk.resolve()
    cc, linker = (Path(shutil.which(path)).resolve() for path in ("cl.exe", "link.exe"))
    lib = sdk / "lib/novaclr.lib"
    tool = sdk / "bin/ncr_aot.exe"
    include = sdk / "share/novaclr"
    files = [cc, linker, lib, tool, sdk / "include/novaclr/api.h", include / "aot/static_package.h",
             include / "aot/mixed.h", HERE / "client.c", HERE.parent / "host.c", HERE / "trace.cpp",
             HERE / "stress.cpp", KERNEL / "mixed/fixture.h", HERE / "run.py",
             KERNEL / "coverage/csharp/observe.py", KERNEL / "coverage/csharp/reference.py"]
    proof = {str(path): digest(path) for path in files}
    folder = root / ("native-" + config)
    folder.mkdir()
    write(folder / "inputs.json", proof)
    flags = [cc, "/nologo", "/W4", "/WX", "/utf-8", "/c"]
    flags += ["/Od", "/MDd"] if config == "Debug" else ["/O2", "/MD", "/DNDEBUG"]
    run(folder, "client", flags + ["/std:c11", "/TC", "/I", sdk / "include", HERE / "client.c"])
    run(folder, "plain-link", [linker, "/nologo", "client.obj", lib, "bcrypt.lib", "/out:plain.exe"])
    cpp = flags + ["/std:c++17", "/EHsc", "/I", include]
    if config == "Debug":
        cpp.append("/D_ITERATOR_DEBUG_LEVEL=0")
    run(folder, "prepare-stress", cpp + ["/I", KERNEL.parents[1] / "src", HERE / "stress.cpp"])
    return folder, tool, cpp, [linker, "/nologo", lib, "bcrypt.lib"], proof


def check_actions(events, pcs, selection):
    # An action can charge several local operations before yielding. Its first
    # and last positions must bracket exactly those steps, in the same method.
    root = pcs[0][0]
    selected = [p for p in pcs if selection == "all" or (selection == "root") == (p[0] == root)]
    cursor = 0
    for method, token, resume, _, stop, il in events:
        require(cursor < len(selected) and selected[cursor][3] == resume, "Wrong resumption position")
        while cursor < len(selected):
            current, _, actual, pc, offset = selected[cursor]
            require((method, token) == (current, actual), "Action crossed a method boundary")
            cursor += 1
            if (pc, offset) == (stop, il):
                break
        else:
            raise ValueError("Action did not reach its declared stop")
    require(cursor == len(selected), "Unobserved selected operations")


def check_pressure(output, rows, static, events, gc_token, selection):
    results, pcs = [], []
    for line in csv.reader(output):
        fields = tuple(map(int, line[1:]))
        if line[0] == "pc":
            require(len(fields) == 5, "Missing method identity or instruction position")
            pcs.append(fields)
            continue
        require(line[0] == "end" and len(fields) == 13 and len(results) < len(rows), "Unknown status")
        row = rows[len(results)]
        arg, value, steps, calls, stress, roots, marked, freed, filters, handlers, cleanups, aot, interp = fields
        require((arg, value) == (int(row["argument"]), int(row["expected"])), "Wrong stress behavior")
        require(steps == len(pcs) > 0 and stress > 0 and aot + interp > 0, "Missing observed steps")
        require(pcs[0][1:3] == (0, int(row["token"])) and any(p[1] == 1 for p in pcs),
                "Missing a user DLL")
        require(calls == int(row["collections"]) and
                sum(p[1:4] == (2, gc_token, 0) for p in pcs) == calls, "Explicit GC mismatch")
        method = row["method"]
        if method in ("Fields", "Protected", "Nested", "Recovery"):
            minimum = 1 if method == "Nested" and arg == 0 else 2
            require(roots > 0 and marked >= minimum, "Expected live references at GC.Collect")
        catch = (method in ("Nested", "Recovery") and arg == 0 or
                 method in ("Handles", "Protected") and arg < 0 or method == "Filtered" and arg <= 0)
        cleanup = 2 if method == "Cleanup" else int(method in ("Handles", "Recovery", "Protected"))
        require((filters, handlers, cleanups) ==
                (int(catch and method in ("Filtered", "Recovery")), int(catch), cleanup),
                "Filter, catch or finally count mismatch")
        event_list = events[len(results)]
        if static:
            check_actions(event_list, pcs, selection)
        require(aot == (sum(e[2] == 0 for e in event_list) if static else 0),
                "Generated transfers and stress execution disagree")
        results.append((tuple(pcs), fields[:-2], aot + interp))
        pcs = []
    require(len(results) == len(rows) and not pcs, "Incomplete pressure records")
    return results


def exercise(native, reference, method):
    folder, tool, cpp, link, _ = native
    managed, data, gc_token, inputs = reference
    rows = [row for row in data if row["method"] == method]
    calls = {}
    providers = {}
    pressure = None
    owner = rows[0]["owner"]
    diagnostic = folder / managed.name / method
    diagnostic.mkdir(parents=True)
    failures = []
    try:
        output = run(diagnostic, "plain", [folder / "plain.exe", owner, method, "interp"], managed)
        require(not any(trace(output, rows)), "Static steps from an interpreter-only executable")
    except ValueError as error:
        failures.append(str(error))
    for selection in SELECTIONS:
        dest = folder / managed.name / method / selection
        dest.mkdir(parents=True)
        try:
            run(dest, "generate", [tool, dest / "generated.cpp", "77", "managed", selection, owner, method,
                                   "i32(i32)", *PROGRAM[:2], "--framework", *PROGRAM[2:]], managed)
        except ValueError as error:
            failures.append(str(error))
            continue
        providers[selection] = digest(dest / "generated.cpp")
        shutil.copyfile(HERE / "trace.cpp", dest / "trace.cpp")
        run(dest, "compile", cpp + ["generated.cpp", "trace.cpp"])
        for obj in ("generated", "trace"):
            run(dest, obj + "-link", link + [folder / "client.obj", obj + ".obj", "/out:" + obj + ".exe"])
            for mode in ("static", "interp"):
                output = run(dest, obj + "-" + mode, [dest / (obj + ".exe"), owner, method, mode], managed)
                events = trace(output, rows)
                if (obj, mode) == ("trace", "static"):
                    calls[selection] = events
                else:
                    require(not any(events), "Unexpected trace, possible routing error")
        run(dest, "stress-link", link + [folder / "stress.obj", "generated.obj", "/out:stress.exe"])
        for mode in ("static", "interp"):
            output = run(dest, "stress-" + mode, [dest / "stress.exe", owner, method, mode], managed)
            records = check_pressure(output, rows, mode == "static", calls[selection], gc_token, selection)
            if pressure is None:
                pressure = records
            require(pressure == records, "Different method/PC/IL, effects or charges across mixed directions")
        require({name: digest(managed / name) for name in PROGRAM} == inputs, "Input bytes changed")
        require(providers[selection] == digest(dest / "generated.cpp"), "Generated code changed")
    require(not failures, " | ".join(failures))
    require(len(set(providers.values())) == len(SELECTIONS), "Duplicate generated providers")
    entries = check_runs(calls, rows)
    return dict(matched=len(rows), observed_entries_in_all=entries, traces=calls, providers=providers,
                path_digest=hashlib.sha256(repr(pressure).encode("ascii")).hexdigest(),
                instructions=sum(status[2] for _, status, _ in pressure),
                filters=sum(status[8] for _, status, _ in pressure),
                handlers=sum(status[9] for _, status, _ in pressure),
                cleanups=sum(status[10] for _, status, _ in pressure),
                explicit=sum(status[3] for _, status, _ in pressure),
                stress=sum(status[4] for _, status, _ in pressure))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--debug", type=Path, required=True)
    parser.add_argument("--release", type=Path, required=True)
    parser.add_argument("--jobs", type=int, choices=(1, 2, 3, 4), default=2)
    args = parser.parse_args()
    root = args.output.resolve()
    root.mkdir(parents=True)
    dotnet = Path(shutil.which("dotnet")).resolve()
    references = {mode: build_inputs(root, mode, dotnet) for mode in MODES}
    require(references["Debug"][1:3] == references["Release"][1:3], "Reference drift")
    for name in PROGRAM[:2]:
        require(len({v[3][name] for v in references.values()}) == 2, "Missing optimization variant")
    configs = {mode: installed(root, mode, getattr(args, mode.lower())) for mode in MODES}
    require(len({digest(c[1].parents[1] / "lib/novaclr.lib") for c in configs.values()}) == 2,
            "Duplicate native library")
    report = {}
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        tasks = {(abi, mode, name): pool.submit(exercise, configs[abi], references[mode], name)
                 for abi in MODES for mode in MODES for name in ENTRIES}
        for key, task in tasks.items():
            name = "/".join(key)
            try:
                report[name] = task.result()
            except (ValueError, OSError, subprocess.TimeoutExpired) as error:
                report[name] = dict(failure=str(error))
            print(name, {k: v for k, v in report[name].items() if k not in ("traces", "providers")}, flush=True)
    for folder, _, _, inputs in references.values():
        require({name: digest(folder / name) for name in PROGRAM} == inputs, "Final input mismatch")
    for config in configs.values():
        require(all(digest(Path(path)) == sha for path, sha in config[4].items()), "Build input changed")
    for mode in MODES:
        for name in ENTRIES:
            left, right = (report[f"{abi}/{mode}/{name}"] for abi in MODES)
            if "failure" not in left and "failure" not in right:
                require(left == right, f"Native configuration mismatch: {mode}/{name}")
    passed = all("failure" not in result for result in report.values())
    write(root / "summary.json", dict(passed=passed, results=report))
    return 0 if passed else 1


if __name__ == "__main__":
    raise SystemExit(main())
