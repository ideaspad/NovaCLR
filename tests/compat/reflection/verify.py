"""Compare module-local reflection queries and selected scalar invocations against .NET 10."""

import argparse
from collections import Counter
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def verify(work, native, attributes=False, generic=False, invoke=False):
    env = {**os.environ, "Platform": "AnyCPU", "LIB": "", "DOTNET_CLI_UI_LANGUAGE": "en"}
    sdk = subprocess.check_output(["dotnet", "--version"], cwd=work, env=env,
                                  timeout=30, text=True).strip()
    if not sdk.startswith("10."):
        raise ValueError("requires .NET SDK 10")
    print("SDK", sdk, flush=True)
    driver, fixture = "Oracle", "Fixture.dll"
    if attributes:
        driver, fixture = "AttributeOracle", "Annotated.dll"
    elif generic:
        driver, fixture = "GenericOracle", "GenericFixture.dll"
    elif invoke:
        driver, fixture = "InvokeOracle", "InvokeFixture.dll"
    subprocess.run(["dotnet", "build", HERE / driver / f"{driver}.csproj", "-c", "Release",
                    "--artifacts-path", work, "-m:1", "-p:NuGetAudit=false", "-v:q"],
                   cwd=work, env=env, check=True, timeout=180)
    output = work / "bin" / driver / "release"
    dll = output / fixture
    image_hash = digest(dll)
    print(dll.name, "SHA256", image_hash, flush=True)
    oracle = work / "oracle.txt"
    subprocess.run(["dotnet", output / f"{driver}.dll", oracle], cwd=work, env=env,
                   check=True, timeout=60)
    expected = oracle.read_text(encoding="utf-8").splitlines()
    queries = [row.split("\t")[0] for row in expected]
    counts = Counter(query.split()[0] for query in queries)
    if attributes:
        if counts != {"rows": 1, "data": 23, "unsupported": 2} or len(set(queries)) != len(queries):
            raise ValueError("incomplete attribute oracle")
    elif generic:
        if (counts != {"open": 10, "make": 608, "resolve": 24} or len(set(queries)) != len(queries)
                or sum(row.endswith("\trejected") for row in expected) != 460
                or sum(row.endswith("\tunbound") for row in expected) != 2):
            raise ValueError("incomplete generic reflection oracle")
    elif invoke:
        if (counts != {"def": 950, "spec": 1034} or len(set(queries)) != len(queries)
                or sum(row.endswith(":arity") for row in expected) != 20
                or sum(row.endswith(":System.DivideByZeroException") for row in expected) != 26
                or sum(row.endswith(":System.OverflowException") for row in expected) != 6):
            raise ValueError("incomplete generic invocation oracle")
    elif (counts["types"] != 1 or counts["type"] < 28 or counts["enum"] < 9 * 3 * 128
            or counts["find"] < 1000 or counts["invoke"] != 18 or counts["arity"] != 6
            or not any(row.endswith("\tambiguous") for row in expected)
            or not any(row.endswith(":System.DivideByZeroException") for row in expected)):
        raise ValueError("incomplete reflection oracle")
    print("Reference queries", dict(counts), flush=True)
    if native is None:
        return
    requests = work / "queries.txt"
    requests.write_text("\n".join(queries) + "\n", encoding="utf-8", newline="\n")
    raw = work / "actual.txt"
    with raw.open("xb") as stream:
        subprocess.run([native, dll, requests], cwd=work, stdout=stream, check=True, timeout=90)
    actual = raw.read_text(encoding="utf-8").splitlines()
    if digest(dll) != image_hash or len(actual) != len(expected):
        raise ValueError(f"changed DLL or row count {len(actual)} != {len(expected)}")
    for index, (left, right) in enumerate(zip(expected, actual, strict=True), 1):
        if left != right:
            raise ValueError(f"row {index}: expected {left!r}, got {right!r}")
    if attributes:
        print("NovaCLR attribute references, 23 value records and 2 explicit rejections matched")
    elif generic:
        print("NovaCLR method signatures matched 10 definitions, 148 constructions, 460 rejections, "
              "22 MethodSpec resolutions, 2 missing contexts and 9 metadata/API negatives")
    elif invoke:
        print("NovaCLR generic invocation matched 1932 returns, 32 exceptions, 20 arity errors "
              "and 18 native boundary checks")
    else:
        print(f"NovaCLR reflection matched {len(actual)} rows, 7 metadata/API negatives, "
              "18 scalar calls and 6 argument-count rejections")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--native", type=Path)
    mode.add_argument("--reference-only", action="store_true")
    suite = parser.add_mutually_exclusive_group()
    suite.add_argument("--attributes", action="store_true", help="custom attribute data only")
    suite.add_argument("--generic", action="store_true", help="method signatures and generic closures only")
    suite.add_argument("--invoke", action="store_true", help="execute reflected static Int32 generic methods")
    parser.add_argument("--output", type=Path, help="retain evidence in a new directory")
    args = parser.parse_args()
    work = args.output.resolve() if args.output else Path(tempfile.mkdtemp(prefix="nclr-reflection-"))
    if args.output:
        work.mkdir(parents=True)
    try:
        verify(work, args.native.resolve(strict=True) if args.native else None,
               args.attributes, args.generic, args.invoke)
    except BaseException:
        print("Retained failed inputs in", work)
        raise
    if not args.output:
        shutil.rmtree(work)


if __name__ == "__main__":
    main()
