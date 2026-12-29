"""Exercise cumulative C# 1 through 7.2 features with one .NET 10 SDK."""
import argparse
import hashlib
import json
import re
import tempfile
import shutil
import subprocess
from pathlib import Path

HERE = Path(__file__).resolve().parent
LANGUAGES = ("1", "2", "3", "4", "5", "6", "7", "7.1", "7.2")
INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)


def expected(x):
    results = ((x, ~x, x ^ 19, x ^ 19)[x & 3], 3 - x, ~x * 7 + x, 41 - x,
               x + 2, x + 10, ~x ^ 7, -x, x - 59)
    return [((value + 2**31) % 2**32) - 2**31 for value in results]


def run(folder, *args):
    proc = subprocess.run(args, cwd=folder, capture_output=True, timeout=120)
    if proc.returncode or proc.stderr:
        raise RuntimeError(f"{folder}: {proc.stdout!r} {proc.stderr!r}")
    return proc.stdout.decode("utf-8").splitlines()


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def check_previous(command, out, version, names):
    index = LANGUAGES.index(version)
    previous = LANGUAGES[index - 1]
    code = ("CS8022", "CS8023", "CS8024", "CS8025", "CS8026", "CS8059", "CS8107", "CS1738")[index - 1]
    folder = out / version / "downgrade"
    folder.mkdir(parents=True)
    args = [*command, "-target:library", "-define:" + ",".join(names)]
    source = HERE / "Earlier.cs"
    # This Roslyn accepts method group conversion in mode 1 and CallerMemberName
    # in mode 4. Dedicated syntax probes distinguish these two compiler switches.
    controls = {
        "2": "class Check { public static int? Value() { return null; } }",
        "5": ("using System.Threading.Tasks; class Check { public static async Task<int> Value() "
              "{ return await Task.FromResult(1); } }"),
    }
    if version in controls:
        source = folder / "Control.cs"
        source.write_text(controls[version], encoding="utf-8")
        run(folder, *args, "-out:Control.dll", "-langversion:" + version, source)
    failed = subprocess.run([*args, "-out:Previous.dll", "-langversion:" + previous, source],
                            cwd=folder, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=120)
    (folder / "compiler.log").write_bytes(failed.stdout)
    codes = re.findall(r"error (CS\d+):", failed.stdout.decode("utf-8"))
    if failed.returncode != 1 or code not in codes or (folder / "Previous.dll").exists():
        raise ValueError(f"{folder}: expected {code}, got {codes}")
    return code


def verify(hosts, out):
    out.mkdir(parents=True)
    dotnet = Path(shutil.which("dotnet")).resolve()
    sdk, = run(out, dotnet, "--version")
    if not sdk.startswith("10.0."):
        raise ValueError("requires .NET 10 SDK")
    compiler = dotnet.parent / "sdk" / sdk / "Roslyn/bincore/csc.dll"
    pack = dotnet.parent / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    rsp = out / "references.rsp"
    rsp.write_text("".join(f'-r:"{p}"\n' for p in sorted(pack.glob("*.dll"))), encoding="utf-8")
    command = [dotnet, compiler, "-noconfig", "-nostdlib", "-nologo", "-deterministic",
               "-warnaserror", "-utf8output", "-preferreduilang:en-US", "@" + str(rsp)]
    run(out, *command, "-langversion:14", "-out:Oracle.dll", HERE / "Oracle.cs")
    framework = dict(name="Microsoft.NETCore.App", version="10.0.14")
    config = dict(runtimeOptions=dict(tfm="net10.0", framework=framework))
    (out / "Oracle.runtimeconfig.json").write_text(json.dumps(config), encoding="utf-8")
    report = dict(sdk=sdk, reference=framework, source=digest(HERE / "Earlier.cs"),
                  hosts=[digest(host) for host in hosts], assemblies=[])
    report['downgrades'] = {}
    names = []
    for version in LANGUAGES:
        names.append("V" + version.replace(".", ""))
        size = len(names)
        if size > 1:
            report['downgrades'][version] = check_previous(command, out, version, names)
        calls = [f"PASS Earlier::{name} 5" for name in names]
        calls.append(f"NovaCLR priority methods={size} rows={5*size} exceptions=0")
        reference = [["Earlier", name, *(str(expected(x)[i]) for x in INPUTS)]
                     for i, name in enumerate(names)]
        for mode, flag in (("Release", "-optimize+"), ("Debug", "-optimize-")):
            folder = out / version / mode
            folder.mkdir(parents=True)
            run(folder, *command, "-target:library", "-out:Earlier.dll", flag,
                "-langversion:" + version, "-define:" + ",".join(names), HERE / "Earlier.cs")
            original = digest(folder / "Earlier.dll")
            if run(folder, dotnet, "--fx-version", "10.0.14", out / "Oracle.dll") != ["10.0.14"]:
                raise ValueError("unexpected reference runtime")
            tsv = folder / "early.tsv"
            if [line.split("\t") for line in tsv.read_text(encoding="utf-8").splitlines()] != reference:
                raise ValueError(f"{folder}: reference does not match independent expectations")
            for host in hosts:
                if run(folder, host, "Earlier.dll", tsv) != calls:
                    raise ValueError(f"{folder}: incomplete host comparison")
            if original != digest(folder / "Earlier.dll"):
                raise ValueError(f"{folder}: image changed during replay")
            report["assemblies"].append(dict(language=version, config=mode, cases=size,
                                             dll=digest(folder / "Earlier.dll"), expected=digest(tsv)))
            print(version, mode, calls[-1], flush=True)
    if report["hosts"] != [digest(host) for host in hosts]:
        raise ValueError("host changed during verification")
    (out / "summary.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--new-run", action="store_true")
    opts = parser.parse_args()
    out = opts.output.resolve()
    if opts.new_run:
        out.mkdir(parents=True, exist_ok=True)
        out = Path(tempfile.mkdtemp(prefix="early-", dir=out)) / "matrix"
    print("Early language output", out, flush=True)
    verify([opts.native.resolve(strict=True), opts.plain.resolve(strict=True)], out)
