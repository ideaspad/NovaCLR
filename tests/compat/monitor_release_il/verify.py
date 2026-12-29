"""Check a C# 14 ExitCases.dll against .NET 10.0.14."""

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


def verify_trace(path, app, core):
    # These tokens are assertions about the known 10.0.14 test image.
    # The runtime checks metadata rather than relying on a token value.
    prefix = "System.Threading.Monitor::"
    handle = "System.Runtime.CompilerServices.ObjectHandleOnStack::Create"
    source, target = digest(app), digest(core)
    returns = {
        "06003E2E": ("Enter", 22, 0),
        "06003E36": ("Enter", 25, 5),
        "06003E3B": ("Exit", 57, 20),
        "06003E42": ("IsEntered", 78, 0),
        "06003E3D": ("TryEnter", 10, 0),
        "06003E3A": ("Exit_Slowpath", 0, 17),
        "06003E37": ("ThrowLockTakenException", 0, 4),
    }
    services = {
        "06003E2F": ("TryEnter_FastPath", 47),
        "06003E30": ("TryEnter_FastPath_WithTimeout", 10),
        "06003E38": ("Exit_FastPath", 74),
        "06003E39": ("Exit_Slowpath", 17),
        "06003E43": ("IsEnteredNative", 78),
        "060083B6": (handle, 17),
    }
    routes = {
        "06003E38": ("06003E3B", "IL_0008", "06003E38"),
        "06003E3A": ("06003E3B", "IL_0014", "06003E3A"),
        "060083B6": ("06003E3A", "IL_0002", "2B000095"),
        "06003E39": ("06003E3A", "IL_0008", "06003E39"),
    }
    roots = {"06003E2E", "06003E36", "06003E3B", "06003E42", "06003E3D"}
    counts, stack = Counter(), []
    for line in path.read_text(encoding="utf-8").splitlines():
        fields = line.split("\t")
        check(len(fields) == 9, f"Malformed audit row {line}")
        _, origin, caller, il, operand, image, token, label, event = fields
        if not label.startswith(prefix) and label != handle:
            continue
        expected = returns.get(token) or services.get(token)
        check(expected is not None and image == target, f"Unexpected runtime target {line}")
        check(label == (handle if token == "060083B6" else prefix + expected[0]), f"Wrong label {line}")
        counts[token, event] += 1
        if event == "throw":
            check(origin == target and caller == token and operand == "00000000", f"Wrong exception {line}")
            check(stack and stack[-1][6] == token, f"Exception outside the active method {line}")
            continue
        if token in roots:
            check(origin == source and operand.startswith("0A"), f"Missing MemberRef {line}")
        else:
            check(origin == target, f"Wrong helper source {line}")
            if token in routes:
                check((caller, il, operand) == routes[token], f"Unexpected release chain {line}")
            else:
                check(token == operand, f"Wrong helper token {line}")
        if event == "enter":
            stack.append(fields[:-1])
        elif event in ("return", "unwind"):
            check(stack and stack.pop() == fields[:-1], f"Unbalanced return {line}")
    check(not stack, "Unfinished Monitor calls")
    expected_counts = Counter()
    for token, (_, ok, failed) in returns.items():
        expected_counts[token, "enter"] = ok + failed
        expected_counts[token, "return"] = ok
        expected_counts[token, "unwind"] = failed
    for token, (_, count) in services.items():
        expected_counts[token, "service"] = count
    expected_counts["06003E37", "throw"] = 4
    expected_counts["06003E3A", "throw"] = 17
    check(counts == expected_counts, f"Unexpected monitor counts {counts}")
    print("Verified 77 Exit entries, 57 returns, 3 null and 17 ownership failures")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("probe", "framework", "ordinary", "audit", "native", "output"):
        parser.add_argument("--" + key, type=Path, required=True)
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
    actual = run(output, "native", args.native.resolve(strict=True), fx, probe)
    check(actual == expected, "Thread handoff mismatch")
    flags = [part for name in ("System.Threading", "System.Runtime", "System.Private.CoreLib")
             for part in ("--load", fx / (name + ".dll"))]
    for key, host in (("ordinary", args.ordinary), ("audit", args.audit)):
        extra = [output / "raw.tsv", output / "managed.tsv"] if key == "audit" else []
        rows = run(output, key, host.resolve(strict=True), *flags, probe, output / "cases.out", *extra)
        check(rows[-1:] == ["NovaCLR priority methods=6 rows=30 exceptions=0"], f"Incomplete {key} comparison")
    print("Passed 30 inputs on both hosts and 7 thread observations", digest(probe))
    verify_trace(output / "managed.tsv", probe, fx / "System.Private.CoreLib.dll")


if __name__ == "__main__":
    main()
