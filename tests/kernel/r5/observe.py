"""Replay trusted TASK-077 build outputs. Never run this on received logs or binaries."""

import argparse
import csv
import hashlib
import json
from pathlib import Path
import subprocess

CONFIGS = ("Release", "Debug")
MODES = ("abi", "normal", "stress")
MAX = 2147483647
SHAPES = {
    "fill": {
        **dict.fromkeys("Nested AtEnd Empty Zero Covariant Exact Mismatch Shadow".split(), (41, -9, MAX)),
        "BadStart": (-1, 3, MAX), "BadCount": (-1, 2, MAX),
    },
    "all": dict.fromkeys(("CopyReference", "CopyData", "Grow"), (37, -5)),
    "assignment": dict.fromkeys(
        "Up Down DownAligned Partial InterfaceCast ResizeReference ResizeNested Mismatch Reliable GrowNested".split(),
        (37, -5),
    ),
}
FRAMEWORK = ("System.Private.CoreLib.dll", "System.Runtime.dll", "System.Collections.dll")


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def check(value, message):
    if not value:
        raise ValueError(message)


def expected(group, data):
    rows = list(csv.reader(data.decode("utf-8-sig").splitlines()))
    check(rows and rows.pop(0) == ["method", "input", "result"], f"{group}: invalid reference header")
    keys = {(m, str(x)) for m, inputs in SHAPES[group].items() for x in inputs}
    check(len(rows) == len(keys) and {(m, x) for m, x, y in rows} == keys, f"{group}: reference coverage")
    check(all(str(int(y)) == y and -MAX - 1 <= int(y) <= MAX for _, _, y in rows), "invalid i32")
    return rows


def replay(directory, cmd, output, name, log):
    code = None
    try:
        run = subprocess.run(cmd, cwd=directory, capture_output=True, timeout=120)
        code, out, err = run.returncode, run.stdout, run.stderr
    except subprocess.TimeoutExpired as exc:
        out, err = exc.stdout or b"", exc.stderr or b""
    for ext, blob in (("stdout", out), ("stderr", err)):
        (output / f"{name}.{ext}").write_bytes(blob)
    row = dict(name=name, cwd=str(directory), command=list(map(str, cmd)), code=code,
               timeout=code is None, stdout=hashlib.sha256(out).hexdigest(),
               stderr=hashlib.sha256(err).hexdigest(), executable=sha(cmd[0]))
    print(json.dumps(row), file=log, flush=True)
    return code, out, err


def compare(code, stdout, method, x, y):
    return code == 0 and stdout.splitlines() == [b"method,input,result", f"{method},{x},{y}".encode()]


def observe(work, dotnet, out):
    out.mkdir(parents=True, exist_ok=False)
    fx = dotnet.parent / "shared/Microsoft.NETCore.App/10.0.14"
    manifest = {}
    with (out / "commands.jsonl").open("x", encoding="utf-8") as log, \
            (out / "rows.csv").open("x", encoding="utf-8", newline="") as table:
        csvout = csv.writer(table)
        csvout.writerow(("cfg", "group", "method", "input", "mode", "expected", "exit", "match", "prefix"))
        failures = total = 0
        for cfg in CONFIGS:
            for group in SHAPES:
                folder = work / f"{group}-{cfg}"
                managed = "FillCases.dll" if group == "fill" else "Transfer.dll"
                oracle = "Oracle" if group == "fill" else "Reference"
                paths = [managed, oracle + ".dll", oracle + ".runtimeconfig.json", *FRAMEWORK]
                hashes = {f: sha(folder / f) for f in paths}
                check(hashes == manifest.setdefault(group, hashes), "managed input drift")
                check(all(hashes[f] == sha(fx / f) for f in FRAMEWORK), "framework drift")
                runtime = json.loads((folder / paths[2]).read_text(encoding="utf-8-sig"))["runtimeOptions"]
                check(runtime["rollForward"] == "Disable" and runtime["framework"] == {
                    "name": "Microsoft.NETCore.App", "version": "10.0.14"}, "reference version")
                rc, data, _ = replay(folder, [dotnet, paths[1]], out, f"reference-{group}-{cfg}", log)
                check(rc == 0 and data.splitlines() == (folder / "microsoft.stdout").read_bytes().splitlines(),
                      f"reference changed: {group}-{cfg}")
                count = bad = 0
                for method, x, y in expected(group, data):
                    for mode in MODES if group == "fill" else ("abi",):
                        stem = f"{group}-{cfg}-{method}-{x}-{mode}"
                        cmd = [folder / "consumer.exe", method] if mode == "abi" else [folder / "trace.exe", method, mode]
                        code, stdout, _ = replay(folder, cmd + [x], out, stem, log)
                        ok = compare(code, stdout, method, x, y)
                        csvout.writerow((cfg, group, method, x, mode, y, code, ok, stem))
                        bad += not ok
                        count += 1
                check(all(hashes[f] == sha(folder / f) for f in paths), "managed inputs changed during replay")
                print(cfg, group, "individual matches", count - bad, "/", count, flush=True)
                failures += bad
                total += count
    (out / "managed.json").write_text(json.dumps(manifest, indent=2), encoding="utf-8")
    check(total == 232, "unexpected replay denominator")
    return 3 if failures else 0


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("work", "dotnet", "out"):
        parser.add_argument("--" + arg, type=lambda x: Path(x).resolve(),
                            required=True)
    args = parser.parse_args()
    raise SystemExit(observe(args.work, args.dotnet, args.out))
