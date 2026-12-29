"""Replay mixed JSON writers, cancellation callbacks, reflection and span formatting with the original six framework images.

Run with --hosts BUILD/tests/compat/priority --output NEW_DIRECTORY. The independent
.NET 10.0.14 oracle supplies all expected values. This focused check does not update
the Priority archive or replace the complete Priority run.
"""
import argparse
from pathlib import Path
import shutil

import verify


TARGETS = {
    "ConstantStringCases": {"ClassOrArrayNull"},
    "FieldRefCases": {"Nested"},
    "IntervalSpanCases": {"LiteralBytes"},
    "NarrowConstantCases": {"LocalCodeValue", "LocalFlags"},
    "WideConstantCases": {"LocalFlags"},
    "Async28Cases": {"CancelLinksLast"},
    "TaskExceptionCases": {"AggregateCancellation"},
    "Json32Cases": {
        "CharsKeys", "EncodedKeys", "EncodedProperties", "OptionsCopy",
        "RejectNonFinite", "StringKeys", "Utf8Keys", "ValueTokens",
    },
    "JsonString32Cases": {
        "Document", "EmptyRaw", "InvalidRaw", "MissingRaw", "MixedSegments",
        "Node", "Raw", "RawIndented", "Segments", "Serialize", "SplitUtf16", "SplitUtf8",
    },
}


def select(lines):
    selected = {}
    for row in lines:
        owner, method, *values = row.split("\t")
        if method not in TARGETS.get(owner, ()):
            continue
        key = owner + "::" + method
        if key in selected or len(values) != 5 or any(not -(2**31) <= int(v) < 2**31 for v in values):
            raise ValueError(f"invalid or duplicate reference row for {key}")
        selected[key] = row
    missing = {owner + "::" + method for owner, methods in TARGETS.items() for method in methods}
    missing.difference_update(selected)
    if missing:
        raise ValueError(f"missing reference rows {sorted(missing)}")
    return selected


def compare(work, hosts, runtime):
    app = work / "Priority.dll"
    deps = [runtime / name for name in (
        "Microsoft.VisualBasic.Core.dll", "System.Runtime.dll", "System.Private.CoreLib.dll",
        "System.Memory.dll", "System.Text.Encodings.Web.dll", "System.Text.Json.dll")]
    plain, traced = [hosts / name for name in ("priority_plain.exe", "compat_priority.exe")]
    count = verify.prepare(work)
    lines = (work / "cases.tsv").read_text(encoding="utf-8").splitlines()
    if len(lines) != count:
        raise ValueError("incomplete oracle output")
    cases = select(lines)
    inputs = work / "mixed.tsv"
    inputs.write_text("\n".join(cases.values()) + "\n", encoding="utf-8", newline="\n")
    hashes = {path: verify.image_digest(path) for path in [app, inputs, plain, traced, *deps]}
    if len(set(hashes.values())) != len(hashes):
        raise ValueError("duplicate input")
    (work / "inputs.sha256").write_text(
        "".join(f"{value}  {path}\n" for path, value in hashes.items()), encoding="utf-8")
    args = [arg for path in deps for arg in ("--load", path)] + [app, inputs]
    expected = [f"PASS {name} 5" for name in cases]
    expected.append(f"NovaCLR priority methods={len(cases)} rows={len(cases) * 5} exceptions=0")
    for host, cmd in [(plain, args), (traced, ["--trace-images", *args, "raw-images.tsv"])]:
        output = verify.run(work, host, *cmd)
        (work / (host.stem + ".log")).write_text("\n".join(output) + "\n", encoding="utf-8")
        if output != expected:
            raise ValueError(f"incorrect result from {host}")
    if any(verify.image_digest(path) != value for path, value in hashes.items()):
        raise ValueError("inputs changed during execution")
    verify.traces(work, set(cases), hashes[app], {hashes[path] for path in deps})
    print("PASS plain and traced", expected[-1])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    directory = args.output.resolve()
    directory.mkdir(parents=True)
    fx = Path(shutil.which("dotnet")).resolve().parent / "shared/Microsoft.NETCore.App/10.0.14"
    compare(directory, args.hosts.resolve(strict=True), fx)
