"""Offline package rollback drill. Run only on locally built, trusted archives."""

import argparse
import hashlib
import io
import json
import os
from pathlib import Path, PureWindowsPath
import re
import shutil
import subprocess
import tempfile
import uuid
import zipfile


PINNED = {
    0: "583b70dac963f869fe4babc6e810182c0cbdb796d83175a6049c6f04d98411d3",
    1: "b99ddb5ccf3abb31d3794a7f62e97268bc804cdcb3d72cc9cf55305fb70b5994",
    2: "2e356b00b19b789ea15a822209c48182892e2d40adf96432960ea7fdd00d0f73",
}
CASES = "8d3b4d87a0b0453bf96a4be896d2e06485eb28954aee5f1538c9aaebd1c148d3"
FRAMEWORK = {
    "System.Private.CoreLib.dll": "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28",
    "System.Runtime.dll": "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445",
    "System.Collections.dll": "78d429a901a73a09cda6037befaa56b79bfa557000b2a69ba1c1210253c0b21d",
}


def digest(data):
    return hashlib.sha256(data).hexdigest()


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def record(path, info):
    path.write_text(json.dumps(info, indent=2) + "\n", encoding="utf-8")


def check_archive(raw, pin):
    require(digest(raw) == pin, "archive SHA-256 mismatch")


def unpack(path, level, pin, target):
    # Read once, verify before parsing, and never execute bundled build scripts.
    raw = path.read_bytes()
    check_archive(raw, pin)
    files = {}
    names = set()
    target.mkdir()
    with zipfile.ZipFile(io.BytesIO(raw)) as archive:
        for entry in archive.infolist():
            name = entry.filename
            parts = name.split("/")
            require(not entry.is_dir() and "\\" not in name and ":" not in name and
                    all(part and not part.endswith((" ", ".")) and
                        not PureWindowsPath(part).is_reserved() for part in parts) and
                    name.casefold() not in names, f"invalid archive member {name}")
            names.add(name.casefold())
            out = target.joinpath(*parts)
            out.parent.mkdir(parents=True, exist_ok=True)
            content = archive.read(entry)
            files[name] = digest(content)
            with out.open("xb") as stream:
                stream.write(content)
    # R0 covers all files. The R1 and R2 manifests cover just sources/.
    # The independent ZIP digest above covers installed headers and libraries too.
    manifest = f"R{level}-SHA256SUMS.txt" if level else "SHA256SUMS.txt"
    prefix = "sources/" if level else ""
    rows = {}
    for line in (target / manifest).read_text(encoding="utf-8-sig").splitlines():
        checksum, relative = line.split("  ", 1)
        key = prefix + relative
        require(key not in rows, "duplicate checksum row")
        rows[key] = checksum.lower()
    expected = {n: h for n, h in files.items() if n.startswith(prefix) and n != manifest}
    require(rows and rows == expected, "manifest coverage or digest mismatch")
    for name in ("LICENSE", "THIRD_PARTY_NOTICES.txt", "README.md", "consumer/main.c"):
        require(name in files, f"missing package file {name}")
    for cfg in ("Debug", "Release"):
        for item in ("include/novaclr/api.h", "lib/novaclr.lib"):
            require(f"{cfg}/{item}" in files, f"missing {cfg}/{item}")
        if level:
            require(files[f"{cfg}/include/novaclr/api.h"] == files["sources/include/novaclr/api.h"],
                    "archive header differs from its source header")
    record(target.parent / "inventory.json", files)
    return files


def verify_tree(package, expected):
    actual = {p.relative_to(package).as_posix(): digest(p.read_bytes())
              for p in package.rglob("*") if p.is_file()}
    require(actual == expected, "extracted package changed")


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


def link(work, prefix, level, cfg, generation):
    compiler = Path(shutil.which("cl.exe") or "").resolve()
    env = isolated_environment(work, compiler)
    header = prefix / "include/novaclr/api.h"
    library = prefix / "lib/novaclr.lib"
    shutil.copyfile(Path(__file__).with_name("host.c"), work / "host.c")
    options = ["/MDd", "/Od", "/RTC1"] if cfg == "Debug" else ["/MD", "/O2"]
    execute(work, "link", [compiler, "/nologo", "/TC", "/std:c11", "/W4", "/WX", "/utf-8",
            *options, f"/DSTAGE={level}", f"/DGENERATION={generation}", "/I", prefix / "include",
            "/sourceDependencies", "deps.json",
            "host.c", "/Fe:host.exe", "/link", "/MACHINE:X64", "/INCREMENTAL:NO", "/MAP:host.map",
            library, *(["bcrypt.lib"] if level >= 3 else [])], env)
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


def activate(root, args, name, level, pin, previous):
    work = root / name
    work.mkdir()
    package = work / "package"
    path = args.packages / f"NovaCLR-R{level}-win-x64-msvc.zip"
    files = unpack(path, level, pin, package)
    verify_tree(package, files)
    prefix = package / args.configuration
    inputs = {}
    if level:
        inputs["KernelCases.dll"] = (args.cases, CASES)
    if level >= 3:
        for dll, expected in FRAMEWORK.items():
            inputs[dll] = (args.framework / dll, expected)
    for dll, (source, expected) in inputs.items():
        data = source.read_bytes()
        require(digest(data) == expected, f"wrong external input {dll}")
        (work / dll).write_bytes(data)
    generation = "g" + uuid.uuid4().hex
    imports = link(work, prefix, level, args.configuration, generation)
    verify_tree(package, files)
    stale = execute(work, "stale", [work / "host.exe", previous, generation, "normal"],
                    isolated_environment(work), 22)
    require(stale == ["host generation mismatch"], "stale generation touched the runtime")
    candidate = name == "candidate"
    action = "rollback" if candidate else "normal"
    lines = execute(work, "host", [work / "host.exe", generation, previous, action],
                    isolated_environment(work), 23 if candidate else 0)
    expected = ["stale context image method rejected" if level else "stale context rejected",
                "prior generation refused by host", "Clamp 0 4 10" if level else "lifecycle only"]
    if level >= 2:
        expected.append("Statics 112 324")
    if level >= 3:
        expected.append("Interior 37 INT32_MIN")
    expected.append("bad argument before execution" if level else "second create refused")
    if candidate:
        expected.append("simulated downstream failure")
    expected.append("drained 1 closed")
    require(lines == expected, f"unexpected host transcript in {work}")
    verify_tree(package, files)
    return {"level": level, "generation": generation, "package": pin, "lines": lines, "imports": imports,
            "rejected_generation": previous, "stale_exit": 22,
            "library": digest((prefix / "lib/novaclr.lib").read_bytes()),
            "header": digest((prefix / "include/novaclr/api.h").read_bytes()),
            "host": digest((work / "host.exe").read_bytes()),
            "inputs": {dll: item[1] for dll, item in inputs.items()}}


def rejected(test, reason):
    try:
        test()
    except ValueError as exc:
        if str(exc) == reason:
            return reason
        raise
    raise ValueError(f"missing refusal: {reason}")


def drill(args, root):
    old, new = map(int, args.pair.split("-"))
    pins = PINNED.copy()
    if new == 5:
        require(args.framework and args.r5_sha256 and re.fullmatch("[0-9a-fA-F]{64}", args.r5_sha256),
                "R5 needs --framework and an independent --r5-sha256")
        pins[5] = args.r5_sha256.lower()
    baseline = activate(root, args, "baseline", old, pins[old], "none")
    candidate_zip = args.packages / f"NovaCLR-R{new}-win-x64-msvc.zip"
    broken = bytearray(candidate_zip.read_bytes())
    broken[-1] ^= 1
    damage = rejected(lambda: check_archive(broken, pins[new]), "archive SHA-256 mismatch")
    # Alter only a private, unused extraction. Neither a damaged archive nor
    # a mismatched static library is linked into a running process.
    trial = root / "mixed"
    trial.mkdir()
    inventory = unpack(candidate_zip, new, pins[new], trial / "package")
    library = Path(args.configuration) / "lib" / "novaclr.lib"
    shutil.copyfile(root / "baseline/package" / library, trial / "package" / library)
    mixed = rejected(lambda: verify_tree(trial / "package", inventory), "extracted package changed")
    record(root / "refusals.json", {"damaged": damage, "mixed": mixed, "activated": False})
    candidate = activate(root, args, "candidate", new, pins[new], baseline["generation"])
    restored = activate(root, args, "restored", old, pins[old], candidate["generation"])
    require(len({s["generation"] for s in (baseline, candidate, restored)}) == 3, "reused generation")
    require(len({s["host"] for s in (baseline, candidate, restored)}) == 3, "reused linked host")
    for key in ("package", "library", "header", "lines", "inputs", "imports"):
        require(baseline[key] == restored[key], f"restored {key} differs")
    record(root / "result.json", {"configuration": args.configuration, "baseline": baseline,
                                 "candidate": candidate, "restored": restored})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--packages", type=Path, required=True)
    parser.add_argument("--cases", type=Path, required=True)
    parser.add_argument("--pair", choices=("0-1", "1-2", "2-5"), required=True)
    parser.add_argument("--configuration", choices=("Debug", "Release"), default="Release")
    parser.add_argument("--framework", type=Path)
    parser.add_argument("--r5-sha256")
    parser.add_argument("--evidence", type=Path, help="parent for a new anonymous work directory")
    args = parser.parse_args()
    root = Path(tempfile.mkdtemp(prefix="ncr-rollback-", dir=args.evidence)).resolve()
    print(f"Evidence: {root}", flush=True)
    try:
        drill(args, root)
    except Exception as exc:
        (root / "failure.txt").write_text(str(exc), encoding="utf-8")
        raise
    print(f"Local rollback {args.pair} {args.configuration} OK")


if __name__ == "__main__":
    main()
