"""Run the default TASK-077 checks independently on a trusted local build."""

import argparse
import json
from pathlib import Path
import shutil
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from observe import CONFIGS, FRAMEWORK, check, sha

PROFILES = ("default", "r9-c2")


def snapshot(root):
    paths = [root / "CMakeLists.txt"]
    for folder in ("src", "cmake", "include", "tests/kernel", "docs/examples"):
        paths += [p for p in (root / folder).rglob("*") if p.is_file() and "__pycache__" not in p.parts]
    return {p.relative_to(root).as_posix(): sha(p) for p in sorted(paths)}


def tasks(root, work, dn, cfg):
    sdk = work / f"sdk-{cfg}"
    cases = work / "ref/original/KernelCases.dll"
    probe = work / "ref/Probe.dll"
    yield from installed_tasks(root, sdk, dn, cfg, cases, probe)


def installed_tasks(root, sdk, dn, cfg, cases, probe, profile="default"):
    check(profile in PROFILES, f"unsupported profile: {profile}")
    fx = dn.parent / "shared/Microsoft.NETCore.App/10.0.14"
    public = ["-Prefix", sdk, "-Dotnet", dn, "-Configuration", cfg]
    src = ["-SourceRoot", root]
    r9 = ["-Profile", "R9C2"] if profile == "r9-c2" else []
    yield "original", "framework/run.ps1", public + ["-Stage", "R5", "-Cases", cases]
    yield "novel", "novel/run.ps1", public + ["-Case", "R5"]
    yield "fill", "fill/run.ps1", public + src + r9
    yield "collections", "collections/run.ps1", public + src + ["-Cases", cases]
    for name in ("All", "Assignment", "Resize"):
        yield name.lower(), "vm/transfer/run.ps1", public + ["-Case", name] + r9
    yield "clone", "vm/verify_clone.ps1", [
        "-Source", root, "-Library", sdk / "lib/novaclr.lib", "-Framework", fx, "-Configuration", cfg]
    yield "capabilities", "fill/verify_capabilities.ps1", public + src
    yield "termination", "termination/verify_termination.ps1", public + src
    if cfg == "Release":
        yield "calls", "calls/run.ps1", public + ["-Cases", cases, "-Probe", probe]


def inputs(root, work, dn, cfg):
    sdk = work / f"sdk-{cfg}"
    build = work / f"build-{cfg}"
    fx = dn.parent / "shared/Microsoft.NETCore.App/10.0.14"
    lib = sdk / "lib/novaclr.lib"
    header = sdk / "include/novaclr/api.h"
    check(sha(lib) == sha(build / "novaclr.lib"), "wrong SDK library")
    check(sha(header) == sha(root / "include/novaclr/api.h"), "wrong SDK header")
    cache = dict(line.split("=", 1) for line in (build / "CMakeCache.txt").read_text().splitlines()
                 if "=" in line and not line.startswith(("#", "//")))
    cases = work / "ref/original/KernelCases.dll"
    probe = work / "ref/Probe.dll"
    check(cache["CMAKE_BUILD_TYPE:STRING"] == cfg, "wrong build type")
    for key, path in (("CMAKE_HOME_DIRECTORY:INTERNAL", root), ("NOVACLR_CASES:FILEPATH", cases),
                      ("NOVACLR_PROBE:FILEPATH", probe), ("NOVACLR_FRAMEWORK_DIR:PATH", fx)):
        check(Path(cache[key]).resolve() == path, f"CMake mismatch: {key}")
    return installed_inputs(root, sdk, dn, cases, probe, (build / "CMakeCache.txt",))


def installed_inputs(root, sdk, dn, cases, probe, extra=()):
    fx = dn.parent / "shared/Microsoft.NETCore.App/10.0.14"
    lib = sdk / "lib/novaclr.lib"
    header = sdk / "include/novaclr/api.h"
    check(sha(header) == sha(root / "include/novaclr/api.h"), "wrong SDK header")
    tools = [Path(shutil.which(name)) for name in ("cl.exe", "link.exe")]
    shell = subprocess.check_output(["pwsh", "-NoProfile", "-Command", "[Environment]::ProcessPath"])
    tools.append(Path(shell.decode("utf-8-sig").strip()))
    return {str(p): sha(p) for p in (
        lib, header, cases, probe, dn, dn.parent / "sdk/10.0.403/Roslyn/bincore/csc.dll",
        *extra, *(fx / file for file in FRAMEWORK), *tools)}


def command(root, script, args, target):
    return list(map(str, ["pwsh", "-NoLogo", "-NoProfile", "-File",
                          root / "tests/kernel" / script, *args, "-OutDir", target]))


def outputs(folder):
    if folder.name.startswith("required-"):
        return {p.relative_to(folder).as_posix(): sha(p) for p in sorted(folder.rglob("*")) if p.is_file()}
    return {p.name: sha(p) for p in sorted(folder.iterdir()) if p.is_file()}


def run(root, work, dn, out, cfg):
    return run_jobs(root, out, cfg, inputs(root, work, dn, cfg), tasks(root, work, dn, cfg))


def run_jobs(root, out, cfg, hashes, jobs):
    out.mkdir(parents=True, exist_ok=True)
    source = snapshot(root)
    manifest = out / f"source-{cfg}.json"
    with manifest.open("x", encoding="utf-8") as stream:
        json.dump(source, stream, indent=2)
    failed = False
    with (out / f"commands-{cfg}.jsonl").open("x", encoding="utf-8") as log:
        for name, script, args in jobs:
            tag = f"{name}-{cfg}"
            folder = out / tag
            check(not folder.exists(), f"output exists: {folder}")
            cmd = command(root, script, args, folder)
            stdout, stderr = out / f"{tag}.stdout", out / f"{tag}.stderr"
            with stdout.open("xb") as sout, stderr.open("xb") as serr:
                try:
                    code = subprocess.run(cmd, cwd=root, stdout=sout, stderr=serr, timeout=1200).returncode
                except subprocess.TimeoutExpired:
                    code = None
            changed = [p for p, digest in hashes.items() if sha(Path(p)) != digest]
            row = dict(tag=tag, command=cmd, inputs=hashes, source=sha(manifest), changed=changed, code=code,
                       stdout=sha(stdout), stderr=sha(stderr), outputs=outputs(folder) if folder.exists() else {})
            print(json.dumps(row), file=log, flush=True)
            print(tag, code, flush=True)
            failed |= bool(changed or code != 0)
    check(snapshot(root) == source, "source drift")
    return 3 if failed else 0


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("source", "work", "dotnet", "out"):
        parser.add_argument("--" + arg, type=lambda x: Path(x).resolve(), required=True)
    parser.add_argument("--config", choices=CONFIGS, required=True)
    use = parser.parse_args()
    raise SystemExit(run(use.source, use.work, use.dotnet, use.out, use.config))
