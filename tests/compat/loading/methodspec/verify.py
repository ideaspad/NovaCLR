"""Check MethodSpec binding against .NET 10.0.14 reflection, without claiming NovaCLR IL execution."""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", type=Path, required=True)
    args = parser.parse_args()
    out = Path(tempfile.mkdtemp(prefix="methodspec-", dir=Path.cwd()))
    print("Read-only MethodSpec binding output:", out, flush=True)
    os.environ.pop("LIB", None)
    os.environ.pop("Platform", None)
    output = subprocess.check_output(["dotnet", "--list-runtimes"], text=True, timeout=60)
    prefix = "Microsoft.NETCore.App 10.0.14 ["
    root, = [Path(line[len(prefix):-1]) / "10.0.14" for line in output.splitlines()
             if line.startswith(prefix) and line.endswith("]")]
    facade, core = root / "System.Runtime.dll", root / "System.Private.CoreLib.dll"
    record = HERE.parents[3] / "docs/evidence/bcl-signed/icall-inputs.sha256"
    pinned = {name: value for value, name in (line.split("  ") for line in record.read_text().splitlines())}
    for path in (facade, core):
        if digest(path) != pinned[path.name]:
            raise ValueError(f"unexpected implementation image {path}")
    expected, callers = [], []
    platform = out / "platform.txt"
    (out / "global.json").write_text('{"sdk":{"version":"10.0.403","rollForward":"disable"}}', encoding="ascii")
    for name in ("Original", "Reverse"):
        project = out / name
        project.mkdir()
        shutil.copyfile(HERE / "Oracle.cs", project / "Oracle.cs")
        shutil.copyfile(HERE.parents[1] / "assemblies/Oracle.csproj", project / "Oracle.csproj")
        subprocess.run(["dotnet", "build", "-c", "Release", "-p:NuGetAudit=false", "--nologo",
                        "-p:DefineConstants=" + name.upper()], cwd=project, check=True, timeout=180)
        caller = project / "bin/Release/net10.0/Oracle.dll"
        callers.append(caller)
        print(name, digest(caller))
        result = subprocess.check_output(["dotnet", "exec", "--fx-version", "10.0.14", caller, facade, platform],
                                         cwd=out, timeout=90, text=True)
        expected.extend(result.splitlines())
    (out / "reference.tsv").write_text("\n".join(expected) + "\n", encoding="utf-8")
    with (out / "native.tsv").open("wb") as stream:
        subprocess.run([args.host.resolve(), *callers, facade, core, platform], cwd=out,
                       stdout=stream, check=True, timeout=360)
    observed = (out / "native.tsv").read_text(encoding="utf-8").splitlines()
    if len(expected) != 8 or observed != expected:
        raise ValueError(f"MethodSpec mismatch\n.NET {expected}\nNovaCLR {observed}")
    print("PASS 8/8 MethodSpec bindings, duplicate tokens, named types, missing image, isolation and reload")


if __name__ == "__main__":
    main()
