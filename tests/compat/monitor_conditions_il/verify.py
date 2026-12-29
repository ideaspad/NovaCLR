"""Check a C# 14 Conditions.dll against .NET 10.0.14."""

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
    # Assertions refer to the 10.0.14 test image. Bindings in the runtime
    # derive identities from metadata, never from these token numbers.
    prefix = "System.Threading.Monitor::"
    handle = "System.Runtime.CompilerServices.ObjectHandleOnStack::Create"
    source, target = digest(app), digest(core)
    methods = {
        "06003E44": ("Wait", 18, 3),
        "06003E45": ("Wait", 18, 11),
        "06003E47": ("Pulse", 6, 2),
        "06003E49": ("PulseAll", 9, 2),
        "06003E4E": ("Wait", 1, 1),
        "06003E4F": ("Wait", 0, 2),
        "06003E50": ("Wait", 5, 2),
        "06003E51": ("Wait", 2, 1),
    }
    imports = {
        "06003E46": ("Pulse", "06003E47", "IL_0012", 7),
        "06003E48": ("PulseAll", "06003E49", "IL_0012", 10),
        "06003E52": ("<Wait>g____PInvoke|24_0", "06003E44", "IL_0002", 21),
    }
    direct = {"06003E45": 17, "06003E47": 8, "06003E49": 11, "06003E4E": 2,
              "06003E4F": 2, "06003E50": 7, "06003E51": 3}
    forwarding = {
        "06003E4E": "IL_0007", "06003E4F": "IL_0002",
        "06003E50": "IL_0002", "06003E51": "IL_0007"
    }
    handles = {"06003E45": ("IL_0019", 21), "06003E47": ("IL_000D", 7), "06003E49": ("IL_000D", 10)}
    helpers = {
        "06000C99": ("System.ArgumentNullException::ThrowIfNull", "IL_0006", "06000C99",
                     {"06003E45", "06003E47", "06003E49"}, 43, 5),
        "06000CB7": ("System.ArgumentOutOfRangeException::ThrowIfLessThan", "IL_0012", "2B000034",
                     {"06003E45"}, 21, 5),
        "06003F19": ("System.Threading.WaitHandle::ToTimeoutMilliseconds", "IL_0002", "06003F19",
                     {"06003E4E", "06003E51"}, 3, 2)
    }
    counts, roots, borrowed, stack = Counter(), Counter(), Counter(), []
    for line in path.read_text(encoding="utf-8").splitlines():
        fields = line.split("\t")
        check(len(fields) == 9, f"Malformed audit row {line}")
        _, origin, caller, il, operand, image, token, label, event = fields
        if label == handle:
            check(image == target == origin and operand == "2B000095" and token == "060083B6" and
                  caller in handles and handles[caller][0] == il and event == "service" and
                  stack and stack[-1][6] == caller, f"Invalid handle borrow {line}")
            borrowed[caller] += 1
            continue
        if token in imports:
            name, parent, offset, _ = imports[token]
            check(image == target == origin and operand == token and caller == parent and il == offset and
                  label == prefix + name and event == "service" and stack and stack[-1][6] == parent,
                  f"Invalid Monitor QCall {line}")
            counts[token, event] += 1
            continue
        if token in helpers and caller in methods:
            name, offset, spec, parents, _, _ = helpers[token]
            check(image == target == origin and operand == spec and caller in parents and il == offset and
                  label == name and event in ("enter", "return", "unwind") and stack and stack[-1][6] == caller,
                  f"Wrong argument check {line}")
            counts[token, event] += 1
            continue
        if token not in methods:
            check(label not in {prefix + name for name in ("Pulse", "PulseAll", "Wait")},
                  f"Unexpected condition target {line}")
            continue
        check(label == prefix + methods[token][0] and image == target, f"Wrong method {line}")
        counts[token, event] += 1
        if event == "throw":
            check(origin == target and caller == token and operand == "00000000" and
                  stack and stack[-1][6] == token, f"Wrong exception {line}")
            continue
        if origin == source:
            check(token in direct and operand.startswith("0A"), f"Missing MemberRef {line}")
            if event == "enter":
                check(not stack, f"Unexpected nested root {line}")
                roots[token] += 1
        else:
            check(origin == target and operand == token, f"Wrong helper source {line}")
            if token == "06003E44":
                check(caller == "06003E45" and il == "IL_001F", f"Missing managed conversion {line}")
            else:
                check(token == "06003E45" and forwarding.get(caller) == il, f"Wrong Wait forwarding {line}")
            if event == "enter":
                check(stack and stack[-1][6] == caller, f"Wrong nested Wait parent {line}")
        if event == "enter":
            stack.append(fields[:-1])
        elif event in ("return", "unwind"):
            check(stack and stack.pop() == fields[:-1], f"Unbalanced return {line}")
    check(not stack, "Unfinished Monitor calls")
    check(roots == direct, f"Unexpected public calls {roots}")
    check(borrowed == {key: count for key, (_, count) in handles.items()}, f"Wrong handle counts {borrowed}")
    expected = Counter()
    for token, (_, ok, failed) in methods.items():
        expected[token, "enter"] = ok + failed
        expected[token, "return"] = ok
        expected[token, "unwind"] = failed
    for token, (_, _, _, _, ok, failed) in helpers.items():
        expected[token, "enter"] = ok + failed
        expected[token, "return"] = ok
        expected[token, "unwind"] = failed
    for token, (_, _, _, count) in imports.items():
        expected[token, "service"] = count
    for token, count in (("06003E44", 3), ("06003E47", 1), ("06003E49", 1)):
        expected[token, "throw"] = count
    check(counts == expected, f"Unexpected condition events {counts}")
    print("Verified seven public overloads, 21 private Wait calls, 38 handle borrows and 38 QCalls")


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
    for image in (probe, fx / "System.Threading.dll", fx / "System.Runtime.dll",
                  fx / "System.Private.CoreLib.dll", args.native, args.ordinary, args.audit):
        print(image.name, digest(image))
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
