"""Compare borrowed integer references across three C# 14 images with a standalone ABI v1 consumer."""

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile

from mutations import verify_mutations

HERE = Path(__file__).resolve().parent
CASES = ["Direct", "Argument", "Local", "Aliased", "ReadOnlyAlias", "Element",
         "OutElement", "Nested", "Caught", "Uncaught", "LocationAlias", "UnsignedAlias",
         "WideSigned", "WideUnsigned", "MixedAlias", "FilterRoot"]
FX = "10.0.14"


def run(work, log, *args):
    env = {k: v for k, v in os.environ.items() if k.casefold() != "platform"}
    env["DOTNET_CLI_UI_LANGUAGE"] = "en"
    result = subprocess.run(args, cwd=work, env=env, timeout=180, encoding="utf-8",
                            errors="replace", stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    (work / log).write_text(result.stdout, encoding="utf-8")
    if result.returncode:
        raise RuntimeError(f"{log} exited {result.returncode}\n{result.stdout}")
    return result.stdout.strip().splitlines()


def build(work, project, *properties):
    artifacts = work / project
    run(work, f"{artifacts.name}.log", "dotnet", "build", HERE / f"{project}.csproj", "--nologo", "-c", "Release",
        "--artifacts-path", artifacts, "-m:1", "-p:NuGetAudit=false", *properties)
    return artifacts / "bin" / project / "release"


def verify(work, native, frames):
    sdk, = run(work, "sdk.txt", "dotnet", "--version")
    if not sdk.startswith("10."):
        raise ValueError(f"requires .NET 10 SDK, got {sdk}")
    good = build(work, "ByrefOracle")
    alternate = build(work, "ByrefLeaf", "-p:DefineConstants=MISMATCH") / "ByrefLeaf.dll"
    for label in ("mismatch", "missing"):
        destination = work / label
        shutil.copytree(good, destination, ignore=shutil.ignore_patterns("ByrefLeaf.dll"))
    mismatch = work / "mismatch" / "ByrefLeaf.dll"
    shutil.copyfile(alternate, mismatch)
    images = [good / f"Byref{name}.dll" for name in ("Entry", "Middle", "Leaf")]
    images.append(mismatch)
    digests = [hashlib.sha256(path.read_bytes()).hexdigest() for path in images]
    if digests[2] == digests[3]:
        raise ValueError("leaf definitions must be distinct")
    for path, digest in zip(images, digests, strict=True):
        print(path.relative_to(work), "SHA256", digest)

    command = ("dotnet", "--fx-version", FX)
    version = f"{FX} width={struct.calcsize('P')}"
    oracle = run(work, "reference.txt", *command, good / "ByrefOracle.dll")
    sites = run(work, "sites.txt", *command, good / "ByrefOracle.dll", "sites")
    other = run(work, "mismatch.txt", *command, work / "mismatch/ByrefOracle.dll", "mismatch")
    missing = run(work, "missing.txt", *command, work / "missing/ByrefOracle.dll", "missing")
    expected_missing = [f"{method} FileNotFoundException" for method in ("Direct", "Uncaught", "Local")]
    if missing != [version, *expected_missing]:
        raise ValueError(f"unexpected missing controls {missing!r}")
    expected_sites = ["Edit 0x06000002 IL_0003", "Pair 0x06000003 IL_0002",
                      "Uncaught 0x0600000A IL_0006", "Fault 0x06000005 IL_0009"]
    if sites != [version, *expected_sites]:
        raise ValueError(f"unexpected linked sites {sites!r}")
    if oracle[0] != version or [line.split()[0] for line in oracle[1:]] != ["Inputs", *CASES, "Returned"]:
        raise ValueError(f"unexpected oracle header or methods {oracle!r}")
    inputs = [int(x) for x in oracle[1].split()[1:]]
    during = oracle[2 + CASES.index("FilterRoot")].split()[1:]
    if during != [str(x ^ 61 ^ (11 if x & 1 else 37) if x else 41 ^ (61 + 5)) for x in inputs]:
        raise ValueError(f"CLR did not preserve then release borrowed array: {during}")
    for row in oracle[1:]:
        name, *values = row.split()
        errors = [i for i, v in enumerate(values) if v == "OverflowException"]
        if len(values) != 10 or errors != ([4] if name == "Uncaught" else []):
            raise ValueError(f"unexpected oracle values {row!r}")
    neighbor = "Argument " + oracle[2 + CASES.index("Argument")].split()[2]
    if other != [version, "Local MissingMethodException", "Aliased MissingMethodException",
                 "OutElement MissingMethodException", "Nested MissingMethodException",
                 "UnsignedAlias MissingMethodException", "WideSigned MissingMethodException",
                 "WideUnsigned MissingMethodException", "MixedAlias MissingMethodException", neighbor]:
        raise ValueError(f"unexpected mismatch controls {other!r}")
    print(f"Microsoft .NET SDK {sdk}", *oracle, *other[1:], *missing[1:], *sites[1:], sep="\n", flush=True)
    if native:
        native = native.resolve(strict=True)
        actual = run(work, "native.txt", native, *images)
        # The managed reference permits returning a byref. The v1 subset must reject that case.
        expected = [*oracle[1:-1], neighbor]
        if actual != expected:
            raise ValueError(f"expected {expected!r}, got {actual!r}")
        count = len(CASES)
        print(f"NovaCLR ABI v1 methods={count} single={count * 10} batch={count + 3} "
              f"rejected={2 * (3 * count + 9)} mismatch_recovery=1")
    if frames:
        from frame_probe import verify_frame_probe
        verify_frame_probe(work, frames.resolve(strict=True), images[:3], oracle)
    mutations = work / "mutations"
    mutations.mkdir()
    verify_mutations(mutations, native, images[:3])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--reference-only", action="store_true")
    mode.add_argument("--native", type=Path)
    parser.add_argument("--frames", type=Path, help="check all linked frame maps on the same inputs")
    parser.add_argument("--output", type=Path, help="retain inputs and outputs in a new directory")
    args = parser.parse_args()
    if args.output:
        args.output.mkdir(parents=True)
        verify(args.output.resolve(), args.native, args.frames)
    else:
        with tempfile.TemporaryDirectory(prefix="novaclr-linked-byref-") as directory:
            verify(Path(directory).resolve(), args.native, args.frames)
