"""Local R4 -> Release-only candidate -> R4 exercise on Windows x64.

No installation, signing, approval, process replacement or system state rollback.
Use only trusted pinned inputs. See release_sdk.txt.
"""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import uuid

HERE = Path(__file__).resolve().parent
HOST = HERE / "release_rollback_host.c"
sys.path.insert(0, str(HERE))
import pack  # noqa: E402
import release_sdk as sdk  # noqa: E402
from release_sdk import digest, require  # noqa: E402

CASES = "8d3b4d87a0b0453bf96a4be896d2e06485eb28954aee5f1538c9aaebd1c148d3"
FRAMEWORK = {
    "System.Private.CoreLib.dll": "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28",
    "System.Runtime.dll": "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445",
    "System.Collections.dll": "78d429a901a73a09cda6037befaa56b79bfa557000b2a69ba1c1210253c0b21d",
}


def record(path, info):
    path.write_bytes(sdk.encode(info))


def isolated_environment(work, compiler=None):
    # No repository, SDK, active process or application configuration is used
    # by the host. Only Windows and the selected compiler's system roots remain.
    windows = Path(os.environ["SystemRoot"])
    env = {"SystemRoot": str(windows), "WINDIR": str(windows),
           "PATH": str(windows / "System32"), "TEMP": str(work), "TMP": str(work)}
    if compiler:
        roots = [Path(os.environ[n]).resolve() for n in ("VCToolsInstallDir", "WindowsSdkDir")]
        require(compiler.is_relative_to(roots[0]), "compiler outside selected MSVC toolset")
        env["PATH"] = str(compiler.parent) + os.pathsep + env["PATH"]
        for key in ("INCLUDE", "LIB"):
            entries = [Path(p).resolve() for p in os.environ[key].split(os.pathsep) if p]
            env[key] = os.pathsep.join(str(p) for p in entries if any(p.is_relative_to(r) for r in roots))
    return env


def execute(work, name, args, env, expected=0):
    with (work / (name + ".stdout")).open("wb") as out, (work / (name + ".stderr")).open("wb") as err:
        with subprocess.Popen(args, cwd=work, stdin=subprocess.DEVNULL, stdout=out, stderr=err, env=env) as proc:
            try:
                status = proc.wait(timeout=90)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()
                raise
    record(work / (name + ".json"), {"command": [str(a) for a in args], "pid": proc.pid,
                                   "exit": status, "expected": expected})
    require(status == expected, f"{name} exit {status}, expected {expected}; see {work}")
    return (work / (name + ".stdout")).read_text(encoding="utf-8", errors="replace").splitlines()


def link(work, prefix, generation):
    compiler = Path(shutil.which("cl.exe") or "").resolve()
    env = isolated_environment(work, compiler)
    header = prefix / "include/novaclr/api.h"
    library = prefix / "lib/novaclr.lib"
    shutil.copyfile(HOST, work / "host.c")
    execute(work, "link", [compiler, "/nologo", "/TC", "/std:c11", "/W4", "/WX", "/utf-8",
            "/MD", "/O2", f"/DGENERATION={generation}", "/I", prefix / "include",
            "/sourceDependencies", "deps.json",
            "host.c", "/Fe:host.exe", "/link", "/MACHINE:X64", "/INCREMENTAL:NO", "/MAP:host.map",
            library, "bcrypt.lib"], env)
    included = json.loads((work / "deps.json").read_text(encoding="utf-8-sig"))["Data"]["Includes"]
    headers = [Path(p).resolve() for p in included]
    roots = [Path(p) for p in env["INCLUDE"].split(os.pathsep)]
    require(header in headers and all(p == header or any(p.is_relative_to(r) for r in roots) for p in headers),
            "consumer header escaped selected package and toolchain")
    symbols = (work / "host.map").read_text(errors="replace")
    require(any("ncr_query" in line and "novaclr:" in line.lower() for line in symbols.splitlines()),
            "ncr_query not resolved from the static library")
    dump = execute(work, "imports", [compiler.with_name("dumpbin.exe"), "/nologo",
                                    "/dependents", "host.exe"], env)
    imports = [s.strip().lower() for s in dump if s.strip().lower().endswith(".dll")]
    require(imports and all(re.fullmatch(r"(?:kernel32|bcrypt|ucrtbased?|api-ms-win-crt-[a-z0-9-]+|"
                                         r"(?:msvcp|vcruntime)140(?:_[0-9]+)?d?)\.dll", name)
                            for name in imports), f"unexpected host imports {imports}")
    return imports


def unchanged(prefix, hashes):
    actual = {p.relative_to(prefix).as_posix(): digest(p.read_bytes())
              for p in prefix.rglob("*") if p.is_file()}
    require(actual == hashes, "extracted SDK changed")


def activate(directory, name, pin, files, inputs, previous):
    work = directory / name
    work.mkdir()
    prefix = work / "installed SDK"
    hashes = {p: digest(data) for p, data in files.items()}
    pack.extract(files, prefix)
    unchanged(prefix, hashes)
    for dll, data in inputs.items():
        (work / dll).write_bytes(data)
    generation = "g" + uuid.uuid4().hex
    imports = link(work, prefix, generation)
    unchanged(prefix, hashes)
    env = isolated_environment(work)
    host = work / "host.exe"
    stale = execute(work, "stale", [host, previous, generation, "normal"], env, 22)
    require(stale == ["host generation mismatch"], "stale generation touched runtime")
    candidate = name == "candidate"
    action = "rollback" if candidate else "normal"
    lines = execute(work, "host", [host, generation, previous, action], env, 23 if candidate else 0)
    expected = ["stale context image method rejected", "prior generation refused by host",
                "Clamp 0 4 10", "Statics 112 324", "Interior 37 INT32_MIN", "bad argument before execution"]
    if candidate:
        expected.append("simulated downstream failure")
    expected.append("drained 1 closed")
    require(lines == expected, f"unexpected host transcript in {work}")
    unchanged(prefix, hashes)
    require(all((work / n).read_bytes() == data for n, data in inputs.items()), "external inputs changed")
    return dict(package=pin, generation=generation, rejected_generation=previous, stale_exit=22,
                lines=lines, header=hashes["include/novaclr/api.h"], library=hashes[sdk.LIB],
                host=digest(host.read_bytes()), imports=imports, host_exit=23 if candidate else 0)


def candidate_inputs(source, files, private):
    manifest = sdk.source_manifest(source, sdk.TOOL in files)
    expected = "".join(f"{manifest[name]}  {name}\n" for name in sorted(manifest)).encode()
    require(private["source.sha256"] == expected, "wrong candidate source revision")
    for name in ("include/novaclr/api.h", "LICENSE", "consumer/main.c", "consumer/CMakeLists.txt"):
        key = "tests/kernel/" + name if name.startswith("consumer/") else name
        require(digest(files[name]) == manifest[key], f"wrong source copy {name}")
    if sdk.TOOL in files:
        for name in sdk.OPTION[1:]:
            require(digest(files[name]) == manifest["src/aot/" + Path(name).name], "wrong generator header")
    notices = (HERE / "release_notices.txt").read_bytes() + b"\n" + (source / "THIRD_PARTY_NOTICES.txt").read_bytes()
    require(files["THIRD_PARTY_NOTICES.txt"] == notices, "wrong distribution notices")
    return len(manifest)


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    for name in ("source", "prior", "sdk", "symbols", "cases", "framework", "out"):
        cli.add_argument("--" + name, type=lambda p: Path(p).resolve(), required=True)
    for name in ("prior-sha256", "sha256", "symbols-sha256"):
        cli.add_argument("--" + name, type=str.lower, required=True)
    args = cli.parse_args()
    require(not args.out.exists() and not args.out.is_relative_to(args.source), "new external directory required")
    require(args.sha256 != args.prior_sha256, "candidate and baseline must differ")
    older = pack.verify(args.prior.read_bytes(), "R4", args.prior_sha256)
    prior = {n[len("Release/"):]: data for n, data in older.items() if n.startswith("Release/")}
    require(set(prior) == set(sdk.BASE), "expected a plain R4 Release installation")
    files = sdk.read(args.sdk, args.sha256, (*sdk.BASE, *sdk.DOCS), sdk.OPTION)
    private = sdk.read(args.symbols, args.symbols_sha256, sdk.SYMBOLS, ("ncr_aot.pdb",))
    sdk.inspect(files, private, args.sha256, sdk.pdb_info)
    count = candidate_inputs(args.source, files, private)
    inputs = {"KernelCases.dll": args.cases.read_bytes()}
    inputs.update({dll: (args.framework / dll).read_bytes() for dll in FRAMEWORK})
    expected = {"KernelCases.dll": CASES, **FRAMEWORK}
    require({n: digest(data) for n, data in inputs.items()} == expected, "wrong external input")
    args.out.mkdir()
    baseline = activate(args.out, "baseline", args.prior_sha256, prior, inputs, "none")
    trial = activate(args.out, "candidate", args.sha256, files, inputs, baseline["generation"])
    restored = activate(args.out, "restored", args.prior_sha256, prior, inputs, trial["generation"])
    for key in ("package", "library", "header", "lines", "imports"):
        require(baseline[key] == restored[key], "rollback drift " + key)
    for key in ("host", "generation"):
        require(len({part[key] for part in (baseline, trial, restored)}) == 3, "reused " + key)
    record(args.out / "rollback.json", dict(baseline=baseline, candidate=trial, restored=restored,
           source_files=count, inputs=expected, symbols=args.symbols_sha256,
           host_source=digest(HOST.read_bytes()), driver=digest(Path(__file__).read_bytes()),
           scope="local C11 host rehearsal only", published=False))
    print("PASS local R4 / Release candidate / R4, three independent host links. No production recovery claim.")


if __name__ == "__main__":
    main()
