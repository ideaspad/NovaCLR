"""Verify dynamic assembly requests with an explicitly populated NovaCLR registry.

python -B tests/compat/registered_identity/verify.py --host EXE [--out NEW]
The .NET reference and the explicit registry policy are logged separately.
"""
import argparse
import csv
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
PINS = HERE.parents[2] / "docs/evidence/bcl-signed/icall-inputs.sha256"
FILES = ("System.Runtime", "System.Private.CoreLib")
PHASES = ("bare", "runtime", "both", "duplicate-runtime", "reset", "core", "reloaded", "duplicate-core")
INPUTS = (17, -9)
SENTINEL = 0x36594371
MISSING = "System.IO.FileNotFoundException"
AMBIGUOUS = "System.IO.FileLoadException"


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def run(command, cwd, label, timeout=180):
    stdout = cwd / (label + ".tsv")
    stderr = cwd / (label + ".log")
    with stdout.open("wb") as output, stderr.open("wb") as errors:
        result = subprocess.run(command, cwd=cwd, timeout=timeout, stdout=output, stderr=errors)
    require(result.returncode == 0, f"{label} failed with {result.returncode}, see {stdout} and {stderr}")
    return [line.split("\t") for line in stdout.read_text(encoding="utf-8").splitlines()]


def build(out, name, source, executable=False):
    folder = out / name
    folder.mkdir()
    project = folder / (name + ".csproj")
    mode = "Exe" if executable else "Library"
    project.write_text("<Project Sdk=\"Microsoft.NET.Sdk\"><PropertyGroup>"
                       "<TargetFramework>net10.0</TargetFramework><LangVersion>14.0</LangVersion>"
                       "<ImplicitUsings>enable</ImplicitUsings><Nullable>enable</Nullable>"
                       "<UseAppHost>false</UseAppHost><NuGetAudit>false</NuGetAudit>"
                       f"<OutputType>{mode}</OutputType></PropertyGroup></Project>", encoding="utf-8")
    (folder / (name + ".cs")).write_text(source, encoding="utf-8", newline="\n")
    run(["dotnet", "build", project, "-c", "Release", "--nologo"], out, "build-" + name)
    return folder / "bin/Release/net10.0" / (name + ".dll")


def framework():
    output = subprocess.check_output(["dotnet", "--list-runtimes"], text=True, timeout=60)
    prefix = "Microsoft.NETCore.App 10.0.14 ["
    roots = [Path(row[len(prefix):-1]) for row in output.splitlines()
             if row.startswith(prefix) and row.endswith("]")]
    require(len(roots) == 1, "need .NET 10.0.14 win-x64")
    pins = {k: v for v, k in (row.split("  ") for row in PINS.read_text(encoding="ascii").splitlines())}
    images = [roots[0] / "10.0.14" / (name + ".dll") for name in FILES]
    for path in images:
        require(digest(path) == pins[path.name], "wrong framework file " + path.name)
    return images


def make_caller(rows, out):
    definitions = {row[1]: row for row in rows if row[0] == "image"}
    require(tuple(definitions) == FILES, "unexpected implementation inventory")
    code = ["using System.Reflection;", "using System.Runtime.Loader;", "namespace Registered;",
            "public static class Entry", "{"]
    entries = {}

    def add(method, target, kind, expression, request=""):
        require(method not in entries, "duplicate method")
        entries[method] = target, kind, request
        code.append(f"    public static int {method}(int x) => {expression} ? x ^ 81 : -1234567;")

    for image, key in zip(FILES, ("Runtime", "Core"), strict=True):
        _, _, full, _, count = definitions[image]
        refs = [row[3] for row in rows if row[:2] == ["ref", image]]
        require(int(count) == len(refs), "missing AssemblyRef rows")
        version = full.replace("Version=10.0.0.0", "Version=11.0.0.0")
        token = full.split("PublicKeyToken=")[0] + "PublicKeyToken=0123456789abcdef"
        require(full != version and token != full, "unexpected implementation identity")
        expected = json.dumps(full)
        for path, form in (("Load", "Assembly.Load({})"),
                           ("LoadByName", "Assembly.Load(new AssemblyName({}))"),
                           ("Default", "AssemblyLoadContext.Default.LoadFromAssemblyName(new AssemblyName({}))")):
            for kind, request in (("Simple", image), ("Full", full), ("Lower", image.lower()),
                                  ("LowerFull", full.replace(image, image.lower())),
                                  ("Version", version), ("Token", token)):
                load = form.format(json.dumps(request))
                prop = "GetName().FullName" if kind in {"Full", "LowerFull"} else "FullName"
                add(key + path + kind, key, kind, f"{load}.{prop} == {expected}", request)
            load = form.format(json.dumps(image))
            add(key + path + "Name", key, "Name", f"{load}.GetName().FullName == {expected}", image)
            add(key + path + "Count", key, "Count", f"{load}.GetReferencedAssemblies().Length == {count}", image)
            for index, reference in enumerate(refs):
                compare = f"{load}.GetReferencedAssemblies()[{index}].FullName == {json.dumps(reference)}"
                add(key + path + f"Ref{index}", key, "Ref", compare, image)
    missing = "NovaCLR.Registered.Missing"
    add("MissingLoad", "None", "Missing", f'Assembly.Load("{missing}").FullName != null', missing)
    add("MissingLoadByName", "None", "Missing",
        f'Assembly.Load(new AssemblyName("{missing}")).FullName != null', missing)
    add("MissingDefault", "None", "Missing",
        f'AssemblyLoadContext.Default.LoadFromAssemblyName(new AssemblyName("{missing}")).FullName != null', missing)
    entries["Recovery"] = "Self", "Control", ""
    code.extend(("    public static int Recovery(int x) => x ^ 81;", "}"))
    with (out / "requests.tsv").open("w", encoding="utf-8", newline="") as stream:
        csv.writer(stream, delimiter="\t", lineterminator="\n").writerows((k, *v) for k, v in entries.items())
    return build(out, "IdentityCalls", "\n".join(code) + "\n"), entries


def check_oracle(rows, entries):
    expected = [(name, str(x)) for name in entries for x in INPUTS]
    require([(row[0], row[2]) for row in rows] == expected, "missing or reordered reference calls")
    observations = {}
    for name, token, value, output, error in rows:
        _, kind, _ = entries[name]
        require((error in (MISSING, AMBIGUOUS) and not output) or
                (not error and output == str(int(value) ^ 81)), f"wrong .NET identity for {name}")
        if kind == "Missing":
            require(error == MISSING, f"unexpected .NET resolution of {name}")
        elif kind not in ("Version", "Token"):
            require(not error, f".NET rejected {name}")
        require(observations.setdefault(name, (token, error)) == (token, error), "unstable reference")
    return observations


def policy(phase, target, kind):
    if target == "Self":
        return ""
    if kind in ("Missing", "Version", "Token"):
        return MISSING
    if phase in ("bare", "reset") or (phase in ("runtime", "core") and target.lower() != phase):
        return MISSING
    return AMBIGUOUS if phase == "duplicate-" + target.lower() else ""


def compare(out, rows, entries, oracle):
    expected = [(phase, name, mode) for phase in PHASES for name in entries for mode in ("single", "batch")]
    require([tuple(row[:3]) for row in rows] == expected, "missing or reordered NovaCLR calls")
    failures = []
    with (out / "policy.tsv").open("w", encoding="utf-8", newline="") as stream:
        writer = csv.writer(stream, delimiter="\t", lineterminator="\n")
        writer.writerow(("phase", "method", "mode", "dotnet", "explicit", "status", "match"))
        for phase, name, mode, status, first, second, diagnostic in rows:
            target, kind, _ = entries[name]
            token, actual = oracle[name]
            wanted = policy(phase, target, kind)
            if wanted:
                ok = (status == "6" and int(first) == int(second) == SENTINEL
                      and f"0x{token} IL_" in diagnostic and f": {wanted} " in diagnostic
                      and f"[IdentityCalls.dll!Registered.Entry.{name}]" in diagnostic)
            else:
                ok = (status == "0" and not diagnostic and int(first) == (INPUTS[0] ^ 81)
                      and int(second) == ((INPUTS[1] ^ 81) if mode == "batch" else SENTINEL))
            writer.writerow((phase, name, mode, actual or "value", wanted or "value", status, int(ok)))
            if not ok:
                failures.append((phase, name, mode, wanted or "value", status, first, second, diagnostic))
    with (out / "failures.tsv").open("w", encoding="utf-8", newline="") as stream:
        csv.writer(stream, delimiter="\t", lineterminator="\n").writerows(failures)
    print(f"NovaCLR {len(rows) - len(failures)}/{len(rows)} explicit registration checks")
    require(not failures, f"first discrepancy {failures[:1]}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", type=Path, required=True)
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    if args.out:
        out = args.out.resolve()
        out.mkdir(parents=True)
    else:
        out = Path(tempfile.mkdtemp(prefix="registered-", dir=Path.cwd()))
    print("Registered identity output", out, flush=True)
    os.environ.pop("LIB", None)
    os.environ.pop("Platform", None)
    (out / "global.json").write_text('{"sdk":{"version":"10.0.403","rollForward":"disable"}}', encoding="ascii")
    host = args.host.resolve()
    images = framework()
    reference = build(out, "Oracle", (HERE / "Oracle.cs").read_text(encoding="utf-8"), True)
    command = ["dotnet", "exec", "--fx-version", "10.0.14", reference]
    catalog = run([*command, *images], out, "inventory")
    caller, entries = make_caller(catalog, out)
    observations = check_oracle(run([*command, caller], out, "oracle"), entries)
    inputs = {path: digest(path) for path in [host, caller, reference, *images]}
    rows = run([host, caller, *images, *entries], out, "native", 420)
    require(all(digest(path) == sha for path, sha in inputs.items()), "inputs changed during run")
    with (out / "inputs.sha256").open("w", encoding="ascii", newline="") as stream:
        for path, sha in inputs.items():
            stream.write(f"{sha}  {path.name}\n")
    compare(out, rows, entries, observations)


if __name__ == "__main__":
    main()
