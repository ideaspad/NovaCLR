"""Compare the lifetime of retained Thread references to Microsoft .NET 10."""

import argparse
import hashlib
from pathlib import Path
import shutil
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
LABELS = ["publish", "alive", "ended", "host", *(["worker", "waiting", "resumed", "retired", "joined"] * 4), "clear"]
METHODS = ["Publish", "Recurse", "State", "Retain", "Mark", "Synchronized", "Invalid", "NullTarget", "Clear"]


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run(work, title, *command, timeout=90):
    result = subprocess.run(command, cwd=work, capture_output=True, timeout=timeout)
    (work / f"{title}.out").write_bytes(result.stdout)
    (work / f"{title}.err").write_bytes(result.stderr)
    if result.returncode:
        detail = (result.stdout + result.stderr).decode("utf-8", "replace")
        raise RuntimeError(f"{title} exited {result.returncode}\n{detail}")
    return result.stdout.decode("utf-8").splitlines()


def compare(title, expected, actual):
    for number, (left, right) in enumerate(zip(expected, actual, strict=True), 1):
        if left != right:
            raise ValueError(f"{title}, row {number}, expected {left!r}, got {right!r}")


def verify(work, native, callback, plain, trace, repeat):
    for name in ("Reference.csproj", "Program.cs", "probe/Probe.csproj", "probe/Probe.cs"):
        (work / name).parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(HERE / name, work / name)
    (work / "NuGet.Config").write_text(
        "<configuration><packageSources><clear /></packageSources></configuration>", encoding="utf-8")
    sdk = run(work, "sdk", "dotnet", "--version")[-1]
    if sdk != "10.0.403":
        raise ValueError(f"Expected SDK 10.0.403, got {sdk}")
    run(work, "build", "dotnet", "build", "Reference.csproj", "-m:1", "-c", "Release",
        "--disable-build-servers", "-p:NuGetAudit=false", "-o", "out", timeout=360)
    driver = work / "out/Reference.dll"
    probe = work / "out/Probe.dll"
    initial = digest(probe)
    print(f"SDK {sdk}, framework 10.0.14, {repeat} rounds", flush=True)
    for asset in (driver, probe, native, callback, plain, trace):
        if asset:
            print(f"{asset.name} {digest(asset)}", flush=True)
    run_ref = ["dotnet", "--fx-version", "10.0.14", driver]
    expected_passes = [f"PASS ThreadProbe::{name} 5" for name in METHODS]
    expected_passes.append(f"NovaCLR priority methods={len(METHODS)} rows={len(METHODS) * 5} exceptions=0")
    for round_id in range(1, repeat + 1):
        expected = run(work, f"expected-{round_id}", *run_ref)
        compare("reference labels", LABELS, [row.partition(" ")[0] for row in expected])
        for mode, exe in [("native", native), ("callback", callback)]:
            if exe:
                label = f"{mode}-{round_id}"
                compare(label, expected, run(work, label, exe, probe))
        rows = run(work, f"cases-{round_id}", *run_ref, "cases")
        fields = [row.split("\t") for row in rows]
        if len(fields) != len(METHODS) or any(
            len(row) != 7 or row[:2] != ["ThreadProbe", name]
            for name, row in zip(METHODS, fields, strict=True)
        ):
            raise ValueError(f"Incomplete .NET cases {rows!r}")
        cases = work / f"inputs-{round_id}.tsv"
        cases.write_text("\n".join(rows) + "\n", encoding="ascii")
        raw = work / f"raw-{round_id}.tsv"
        compare("plain", expected_passes, run(work, f"plain-{round_id}", plain, probe, cases))
        compare("trace", expected_passes, run(work, f"trace-{round_id}", trace, probe, cases, raw))
        events = [row.split("\t") for row in raw.read_text(encoding="utf-8").splitlines()]
        if not events or any(len(row) != 6 for row in events):
            raise ValueError("Missing or malformed priority events")
        compare("executed entries", sorted("ThreadProbe::" + name for name in METHODS),
                sorted({row[4] for row in events}))
        for name in ("Forward", "Inspect", "Synchronized"):
            if not any(row[0] == "ThreadProbe::" + name for row in events):
                raise ValueError(f"Missing managed helper {name}")
        if digest(probe) != initial:
            raise ValueError("Input assembly changed during replay")
        print(f"round {round_id} passed {len(expected)} handoff rows, {len(rows) * 5} scalar values "
              f"per consumer, {len(events)} user IL events, callback={callback is not None}", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("native", "plain", "trace", "callback"):
        parser.add_argument("--" + name, type=Path, required=name != "callback")
    parser.add_argument("--repeat", type=int, default=3)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    if args.repeat < 1:
        parser.error("--repeat must be positive")
    hosts = [item.resolve(strict=True) if item else None
             for item in (args.native, args.callback, args.plain, args.trace)]
    if len(set(hosts)) != len(hosts):
        parser.error("Pass distinct executables")
    work = args.output.resolve() if args.output else Path(tempfile.mkdtemp(prefix="nova-thread-"))
    if args.output:
        work.mkdir(parents=True, exist_ok=False)
    print(f"Thread lifetime replay in {work}", flush=True)
    verify(work, *hosts, args.repeat)
    if not args.output:
        shutil.rmtree(work)


if __name__ == "__main__":
    main()
