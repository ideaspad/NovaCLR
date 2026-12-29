"""Compare checked linked frame slots to .NET 10 closed method reflection."""

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


def verify(work: Path, native: Path) -> None:
    env = {**os.environ, "Platform": "AnyCPU", "LIB": "", "DOTNET_CLI_UI_LANGUAGE": "en"}
    project = Path(__file__).with_name("LinkedLocals.csproj").resolve()
    sdk = subprocess.check_output(["dotnet", "--version"], cwd=work, env=env, timeout=30, text=True)
    if not sdk.startswith("10."):
        raise RuntimeError("Use .NET 10 SDK")
    print("SDK", sdk.strip(), "Microsoft.NETCore.App 10.0.14", flush=True)
    for config in ("Release", "Debug"):
        subprocess.run(["dotnet", "build", project, "-c", config, "--artifacts-path", work,
                        "--nologo", "-m:1", "-p:NuGetAudit=false"], cwd=work, env=env, check=True, timeout=120)
        dll = work / "bin/LinkedLocals" / config.lower() / "LinkedLocals.dll"
        dependency = dll.with_name("Narrow.dll")
        for image in (dll, dependency):
            print(config, image.name, "SHA256", hashlib.sha256(image.read_bytes()).hexdigest(), flush=True)
        reference = work / f"reference-{config}.txt"
        with reference.open("wb") as output:
            subprocess.run(["dotnet", "--fx-version", "10.0.14", dll], cwd=work, env=env,
                           stdout=output, check=True, timeout=30)
        lines = reference.read_text(encoding="utf-8").splitlines()
        print(*lines, sep="\n", flush=True)
        rows = [line for line in lines if not line.startswith("CALL ")]
        calls = [line.removeprefix("CALL ") for line in lines if line.startswith("CALL ")]
        fields = [row.split() for row in rows]
        if len(fields) != 4 or any(len(row) < 17 or len(row) != 13 + int(row[12]) for row in fields):
            raise RuntimeError("incomplete reflection fixture")
        if len(calls) != 16 or len({line.split()[0] for line in calls}) != 16:
            raise RuntimeError("incomplete ABI fixture")
        expected = work / f"expected-{config}.txt"
        expected.write_text("\n".join(rows) + "\n", encoding="utf-8")
        outputs = work / f"calls-{config}.txt"
        outputs.write_text("\n".join(calls) + "\n", encoding="utf-8")
        # The native target also supports no-argument unit tests. Check the
        # comparison receipt so that accidentally running that mode fails.
        summary = f"Linked locals checked {len(fields)} closures, {sum(int(row[12]) for row in fields)} slots"
        summary += "\nLinked BYREF I4 directions checked"
        summary += f"\nLinked local calls checked {len(calls)} singles and {len(calls)} batch rows"
        result = subprocess.run([native, dll, expected, dependency, outputs], cwd=work, check=True, timeout=60,
                                stdout=subprocess.PIPE, encoding="utf-8")
        if result.stdout.strip() != summary:
            raise RuntimeError(f"unexpected comparison receipt {result.stdout!r}")
        print(summary, flush=True)

        # Substituting byte for signed byte must not disappear when the two
        # storage types have identical evaluation-stack widths.
        changed = work / f"wrong-local-{config}.txt"
        signed = next(row for row in fields if "4" in row[13:])
        signed[signed.index("4", 13)] = "5"
        changed.write_text("".join(" ".join(row) + "\n" for row in fields), encoding="utf-8")
        rejected = subprocess.run([native, dll, changed], cwd=work, timeout=30,
                                  capture_output=True, encoding="utf-8")
        if rejected.returncode != 1 or rejected.stderr.strip() != "closed local types differ from reflection":
            raise RuntimeError(f"wrong local width was not diagnosed: {rejected}")
        print("Rejected sbyte/byte substitution", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--output", type=Path, help="retain files in a new directory")
    args = parser.parse_args()
    host = args.native.resolve(strict=True)
    if args.output:
        args.output.mkdir(parents=True)
        verify(args.output.resolve(), host)
    else:
        directory = Path(tempfile.mkdtemp(prefix="novaclr-linked-locals-")).resolve()
        try:
            verify(directory, host)
        except BaseException:
            print("Failed fixture retained in", directory)
            raise
        if directory.parent != Path(tempfile.gettempdir()).resolve() or directory.is_symlink():
            raise RuntimeError("Temporary directory changed")
        shutil.rmtree(directory)
