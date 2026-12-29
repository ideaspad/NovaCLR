"""python -B tests/compat/csharp14/verify.py NEW_OUTPUT

Microsoft .NET 10 reference only. Requires an installed 10.0.3xx+ SDK, the
matching .NET 10 reference pack and runtime. Output must not exist. Nonzero
exit retains logs and intermediate files. Use a fresh directory on retry.
"""

import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess


SOURCE = Path(__file__).resolve().parent
EXPECTED_DIAGNOSTICS = {
    "Conditional": {"CS9260"},
    "Constructor": {"CS1073"},
    "Event": {"CS8703"},
    "Extensions": {"CS1513"},
    "Lambdas": {"CS9260"},
    "Names": {"CS9260"},
    "Operators": {"CS9260"},
    "Properties": {"CS9260"},
    "Spans": {"CS1929", "CS0411"},
}


def validate_il(methods):
    entries = {m["method"]: m for m in methods if m["type"] == "Language14"}
    for name, target in {
        "ExtensionProperty": "get_Twice", "ExtensionMethod": "Shift",
        "ExtensionStatic": "Scale", "ExtensionOperator": "op_Addition",
        "FieldProperty": "set_Level", "PartialConstructor": ".ctor",
        "PartialEvent": "remove_Changed", "CompoundAssignment": "op_AdditionAssignment",
        "Increment": "op_DecrementAssignment", "SpanInference": "SelectFirst",
        "SpanReadOnly": "Head", "SpanWritable": "op_Implicit",
        "SpanEmpty": "op_Implicit", "LambdaModifiers": "Invoke",
    }.items():
        row = entries[f"Int32 {name}()"]
        if not any(target in ref["target"] for ref in row["references"]):
            raise ValueError(f"{name} did not reference {target}")
    if entries["Int32 SpanEmpty()"]["catches"] != ["System.IndexOutOfRangeException"]:
        raise ValueError("Missing exact exception handler")
    if entries["Int32 UnboundNameof()"]["references"]:
        raise ValueError("Review nameof lowering")
    if not any("<Level>k__BackingField" in ref["target"]
               for method in methods for ref in method["references"] or []):
        raise ValueError("No compiler-synthesized backing field")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("new_output", type=Path)
    out = parser.parse_args().new_output.resolve()
    out.mkdir(parents=True)
    work = out / "work"
    logs = out / "logs"
    logs.mkdir()
    feed = work / "feed"
    feed.mkdir(parents=True)
    for sub in ("suite", "driver", "package", "app"):
        shutil.copytree(SOURCE / sub, work / sub, ignore=shutil.ignore_patterns("obj", "bin"))
    (work / "NuGet.Config").write_text(
        '<configuration><packageSources><clear/><add key="local" value="feed"/>'
        '</packageSources></configuration>', encoding="utf-8",
    )
    env = os.environ.copy()
    env.pop("LIB", None)
    env.update(DOTNET_CLI_UI_LANGUAGE="en-US", DOTNET_NOLOGO="1",
               NUGET_PACKAGES=str(work / "packages"), Platform="AnyCPU")
    dotnet = Path(shutil.which("dotnet") or "dotnet").resolve(strict=True)

    def run(label, directory, *args, reject=False):
        result = subprocess.run([dotnet, *args], cwd=directory, env=env, timeout=180,
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        (logs / (label + ".txt")).write_bytes(result.stdout)
        text = result.stdout.decode("utf-8", errors="replace")
        if (result.returncode != 0) != reject:
            raise RuntimeError(f"Unexpected {label} exit {result.returncode}\n{text}")
        return text.strip()

    sdk = run("sdk", work, "--version")
    if not re.fullmatch(r"10\.0\.[3-9]\d\d", sdk):
        raise ValueError(f"File include directive requires SDK 10.0.300 or newer in 10.0, got {sdk}")
    print("Microsoft .NET reference SDK", sdk, flush=True)
    flags = ("-c", "Release", "-p:NuGetAudit=false", "-v:q")
    run("build", work / "driver", "build", *flags)
    binaries = work / "driver/bin/Release/net10.0"
    result = json.loads(run("reference", binaries, "Reference.dll"))
    dll = binaries / "CSharp14.dll"
    if hashlib.sha256(dll.read_bytes()).hexdigest().upper() != result["sha256"]:
        raise ValueError("Inspected DLL differs from delivered DLL")
    expected = {}
    for line in (SOURCE / "expected.tsv").read_text(encoding="utf-8").splitlines():
        name, value = line.split("\t")
        if name in expected:
            raise ValueError(f"Duplicate expected method {name}")
        expected[name] = int(value)
    if not expected or expected != result["results"]:
        raise ValueError(f"Reference mismatch: {result['results']}")
    validate_il(result["methods"])
    print(result["runtime"], result["sha256"], len(expected), "methods OK", flush=True)

    # Isolate the feature groups so a parse error in one cannot hide another.
    compiler = dotnet.parent / "sdk" / sdk / "Roslyn/bincore/csc.dll"
    ref_root = dotnet.parent / "packs/Microsoft.NETCore.App.Ref"
    pack = max((p for p in ref_root.glob("10.0.*") if p.name.split(".")[-1].isdigit()),
               key=lambda p: int(p.name.split(".")[-1]))
    refs = pack / "ref/net10.0"

    def downgrade(name):
        source = work / "suite" / (name + ".cs")
        args = (compiler, "-nologo", "-noconfig", "-nostdlib", "-target:library", "-nullable:enable",
                "-r:" + str(refs / "System.Runtime.dll"), "-r:" + str(refs / "System.Collections.dll"))
        run(name + "-14", work, *args, "-langversion:14", source)
        text = run(name + "-13", work, *args, "-langversion:13", source, reject=True)
        codes = set(re.findall(r"error (CS\d+):", text))
        if not EXPECTED_DIAGNOSTICS[name] <= codes:
            raise ValueError(f"Unexpected C# 13 diagnostics in {name}: {codes}")
        return name, sorted(codes)

    with ThreadPoolExecutor(max_workers=3) as pool:
        result["csharp13"] = dict(pool.map(downgrade, EXPECTED_DIAGNOSTICS))
    print("C# 13 isolated refusals", len(result["csharp13"]), flush=True)

    # A real file app consumes a local NuGet package, project and source include.
    run("pack", work / "package", "pack", *flags, "-o", feed)
    run("file-build", work / "app", "build", "FileApp.cs", *flags, "-o", work / "file-bin")
    value = run("file-run", work / "file-bin", "FileApp.dll")
    if value != "70":
        raise ValueError(f"File app output: {value}")
    print("SDK file app", value, flush=True)
    result.update(sdk=sdk, compiler_ref_pack=pack.name, file_app=int(value),
                  executor="Microsoft .NET", novaclr={k: "NOT_RUN" for k in expected})
    (out / "reference.json").write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    shutil.copyfile(dll, out / "CSharp14.dll")
    shutil.copyfile(SOURCE / "expected.tsv", out / "cases.tsv")


if __name__ == "__main__":
    main()
