"""Run TEST-050 ABI observations. A rejected positive case always fails the run."""
import argparse
from collections import Counter, defaultdict
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import shutil
import subprocess

import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from reference import FX, HERE, MODES, check, digest, require, write

FRAMEWORK = {
    "System.Private.CoreLib.dll": "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28",
    "System.Runtime.dll": "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445",
    "System.Collections.dll": "78d429a901a73a09cda6037befaa56b79bfa557000b2a69ba1c1210253c0b21d",
}
PROFILES = ("default", "r9-c2")


def build(folder, prefix, mode, framework, profile="default"):
    require(profile in PROFILES, f"Unsupported profile {profile}")
    require(profile == "default" or framework, f"Profile {profile} requires --framework")
    folder.mkdir()
    header, lib = prefix / "include/novaclr/api.h", prefix / "lib/novaclr.lib"
    compiler = Path(shutil.which("cl.exe")).resolve()
    host = folder / "host.exe"
    flags = ["/MDd", "/Od"] if mode == "Debug" else ["/MD", "/O2"]
    if framework:
        flags.append("/DFRAMEWORK")
    if profile == "r9-c2":
        flags.append("/DNOVA_PROFILE_R9_C2")
    command = [compiler, "/nologo", "/TC", "/std:c11", "/utf-8", "/W4", "/WX", *flags,
               "/sourceDependencies", "deps.json", "/I", prefix / "include", HERE / "host.c",
               "/Fe:host.exe", "/link", lib, "bcrypt.lib"]
    hashes = {str(path): digest(path) for path in (compiler, header, lib, HERE / "host.c")}
    with (folder / "build.log").open("xb") as log:
        subprocess.run(command, cwd=folder, stdout=log, stderr=subprocess.STDOUT, check=True, timeout=90)
    deps = json.loads((folder / "deps.json").read_text(encoding="utf-8-sig"))
    includes = list(map(Path, deps["Data"]["Includes"]))
    require(header in includes, "Installed header absent")
    require(all(p == header or not p.is_relative_to(prefix) for p in includes), "Private SDK header included")
    require(all(digest(Path(p)) == sha for p, sha in hashes.items()), "Build input changed")
    write(folder / "build.json", dict(command=list(map(str, command)), inputs=hashes, host=digest(host)))
    if framework:
        fx = Path(shutil.which("dotnet")).resolve().parent / "shared/Microsoft.NETCore.App" / FX
        for file, sha in FRAMEWORK.items():
            shutil.copyfile(fx / file, folder / file)
            require(digest(folder / file) == sha, f"Framework mismatch {file}")
    return host


def argument(row):
    return "-" if row["argument"] is None else str(row["argument"])


def compare(row, line):
    (entry, arg, operation, code, value, stage, token, il, file, steps, effects,
     health, disposition, diagnostic, origin) = line.split("\t")
    require((entry, arg) == (row["entry"], argument(row)), "Request order mismatch")
    code, stage = int(code), int(stage)
    require((value == "-") == (code != 0), "Invalid ABI output")
    actual = None if code else int(value)
    if row["expected"] == "missing":
        ok = (operation, code, stage, effects, steps, health, disposition) == (
            "resolve", 6, 6, "0", "0", "1", "1")
        verdict = "control" if ok else "wrong_control"
    elif code:
        # The public status alone cannot identify a specific managed exception type.
        verdict = "exception" if code == 12 else "rejected"
    else:
        verdict = "match" if actual == row["expected"] else "mismatch"
    return dict(actual=actual, verdict=verdict, operation=operation, code=code, phase=stage,
                token=int(token), il=int(il), file=int(file), steps=int(steps), effects=int(effects),
                health=int(health), disposition=int(disposition), diagnostic=diagnostic, failure_image=origin)


def observe(folder, ref, images, prefix, mode, framework, profile="default"):
    host = build(folder, prefix, mode, framework, profile)
    counts = Counter()
    failures = Counter()
    first = None
    with (folder / "observations.jsonl").open("x", encoding="utf-8") as output:
        for index, (image, cases) in enumerate(images.items()):
            label = f"image-{index:02d}"
            assembly = folder / (label + ".dll")
            shutil.copyfile(ref / image, assembly)
            sha = cases[0]["asm_hash"]
            require(digest(assembly) == sha, image)
            requests = "".join(row["entry"].replace("::", " ") + " " + argument(row) + "\n"
                               for row in cases)
            raw = folder / (label + ".tsv")
            (folder / (label + ".in")).write_text(requests, encoding="ascii")
            args = [host, assembly.name, *(FRAMEWORK if framework else [])]
            with raw.open("xb") as stream, (folder / (label + ".err")).open("xb") as err:
                subprocess.run(args, cwd=folder, input=requests.encode("ascii"), stdout=stream,
                               stderr=err, check=True, timeout=180)
            require(digest(assembly) == sha, image)
            lines = raw.read_text(encoding="utf-8").splitlines()
            for case, line in zip(cases, lines, strict=True):
                result = dict(case, executor="NovaCLR", abi_configuration=mode,
                              log=raw.name, **compare(case, line))
                verdict = result["verdict"]
                counts[verdict] += 1
                if verdict not in ("match", "control"):
                    first = first or result
                    failures[result["diagnostic"] or verdict] += 1
                output.write(json.dumps(result) + "\n")
            output.flush()
    for name, sha in FRAMEWORK.items() if framework else ():
        require(digest(folder / name) == sha, name)
    return dict(counts=dict(counts), first_failure=first, failures=failures,
                observations=digest(folder / "observations.jsonl"))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("reference", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--debug", required=True, type=Path)
    parser.add_argument("--release", required=True, type=Path)
    parser.add_argument("--framework", action="store_true", help="Require the R3 framework ABI")
    parser.add_argument("--profile", choices=PROFILES, default="default",
                        help="Host capability profile (default or r9-c2)")
    args = parser.parse_args()
    require(args.profile == "default" or args.framework, f"--profile {args.profile} requires --framework")
    ref, out = args.reference.resolve(), args.output.resolve()
    out.mkdir(parents=True)
    paths = {m: getattr(args, m.lower()).resolve() for m in MODES}
    require(len({digest(p / "lib/novaclr.lib") for p in paths.values()}) == 2, "Repeated library")
    manifest = ref / "reference.json"
    sha = digest(manifest)
    data = json.loads(manifest.read_text(encoding="utf-8"))
    require(data["executor"] == "Microsoft .NET" and data["runtime"] == FX
            and data["features"] == digest(HERE / "features.txt"), "Wrong reference")
    check(data["rows"])
    images = defaultdict(list)
    for case in data["rows"]:
        images[case["image"]].append(case)
    with ThreadPoolExecutor(max_workers=2) as pool:
        work = {m: pool.submit(observe, out / m, ref, images, paths[m], m, args.framework, args.profile)
                for m in MODES}
        results = {m: task.result() for m, task in work.items()}
    require(digest(manifest) == sha, "Changed reference")
    def transcript(mode):
        path = out / mode / "observations.jsonl"
        with path.open(encoding="utf-8") as stream:
            for line in stream:
                row = json.loads(line)
                del row["abi_configuration"]
                yield row

    parity = all(a == b for a, b in zip(*(transcript(m) for m in MODES), strict=True))
    ok = parity and all(not x["first_failure"] for x in results.values())
    summary = dict(reference=sha, matrix_passed=ok, parity=parity, results=results,
                   framework=FRAMEWORK if args.framework else {})
    if args.profile != "default":
        summary["profile"] = args.profile
    write(out / "summary.json", summary)
    for mode, result in results.items():
        print(mode, result["counts"], result["first_failure"], flush=True)
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
