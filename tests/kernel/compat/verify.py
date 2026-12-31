"""Check R0/R1 binary compatibility in an MSVC x64 developer shell.

python -B tests/kernel/compat/verify.py --config Debug --r0 R0_SDK --r1 R1_SDK --out NEW_DIR

Both SDKs must be real installation prefixes with include/ and lib/ directories.
Use the corresponding Release installs and a new output directory for Release.
"""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from dependencies import audit  # noqa: E402


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def compile_client(work, source, sdk, crt):
    obj = source.with_suffix(".obj")
    report = source.with_suffix(".json")
    include = sdk / "include"
    audit.run(work, "cl", "/nologo", "/std:c11", "/TC", "/W4", "/WX", "/utf-8", crt,
              "/I", include, "/sourceDependencies", report, "/c", source, f"/Fo{obj}")
    deps = json.loads(report.read_text(encoding="utf-8-sig"))["Data"]
    headers = audit.project_files(deps["Includes"])
    audit.require(headers == {include / "novaclr/api.h"}, f"unexpected client headers: {headers}")
    return obj


def verify(r0, r1, config, work):
    work.mkdir(parents=True)
    frozen = HERE / "r0/novaclr/api.h"
    original = r0 / "include/novaclr/api.h"
    audit.require(original.read_text(encoding="utf-8") == frozen.read_text(encoding="utf-8"),
                  "R0 SDK header does not match the frozen R0 public interface")
    crt = "/MDd" if config == "Debug" else "/MD"
    sdks = {"R0": r0, "R1": r1}
    sources = {"R0": HERE.parent / "consumer/main.c", "R1": HERE / "r1_consumer.c"}
    archives = {name: sdk / "lib/novaclr.lib" for name, sdk in sdks.items()}
    evidence = {"config": config, "clients": {}, "links": {}}
    for name, sdk in sdks.items():
        source = work / f"{name}.c"
        shutil.copyfile(sources[name], source)
        obj = compile_client(work, source, sdk, crt)
        expected = digest(obj)
        print(f"{name} C11 object SHA256 {expected}")
        evidence["clients"][name] = {"object": expected, "source": digest(source),
                                      "header": digest(sdk / "include/novaclr/api.h")}
        # A new executable is linked from the exact same object for each archive.
        for target, archive in archives.items():
            pair = f"{name}-on-{target}"
            exe = work / f"{pair}.exe"
            audit.run(work, "link", "/nologo", "/machine:x64", f"/out:{exe}", obj, archive, "bcrypt.lib")
            audit.require(digest(obj) == expected, f"{pair} client object changed")
            args = [target] if name == "R1" else []
            result = audit.run(work, exe, *args).strip()
            print(f"{pair}: {result}")
            evidence["links"][pair] = {"object": expected, "archive": digest(archive),
                                       "executable": digest(exe), "result": result}
    (work / "compat.json").write_text(json.dumps(evidence, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--r0", type=Path, required=True)
    parser.add_argument("--r1", type=Path, required=True)
    parser.add_argument("--config", choices=("Debug", "Release"), required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    verify(args.r0.resolve(strict=True), args.r1.resolve(strict=True), args.config, args.out.resolve())
