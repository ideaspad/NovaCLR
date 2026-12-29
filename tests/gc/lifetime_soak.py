"""TASK-035. Collect from a Release x64 MSVC build or verify a saved diagnostic."""
import argparse
import csv
import datetime
import hashlib
import json
from pathlib import Path
import platform
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
MODES = ("full", "incremental")
CHECKPOINTS = [0, 1, 1024, *range(16384, 524289, 16384)]


def sha256(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def collect(root, library, output):
    source = HERE / "lifetime_soak.cpp"
    inputs = [library, source, Path(__file__).resolve(), root / "src/gc/heap.h",
              root / "src/gc/heap.cpp"]
    metadata = {
        "subject": "NovaCLR native Heap, Windows x64 Release",
        "utc": datetime.datetime.now(datetime.timezone.utc).isoformat(),
        "os": platform.platform(),
        "base": subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=root,
                                        text=True).strip(),
        "sha256": {item.name: sha256(item) for item in inputs},
    }
    with tempfile.TemporaryDirectory(dir=output.parent) as temp:
        exe = Path(temp).resolve() / "lifetime_soak.exe"
        subprocess.run(["cl", "/O2", "/EHsc", "/std:c++17", "/MD", "/DNDEBUG",
                        "/utf-8", "/W4", "/WX", f"/I{root / 'src'}", str(source),
                        str(library), "Psapi.lib"], cwd=temp, check=True)
        metadata["exe_sha256"] = sha256(exe)
        with output.open("x", encoding="utf-8") as stream:
            print(json.dumps(metadata), file=stream, flush=True)
            for mode in MODES:
                result = subprocess.run([str(exe), mode], cwd=temp, stdout=subprocess.PIPE,
                                        text=True, timeout=600, check=True)
                samples = [{k: float(v) if k == "seconds" else int(v) for k, v in row.items()}
                           for row in csv.DictReader(result.stdout.splitlines())]
                print(json.dumps([mode, samples], separators=(",", ":")), file=stream, flush=True)


def verify(mode, samples):
    previous = -1
    for i, row in zip(CHECKPOINTS, samples, strict=True):
        if not (row["round"] == i and row["seconds"] > previous and
                row["allocated_bytes"] == i * 135296 and row["reclaimed"] == i * 515 and
                row["full"] == (4 * i if mode == "full" else 0) and
                row["incremental"] == (4 * i if mode == "incremental" else 0) and
                row["finalized"] == i * 2 and row["live"] == row["survived_bytes"] == 0 and
                row["private_bytes"] > 0 and
                0 < row["working_set_bytes"] <= row["peak_working_set_bytes"]):
            raise ValueError(f"{mode} checkpoint {i}: {row}")
        previous = row["seconds"]
    private = [row["private_bytes"] for row in samples[2:]]
    print(mode, samples[-1], "private_bytes from round 1024",
          {"min": min(private), "max": max(private), "delta": private[-1] - private[0]})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("record", type=Path)
    parser.add_argument("--lib", type=Path, help="Collect with a matching Release novaclr.lib.")
    parser.add_argument("--root", type=Path, default=HERE.parents[1])
    args = parser.parse_args()
    if args.lib:
        collect(args.root.resolve(), args.lib.resolve(strict=True), args.record)
    header, *records = args.record.read_text(encoding="utf-8").splitlines()
    metadata = json.loads(header)
    print(metadata)
    for source in (HERE / "lifetime_soak.cpp", Path(__file__).resolve()):
        if metadata["sha256"][source.name] != sha256(source):
            raise ValueError(f"test input changed: {source.name}")
    for expected, line in zip(MODES, records, strict=True):
        mode, samples = json.loads(line)
        if mode != expected:
            raise ValueError("unexpected collection mode")
        verify(mode, samples)


if __name__ == "__main__":
    main()
