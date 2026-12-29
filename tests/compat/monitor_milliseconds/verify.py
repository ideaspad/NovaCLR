"""Check a C# 14 Milliseconds.dll or Durations.dll against .NET 10.0.14."""

import argparse
from collections import Counter
import hashlib
from pathlib import Path
import subprocess


def check(ok, message):
    if not ok:
        raise RuntimeError(message)


def run(folder, key, *command):
    result = subprocess.run(command, cwd=folder, capture_output=True, timeout=240)
    (folder / (key + ".out")).write_bytes(result.stdout)
    (folder / (key + ".err")).write_bytes(result.stderr)
    check(result.returncode == 0, f"{key} exited {result.returncode} {result.stderr[:500]}")
    return result.stdout.decode("utf-8").splitlines()


def digest(file):
    return hashlib.sha256(file.read_bytes()).hexdigest()


def verify_trace(path, app, core, duration=False):
    # The tokens below are observations of the .NET 10.0.14 reference image.
    # The actual runtime binds by declarations, owner, shape and generic closure.
    roots = {"06003E40", "06003E41"}
    names = {
        "06003E40": "System.Threading.Monitor::TryEnter",
        "06003E41": "System.Threading.Monitor::TryEnter",
        "06003E3E": "System.Threading.Monitor::TryEnter_Timeout_WithLockTaken",
        "06003E35": "System.Threading.Monitor::TryEnter_Slowpath",
        "06000CB7": "System.ArgumentOutOfRangeException::ThrowIfLessThan",
        "0600165A": "System.Int32::CompareTo",
        "06000CAC": "System.ArgumentOutOfRangeException::ThrowLess",
        "06003E30": "System.Threading.Monitor::TryEnter_FastPath_WithTimeout",
    }
    calls = {
        "06000CB7": {("06003E35", "2B000034")},
        "0600165A": {("06000CB7", "0A00013C")},
        "06000CAC": {("06000CB7", "2B00021A")},
    }
    if duration:
        roots = {"06003E4C", "06003E4D"}
        names.update({
            "06003E4C": "System.Threading.Monitor::TryEnter",
            "06003E4D": "System.Threading.Monitor::TryEnter",
            "06003F19": "System.Threading.WaitHandle::ToTimeoutMilliseconds",
            "06002529": "System.TimeSpan::get_TotalMilliseconds",
            "06000CB5": "System.ArgumentOutOfRangeException::ThrowIfGreaterThan",
            "060016EC": "System.Int64::CompareTo",
            "06000CAA": "System.ArgumentOutOfRangeException::ThrowGreater",
            "06001F59": "System.SR::Format",
            "06000CA2": "System.ArgumentOutOfRangeException::.ctor",
        })
        calls.update({
            "06003F19": {(root, "06003F19") for root in roots},
            "06002529": {("06003F19", "06002529")},
            "06000CB7": {("06003F19", "2B000A7D")},
            "06000CB5": {("06003F19", "2B00016F")},
            "060016EC": {("06000CB7", "0A00013C"), ("06000CB5", "0A00013C")},
            "06000CAA": {("06000CB5", "2B000218")},
            "06003E40": {("06003E4C", "06003E40")},
            "06003E41": {("06003E4D", "06003E41")},
            "06003E3E": {("06003E41", "06003E3E")},
            "06003E30": {("06003E40", "06003E30"), ("06003E3E", "06003E30")},
            "06001F59": {("06000CAA", "06001F59"), ("06000CAC", "06001F59")},
            "06000CA2": {("06000CAA", "06000CA2"), ("06000CAC", "06000CA2")},
        })
    source, target = digest(app), digest(core)
    counts, stack = Counter(), []
    for line in path.read_text(encoding="utf-8").splitlines():
        parts = line.split("\t")
        check(len(parts) == 9, f"Unexpected audit row {line}")
        _, origin, caller, _, operand, image, token, label, event = parts
        if token not in names:
            continue
        check(label == names[token] and image == target, f"Unexpected target {line}")
        check(origin == (source if token in roots else target), f"Unexpected source {line}")
        counts[token, event] += 1
        if event == "throw":
            check(caller == token and operand == "00000000", f"Wrong throwing method {line}")
            continue
        if token in roots:
            check(operand.startswith("0A"), f"Missing MemberRef {line}")
        if token in calls:
            check((caller, operand) in calls[token], f"Wrong helper identity {line}")
        if event == "enter":
            stack.append(parts[:-1])
        if event in ("return", "unwind"):
            check(stack and stack.pop() == parts[:-1], f"Unbalanced call {line}")
    check(not stack, "Unclosed managed calls")
    expected = Counter()
    if duration:
        results = (("06003E4C", 4, 6), ("06003E4D", 12, 13), ("06003F19", 18, 17),
                   ("06002529", 35, 0), ("06000CB7", 25, 10), ("06000CB5", 18, 7),
                   ("060016EC", 60, 0), ("06000CAC", 0, 10), ("06000CAA", 0, 7),
                   ("06003E40", 4, 0), ("06003E41", 12, 2), ("06003E3E", 12, 0))
        expected["06000CAC", "throw"] = 10
        expected["06000CAA", "throw"] = 7
        expected["06003E30", "service"] = 16
        expected["06001F59", "service"] = 17
        expected["06000CA2", "service"] = 17
    else:
        results = (("06003E40", 7, 6), ("06003E41", 11, 11), ("06003E3E", 11, 4),
                   ("06003E35", 0, 7), ("06000CB7", 0, 7), ("0600165A", 7, 0), ("06000CAC", 0, 7))
        expected["06000CAC", "throw"] = 7
        expected["06003E30", "service"] = 18
    for token, returns, unwinds in results:
        expected[token, "enter"] = returns + unwinds
        expected[token, "return"] = returns
        expected[token, "unwind"] = unwinds
    check(counts == expected, f"Unexpected managed counts {counts}")
    if duration:
        print("Verified 35 TimeSpan entries, 60 managed Int64 comparisons and 16 fast probes")
    else:
        print("Verified 35 timed TryEnter entries, 7 managed range checks and 18 fast probes")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("probe", "framework", "ordinary", "audit", "native", "output"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--duration", action="store_true", help="use Durations.dll and TimeSpan overloads")
    args = parser.parse_args()
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    probe = args.probe.resolve(strict=True)
    fx = args.framework.resolve(strict=True)
    check(fx.name == "10.0.14", "Expected Microsoft.NETCore.App 10.0.14")
    command = ["dotnet", "--fx-version", fx.name, probe]
    expected = run(output, "reference", *command)
    cases = run(output, "cases", *command, "cases")
    check(len(expected) == 7 and len(cases) == 6, "Incomplete reference results")
    mode = ["--duration"] if args.duration else []
    actual = run(output, "native", args.native.resolve(strict=True), fx, probe, *mode)
    check(actual == expected, "Thread handoff mismatch")
    flags = [part for name in ("System.Threading", "System.Runtime", "System.Private.CoreLib")
             for part in ("--load", fx / (name + ".dll"))]
    for key, host in (("ordinary", args.ordinary), ("audit", args.audit)):
        extra = [output / "raw.tsv", output / "managed.tsv"] if key == "audit" else []
        rows = run(output, key, host.resolve(strict=True), *flags, probe, output / "cases.out", *extra)
        check(rows[-1:] == ["NovaCLR priority methods=6 rows=30 exceptions=0"], f"Incomplete {key} comparison")
    print("Passed 30 inputs on both hosts and 7 thread observations", digest(probe))
    verify_trace(output / "managed.tsv", probe, fx / "System.Private.CoreLib.dll", args.duration)


if __name__ == "__main__":
    main()
