"""Additional O5 scope: 1024 pairs on Windows x64. Keep the original 1025-pair run."""

import argparse
import json
from pathlib import Path
import shutil
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from observe import CONFIGS, check, sha


def tail(root, work, fx, out):
    libraries = {cfg: work / f"sdk-{cfg}/lib/novaclr.lib" for cfg in CONFIGS}
    for cfg, lib in libraries.items():
        check(sha(lib) == sha(work / f"build-{cfg}/novaclr.lib"), "archive drift")
    return installed_tail(root, libraries, fx, out)


def tail_source(fixture):
    code = fixture.read_text(encoding="utf-8-sig")
    check(code.count("[1025]") == 1 and code.count("[1024]") == 3, "batch fixture changed")
    # 8 length bytes plus 1024 pairs at 16 bytes each. The last reference starts at 16384.
    code = code.replace("[1024]", "[1023]").replace("[1025]", "[1024]")
    code = code.replace("1025 * 16 bytes", "8 + 1024 * 16 bytes")
    return code


def installed_tail(root, libraries, fx, out):
    out.mkdir(parents=True, exist_ok=False)
    vm = root / "tests/kernel/vm"
    for name in ("CloneReference.cs", "clone_test.cpp", "verify_clone.ps1"):
        shutil.copyfile(vm / name, out / name)
    fixture = vm / "CloneCases.cs"
    (out / fixture.name).write_text(tail_source(fixture), encoding="utf-8")
    failed = False
    with (out / "commands.jsonl").open("x", encoding="utf-8") as trace:
        for cfg in CONFIGS:
            lib = libraries[cfg]
            dest = out / cfg
            cmd = list(map(str, ["pwsh", "-NoProfile", "-File", out / "verify_clone.ps1",
                                 "-Source", root, "-Library", lib, "-Framework", fx,
                                 "-OutDir", dest, "-Configuration", cfg]))
            with (out / f"{cfg}.stdout").open("xb") as stdout, (out / f"{cfg}.stderr").open("xb") as stderr:
                code = subprocess.run(cmd, stdout=stdout, stderr=stderr, cwd=out, timeout=600).returncode
            evidence = {p.name: sha(p) for p in dest.iterdir() if p.is_file()}
            print(json.dumps(dict(command=cmd, exit=code, baseline=sha(fixture), case=sha(out / fixture.name),
                                  library=sha(lib), artifacts=evidence)), file=trace, flush=True)
            print(cfg, code, flush=True)
            failed |= code != 0
    for file in ("Cases.dll", "Oracle.dll", "samples.txt"):
        check(sha(out / "Debug" / file) == sha(out / "Release" / file), "input drift")
    return 3 if failed else 0


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("source", "work", "framework", "out"):
        parser.add_argument("--" + arg, type=lambda x: Path(x).resolve(), required=True)
    use = parser.parse_args()
    raise SystemExit(tail(use.source, use.work, use.framework, use.out))
