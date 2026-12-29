"""Compare explicitly loaded resource assemblies in Microsoft .NET and NovaCLR's C ABI."""

import argparse
import difflib
import hashlib
import os
from pathlib import Path
import struct
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
FX = "10.0.14"
CASES = ("Direct", "Entry", "Simple", "Context", "Exact", "Identity", "EntryReferences", "References",
         "EntryStream", "StreamNames", "PeerStream", "PeerManifest")
FULL = "Catalog, Version=2.0.0.0, Culture=neutral, PublicKeyToken=null"
LOWER = FULL.replace("2.0.0.0", "1.9.9.9")
FRAMEWORK = ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a"
BAD_MANIFESTS = ("visibility", "offset", "overlap", "rva", "size")


def run(work, label, *args):
    env = {k: v for k, v in os.environ.items() if k.casefold() != "platform"}
    env["DOTNET_CLI_UI_LANGUAGE"] = "en"
    result = subprocess.run(args, cwd=work, env=env, timeout=180, encoding="utf-8", errors="replace",
                            capture_output=True)
    (work / f"{label}.out").write_text(result.stdout, encoding="utf-8")
    (work / f"{label}.err").write_text(result.stderr, encoding="utf-8")
    if result.returncode:
        raise RuntimeError(f"{label} exited {result.returncode}\n{result.stdout}\n{result.stderr}")
    return result.stdout.splitlines(), result.stderr.splitlines()


def build(work, label, project, *properties):
    run(work, f"build-{label}", "dotnet", "build", HERE / f"{project}.csproj", "--nologo",
        "--artifacts-path", work / label, "-m:1", "-c", "Release", *properties)
    return work / label / "bin"


def reference(work, oracle, phase, app, catalog=None, *, dynamic=False):
    files = [app] if catalog is None else [app, catalog]
    rows, details = run(work, phase, "dotnet", "--fx-version", FX, oracle, *files)
    version = f"{FX} width={struct.calcsize('P')} "
    identity = "no-reference" if dynamic else FULL
    peer = LOWER if phase == "lower" else FULL
    if (len(details) != 2 * len(files) or not details[0].startswith(version)
            or not details[0].endswith(f" {identity}")
            or catalog and not details[2].endswith(f" {peer}")):
        raise ValueError(f"{phase} unexpected identities {details!r}")
    entry_refs = ["System.Runtime" + FRAMEWORK, "System.Runtime.Loader" + FRAMEWORK]
    if not dynamic:
        entry_refs.append(FULL)
    peer_refs = ["System.Runtime" + FRAMEWORK]
    if phase != "alternate":
        peer_refs.append("System.Console" + FRAMEWORK)
    if (sorted(details[1].split(" | ")) != sorted(entry_refs)
            or catalog and sorted(details[3].split(" | ")) != sorted(peer_refs)):
        raise ValueError(f"{phase} unexpected AssemblyRef rows {details!r}")
    methods = CASES[1:] if dynamic else CASES
    values = {}
    for method, line in zip(methods, rows, strict=True):
        name, *fields = line.split()
        if name != method or len(fields) != 5:
            raise ValueError(f"{phase} unexpected row {line!r}")
        if name == "Direct" and phase in ("missing", "lower"):
            if fields != ["FileNotFound"] * 5:
                raise ValueError(f"{phase} expected an unresolved MemberRef, got {line!r}")
        else:
            for field in fields:
                int(field)
        values[name] = fields
    print(f"Microsoft .NET {phase}", *details, *rows, sep="\n", flush=True)
    return values


def expected_rows(controls):
    # The v1 host can hold multiple explicitly loaded images. Default ALC cannot reproduce
    # those sets, so only the unambiguous rows use values from the .NET process.
    direct = ["status=5"] * 5
    ambiguous = ["status=6"] * 5
    duplicate = {name: ambiguous for name in CASES}
    duplicate["Direct"] = direct
    for name in ("Entry", "EntryReferences", "EntryStream", "StreamNames"):
        duplicate[name] = controls["original"][name]
    phases = {
        "missing": dict(controls["missing"], Direct=direct),
        "original": controls["original"],
        "duplicate": duplicate,
        "alternate": controls["alternate"],
        "lower": dict(controls["lower"], Direct=direct),
        "mixed": controls["original"],
        "dynamic": controls["dynamic"],
        "ambiguous": dict(controls["dynamic"], Simple=ambiguous, Context=ambiguous, Identity=ambiguous,
                          References=ambiguous, PeerStream=ambiguous, PeerManifest=ambiguous),
    }
    for label in BAD_MANIFESTS:
        phases[label] = {"Simple": ["status=3"] * 5, "PeerStream": ["status=3"] * 5,
                         "Entry": controls["lower"]["Entry"]}
        phases[label + "-recovered"] = {name: controls["original"][name] for name in ("Simple", "PeerStream")}
    return [" ".join([phase, name, *fields])
            for phase, methods in phases.items() for name, fields in methods.items()]


def verify(work, native):
    (sdk,), _ = run(work, "sdk", "dotnet", "--version")
    if not sdk.startswith("10."):
        raise ValueError(f"requires .NET 10 SDK, got {sdk}")
    print(f"Microsoft .NET SDK {sdk}")
    original = build(work, "original", "Oracle")
    oracle = original / "Oracle/release/Oracle.dll"
    app = original / "App/release/App.dll"
    catalog = original / "Catalog/release/Catalog.dll"
    alternate = build(work, "alternate", "Catalog", "-p:Flavor=alternate") / "Catalog/release/Catalog.dll"
    lower = build(work, "lower", "Catalog", "-p:Flavor=lower") / "Catalog/release/Catalog.dll"
    dynamic = build(work, "dynamic", "App", "-p:DynamicOnly=true") / "App/release/App.dll"
    bad = work / "bad"
    run(work, "controls", "dotnet", "--fx-version", FX, oracle, "--manifest-controls", lower, bad)
    images = [app, catalog, alternate, lower, dynamic, *(bad / f"{label}.dll" for label in BAD_MANIFESTS)]
    digests = [hashlib.sha256(path.read_bytes()).hexdigest() for path in images]
    if len(set(digests)) != len(images) or (oracle.parent / "Catalog.dll").exists():
        raise ValueError("reference images must be distinct and absent from the oracle directory")
    for path, digest in zip(images, digests, strict=True):
        print(path.relative_to(work), "SHA256", digest)
    controls = {
        "missing": reference(work, oracle, "missing", app),
        "original": reference(work, oracle, "original", app, catalog),
        "alternate": reference(work, oracle, "alternate", app, alternate),
        "lower": reference(work, oracle, "lower", app, lower),
        "dynamic": reference(work, oracle, "dynamic", dynamic, catalog, dynamic=True),
    }
    if (controls["lower"]["Simple"] == controls["missing"]["Simple"]
            or controls["lower"]["Exact"] != controls["missing"]["Exact"]
            or controls["original"]["Simple"] == controls["alternate"]["Simple"]):
        raise ValueError("reference failed to distinguish dynamic, qualified and replacement images")
    if len({controls[phase]["PeerManifest"][0] for phase in ("original", "alternate", "lower")}) != 3:
        raise ValueError("reference did not distinguish the three manifests")
    if native:
        expected = expected_rows(controls)
        actual, _ = run(work, "native", native.resolve(strict=True), *images)
        if actual != expected:
            diff = difflib.unified_diff(expected, actual, fromfile="expected", tofile="native", lineterm="")
            raise ValueError("\n".join(diff))
        print(f"NovaCLR ABI v1 snapshots=8 single={len(actual) * 5} batch={len(actual)} "
              f"stale=3 bad_manifests={len(BAD_MANIFESTS)}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--reference-only", action="store_true")
    mode.add_argument("--native", type=Path)
    parser.add_argument("--output", type=Path, help="retain inputs and outputs in a new directory")
    args = parser.parse_args()
    if args.output:
        args.output.mkdir(parents=True)
        verify(args.output.resolve(), args.native)
    else:
        with tempfile.TemporaryDirectory(prefix="novaclr-loaded-resources-") as directory:
            verify(Path(directory).resolve(), args.native)
