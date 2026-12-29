"""Run one C# 14 image on .NET 10.0.14 and the isolated NovaCLR Monitor host."""

import argparse
from collections import Counter
import hashlib
from pathlib import Path
import re
import shutil
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
THREAD_ROWS = ["start", "worker", "release", "worker", "release", "worker", "recover"]


def require(condition, message):
    if not condition:
        raise ValueError(message)


def run(work, name, *args, timeout=180):
    result = subprocess.run(args, cwd=work, capture_output=True, timeout=timeout)
    (work / (name + ".out")).write_bytes(result.stdout)
    (work / (name + ".err")).write_bytes(result.stderr)
    if result.returncode:
        diagnostic = (result.stdout + result.stderr).decode("utf-8", "replace")
        raise RuntimeError(f"{name} exited {result.returncode}\n{diagnostic}")
    return result.stdout.decode("utf-8", "replace").splitlines()


def digest(file):
    return hashlib.sha256(file.read_bytes()).hexdigest()


def check_edges(trace, app, core):
    source, target = digest(app), digest(core)
    prefix = "System.Threading.Monitor::"
    count = Counter()
    roots = Counter()
    stack = []
    for line in trace.read_text(encoding="utf-8").splitlines():
        columns = line.split("\t")
        if len(columns) != 9 or not columns[7].startswith(prefix):
            continue
        row, origin, caller, il, operand, image, token, label, event = columns
        require(image == target and token.startswith("06"), f"Foreign Monitor target {line}")
        method = label[len(prefix):]
        if event == "throw":
            continue
        require(origin in (source, target), f"Foreign Monitor caller {line}")
        if origin == source:
            require(operand.startswith("0A"), f"Expected a real MemberRef {line}")
        else:
            require(operand == token, f"Private method token mismatch {line}")
        edge = (row, origin, caller, il, operand, image, token, label)
        if event == "enter":
            stack.append(edge)
            if origin == source:
                roots[method, token] += 1
        elif event in ("return", "unwind"):
            require(stack and stack.pop() == edge, f"Unbalanced Monitor return {line}")
        elif event == "service":
            require(origin == target, f"Unexpected public service {line}")
        else:
            raise ValueError(f"Unexpected Monitor event {line}")
        count[method, event] += 1
    require(not stack, "Incomplete Monitor trace")
    expected = Counter()
    for method, success, unwind in (("Enter", 20, 4), ("Exit", 68, 0), ("TryEnter", 52, 12),
                                    ("IsEntered", 133, 1),
                                    ("TryEnter_Timeout_WithLockTaken", 43, 1),
                                    ("TryEnter_Slowpath", 0, 1),
                                    ("ThrowLockTakenException", 0, 5)):
        expected[method, "enter"] = success + unwind
        expected[method, "return"] = success
        expected[method, "unwind"] = unwind
    for method, calls in (("TryEnter_FastPath", 20), ("TryEnter_FastPath_WithTimeout", 48),
                          ("IsEnteredNative", 133), ("Exit_FastPath", 68)):
        expected[method, "service"] = calls
    require(count == expected, f"Monitor event totals differ {count}")
    # The TimeSpan wrapper also reaches the Int32 overload internally.
    # Direct MemberRefs must remain distinct from those calls.
    expected_roots = {("Enter", "06003E2E"): 7, ("Enter", "06003E36"): 17,
                      ("IsEntered", "06003E42"): 134, ("TryEnter", "06003E3D"): 7,
                      ("TryEnter", "06003E3F"): 39, ("TryEnter", "06003E41"): 9,
                      ("TryEnter", "06003E4D"): 5, ("Exit", "06003E3B"): 68}
    require(roots == expected_roots, f"Missing distinct overloads {roots}")
    print(f"Verified {sum(roots.values())} entries to {len(roots)} public Monitor MethodDefs", flush=True)


def verify(work, native, audit, ordinary):
    sdk = run(work, "sdk", "dotnet", "--version")[-1]
    require(sdk == "10.0.403", f"Unexpected SDK {sdk}")
    installed = run(work, "framework", "dotnet", "--list-runtimes")
    pattern = re.compile(r"Microsoft\.NETCore\.App 10\.0\.14 \[(.+)\]")
    candidates = [Path(m.group(1)) / "10.0.14" for line in installed if (m := pattern.fullmatch(line))]
    require(len(candidates) == 1, f"Expected a single .NET 10.0.14 runtime {installed}")
    fx = candidates[0]
    core = fx / "System.Private.CoreLib.dll"
    app = work / "app"
    app.mkdir()
    (work / "monitor_taken").mkdir()
    for file in ("MonitorIL.csproj", "MonitorEdges.cs", "Program.cs"):
        shutil.copyfile(HERE / file, app / file)
    shutil.copyfile(HERE.parent / "monitor_taken/Taken.cs", work / "monitor_taken/Taken.cs")
    (work / "NuGet.Config").write_text(
        "<configuration><packageSources><clear /></packageSources></configuration>", encoding="utf-8")
    run(work, "build", "dotnet", "build", app / "MonitorIL.csproj", "--disable-build-servers",
        "-m:1", "-p:NuGetAudit=false", "-c", "Release", "-o", app / "out", timeout=360)
    probe = app / "out/MonitorIL.dll"
    for file in (probe, core, native):
        print(file.name, digest(file), flush=True)
    command = ["dotnet", "--fx-version", "10.0.14", probe]
    reference = run(work, "reference", *command)
    require([line.partition(" ")[0] for line in reference] == THREAD_ROWS, "Incomplete thread observations")
    cases = run(work, "cases", *command, "cases")
    require(len(cases) == 14 and all(len(row.split("\t")) == 7 for row in cases), "Incomplete scalar cases")
    actual = run(work, "native", native, fx, probe)
    for idx, (want, got) in enumerate(zip(reference + cases, actual, strict=True), 1):
        require(want == got, f"Row {idx} expected {want!r}, got {got!r}")
    print("Passed 7 thread observations, 70 scalar inputs, fuel boundaries and binding refusals", flush=True)
    flags = [part for name in ("System.Threading", "System.Runtime", "System.Private.CoreLib")
             for part in ("--load", fx / (name + ".dll"))]
    for host, label in ((ordinary, "ordinary"), (audit, "audit")):
        if not host:
            continue
        print(host.name, digest(host), flush=True)
        trace = work / "managed.tsv"
        extra = [work / "raw.tsv", trace] if label == "audit" else []
        output = run(work, label, host, *flags, probe, work / "cases.out", *extra)
        require(output[-1] == "NovaCLR priority methods=14 rows=70 exceptions=0", f"Incomplete {label}")
        if extra:
            check_edges(trace, probe, core)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--ordinary", type=Path)
    parser.add_argument("--audit", type=Path)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    work = args.output.resolve() if args.output else Path(tempfile.mkdtemp(prefix="nova-monitor-il-"))
    if args.output:
        work.mkdir(parents=True, exist_ok=False)
    print(f"Monitor IL replay in {work}", flush=True)
    verify(work, args.native.resolve(strict=True), args.audit and args.audit.resolve(strict=True),
           args.ordinary and args.ordinary.resolve(strict=True))
    if not args.output:
        shutil.rmtree(work)


if __name__ == "__main__":
    main()
