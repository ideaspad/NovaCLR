"""Replay TASK-026 on Wasm32 using the same DLLs as the x86 Microsoft reference."""

import argparse
import json
from pathlib import Path
import subprocess
import sys

HERE = Path(__file__).resolve().parent
COMPAT = HERE.parent
sys.path.insert(0, str(COMPAT))

from linked_byref import mutations
from native_direction import verify as native_direction
from native_indirect import verify as indirect
from native_ref import verify as native_ref
from typed_frames import verify as frames
from typed_sdk import wasm


CLIENTS = {
    "byref": ["linked_byref/consumer.c"],
    "probe": ["linked_byref/frame_probe.cpp"],
    "abi": ["typed_frames/host.c"],
    "typed": ["typed_frames/frames_test.cpp", "typed_frames/flow_cases.cpp",
              "typed_frames/sequence_cases.cpp"],
    "plain": ["priority/consumer.c"],
    "native_indirect": ["native_indirect/frames.cpp"],
    "native_ref": ["native_ref/frames.cpp"],
    "native_direction": ["native_direction/frames.cpp"],
}


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def fixture_inputs():
    files = [COMPAT / "priority/consumer.c", COMPAT / "typed_sdk/wasm.py",
             COMPAT / "stream_contexts/verify.py"]
    for folder in (HERE, COMPAT / "linked_byref", COMPAT / "native_indirect", COMPAT / "native_ref",
                   COMPAT / "native_direction"):
        files.extend(path for path in folder.rglob("*") if path.is_file()
                     and path.suffix in {".c", ".cpp", ".h", ".cs", ".csproj", ".props", ".py"}
                     and not {"obj", "bin"}.intersection(path.relative_to(folder).parts))
    return {path.relative_to(COMPAT).as_posix(): wasm.digest(path) for path in files}


def build_clients(out, tools, archive):
    clients = {}
    for name, sources in CLIENTS.items():
        print("Linking", name, flush=True)
        objects = []
        for index, source in enumerate(sources):
            obj = out / f"{name}-{index}.o"
            compiler = ([*tools.cc, "-std=c11"] if source.endswith(".c")
                        else [*tools.cxx, "-std=c++17", "-fexceptions", "-I", wasm.ROOT / "src"])
            wasm.run(out, tools.env, *compiler, "-O1", "-Wall", "-Wextra", "-Werror",
                     "-I", wasm.ROOT / "docs/contracts", "-c", COMPAT / source, "-o", obj)
            objects.append(obj)
        js = out / f"{name}.js"
        wasm.run(out, tools.env, *tools.cxx, "-O1", "-fexceptions", "-sENVIRONMENT=node",
                 "-sNODERAWFS=1", "-sALLOW_MEMORY_GROWTH", "-sSTACK_OVERFLOW_CHECK=2",
                 *objects, archive, "-o", js)
        clients[name] = js
    return clients


def verify_frames(work, runtime, node, clients):
    work.mkdir()
    image = frames.build_fixture(work)
    before = wasm.digest(image)
    dll = image.relative_to(work).as_posix()
    ref = frames.run(work, "oracle", runtime, "--fx-version", mutations.FX, dll)
    header = (work / "oracle.log").read_text(encoding="utf-8").splitlines()
    require(header and header[0] == f"Microsoft.NETCore.App {mutations.FX} 32-bit", "Expected x86 .NET")
    oracle = frames.rows(ref, 1)
    frames.check_sequences(oracle)
    # The Emscripten clients omit the _WIN32-only managed varargs entry.
    rows = [(key, value[0]) for key, value in oracle.items() if key[0] != "Varargs"]
    for name, columns in (("typed", 1), ("abi", 2)):
        observed = frames.run(work, name, node, clients[name], dll).splitlines()
        expected = [f"{method}\t{x}" + f"\t{result}" * columns for (method, x), result in rows]
        require(sorted(observed) == sorted(expected), f"{name} differed from x86 .NET in {work}")
    for name in ("oracle", "typed", "abi"):
        messages = (work / f"{name}.log").read_text(encoding="utf-8").splitlines()
        require(messages.count("System.OverflowException") == 1, f"Overflow coverage {name}")
    require(wasm.digest(image) == before, "TypedFrames.dll changed")
    print(f"Typed frames matched {len(rows)} rows on the interpreter, scalar and batch paths")
    return len(rows)


def verify_integer_calls(out, runtime, node, clients, name, driver):
    work = out / name
    work.mkdir()
    driver.verify(work, argparse.Namespace(runtime=runtime, node=node, reference_only=False,
                                           native=clients["plain"], verifier=clients[name]))
    # Each fixture validates its own named entries, input counts and status.
    return {"frames": (work / "frames.txt").read_text(encoding="utf-8").strip(),
            "abi": (work / "abi.txt").read_text(encoding="utf-8").splitlines()[-1],
            "cases_sha256": wasm.digest(work / "cases.tsv")}


def verify_byref(work, runtime, node, clients):
    # Let the existing driver check the original IL and generate all controls.
    # The mutated rejection cases run only on NovaCLR.
    with (work.parent / "byref-reference.log").open("wb") as log:
        subprocess.run([sys.executable, "-B", COMPAT / "linked_byref/verify.py",
                        "--reference-only", "--output", work], check=True, timeout=720,
                       cwd=work.parent, stdout=log, stderr=subprocess.STDOUT)
    good = work / "ByrefOracle/bin/ByrefOracle/release"
    changed = work / "mismatch/ByrefLeaf.dll"
    variants = work / "mutations"

    def images(folder):
        return [(folder / f"Byref{owner}.dll").relative_to(work).as_posix() for owner in mutations.OWNERS]

    def reference(label, folder, original, *mode):
        rows = frames.run(work, label, runtime, "--fx-version", mutations.FX,
                          folder / mutations.ORACLE, *mode).splitlines()
        baseline = original.read_text(encoding="utf-8").splitlines()
        require(rows and rows[0] == f"{mutations.FX} width=4" and rows[1:] == baseline[1:],
                f"Byref x86 reference differed in {label}")
        return rows

    before = {p: wasm.digest(p) for p in work.rglob("*.dll")}
    expected = reference("x86", good, work / "reference.txt")
    # Returned is valid on .NET but outside the public NovaCLR subset.
    require(expected[-1].startswith("Returned "), "Missing returned-address control")
    reference("x86-sites", good, work / "sites.txt", "sites")
    reference("x86-missing", work / "missing", work / "missing.txt", "missing")
    alternate = reference("x86-mismatch", work / "mismatch", work / "mismatch.txt", "mismatch")
    neighbor = alternate[-1]
    actual = frames.run(work, "abi", node, clients["byref"], *images(good),
                        changed.relative_to(work).as_posix()).splitlines()
    require(actual == [*expected[1:-1], neighbor], "Byref scalar, batch or recovery mismatch")
    inputs = expected[1].split()[1:]
    probe = frames.run(work, "frames", node, clients["probe"], *images(good), *inputs)
    require(probe.splitlines() == expected[2:-1], "Byref frame probe mismatch")

    for label in ("assigned", "assigned-branches"):
        folder = variants / label
        rows = reference(f"x86-{label}", folder, folder / "reference.txt")
        actual = frames.run(work, label, node, clients["byref"], "--control", *images(folder))
        selected = [line for line in rows if line.startswith(("Local ", "Nested "))]
        require(len(selected) == 2 and actual.splitlines() == selected, f"Byref control {label}")

    bodies = (variants / "bodies.txt").read_text(encoding="utf-8").splitlines()[1:]
    tokens = {row.split()[0]: row.split()[1] for row in bodies}
    direct, = [line.split() for line in expected if line.startswith("Direct ")]
    for case in mutations.CASES:
        output = frames.run(work, case.label, node, clients["byref"], "--reject",
                            *images(variants / case.label), case.entry, str(case.status))
        mutations.check_rejection(case, tokens[case.method], output.splitlines(), f"Direct {direct[2]}")
    require(all(wasm.digest(p) == sha for p, sha in before.items()), "Linked image changed")
    count = len(expected[2:-1]) * len(inputs)
    print(f"Byref matched {count} rows, two assignment controls and {len(mutations.CASES)} mutations")
    return count


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--packs", required=True, type=Path, help="Private .NET Emscripten packs")
    parser.add_argument("--runtime", required=True, type=Path, help="x86 dotnet.exe for the 32-bit comparison")
    parser.add_argument("--output", required=True, type=Path, help="New directory for retained artifacts")
    parser.add_argument("--jobs", choices=(1, 2), type=int, default=2)
    parser.add_argument("--archive", type=Path, help="Trusted Wasm32 library, requires both SHA-256 values")
    parser.add_argument("--library-sha256")
    parser.add_argument("--source-sha256", help="typed_sdk.wasm.source_digest at archive build time")
    args = parser.parse_args()
    pins = (args.archive, args.library_sha256, args.source_sha256)
    if any(value is not None for value in pins) and not all(pins):
        parser.error("provide --archive, --library-sha256 and --source-sha256 together")
    runtime = args.runtime.resolve(strict=True)
    out = args.output.resolve()
    out.mkdir(parents=True)
    tools = wasm.Toolchain(args.packs.resolve(strict=True))
    tools.env.update(EMCC_CORES="1", BINARYEN_CORES="1")
    source = wasm.source_digest()
    fixtures = fixture_inputs()
    print("Runtime source SHA-256", source, flush=True)
    if args.archive:
        archive = args.archive.resolve(strict=True)
        require(source == args.source_sha256.lower(), "Private runtime headers or sources changed")
        require(wasm.digest(archive) == args.library_sha256.lower(), "Archive hash mismatch")
    else:
        archive = tools.build(out, args.jobs)
    library = wasm.digest(archive)
    clients = build_clients(out, tools, archive)
    node = Path(tools.node)
    report = {"source_sha256": source, "library": library, "runtime": str(runtime),
              "fixtures": fixtures, "command": sys.argv,
              "node": wasm.run(out, tools.env, node, "--version").decode().strip(),
              "emcc": wasm.run(out, tools.env, *tools.cc, "--version").decode().splitlines()[0]}
    report["frame_rows"] = verify_frames(out / "frames", runtime, node, clients)
    report["byref_rows"] = verify_byref(out / "linked", runtime, node, clients)
    report["byref_mutations"] = len(mutations.CASES)
    for name, driver in (("native_indirect", indirect), ("native_ref", native_ref),
                         ("native_direction", native_direction)):
        report[name] = verify_integer_calls(out, runtime, node, clients, name, driver)
    require(wasm.source_digest() == source and wasm.digest(archive) == library, "Build inputs changed")
    require(fixture_inputs() == fixtures, "Test sources changed during replay")
    report["modules"] = {js.stem: wasm.digest(js.with_suffix(".wasm")) for js in clients.values()}
    report["images"] = {p.relative_to(out).as_posix(): wasm.digest(p) for p in sorted(out.rglob("*.dll"))}
    (out / "summary.json").write_text(json.dumps(report, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    print("TASK-026 Wasm32 replay passed", out, flush=True)


if __name__ == "__main__":
    main()
