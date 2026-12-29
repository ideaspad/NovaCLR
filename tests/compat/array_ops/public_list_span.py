"""Replay public CollectionsMarshal.AsSpan<int> under the plain priority ABI host.

python -B tests/compat/array_ops/public_list_span.py --native PLAIN --limits LIMITS [--audit HOST] --out NEW
SDK 10.0.403 and x64 Microsoft.NETCore.App 10.0.14 are required.
"""
import argparse
from hashlib import sha256
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


# Calls per input, independent of dispatcher traces.
GROWTH = {
    "Generations": 5, "CrossFrame": 3, "RebindRef": 2, "LastBorrowGone": 3,
    "DoubleCharge": 2, "SameCapacity": 2, "LastFrameRoot": 1, "AddressOnly": 2,
    "ReleasedArgument": 1, "BackEdge": 1, "Overwrite": 2, "ExceptionReleased": 1,
    "UnusedAfterCallback": 1, "CapacityOps": 4,
}
METHODS = (
    "Alias", "Replace", "Restore", "Null", "Bounds", "Empty",
    "Hold", "Invalid", "Nested", "Release", "Reuse", "PassSpan",
    "PassReadonly", "PassElement", "StoreAfterCall", "Callback", "Unwind", "SliceEdges",
    "PassIn", "Returned", "Recursive", "RefOnly", "Paired", "StackOnly",
    "FilterRelease", "NullList", "AliasedWrite", "SplitOwner", *GROWTH,
    "ReturnBeforeRead", "Redirect", "BranchBeforeOverwrite", "LastReadBeforeTry", "BeforeTryNoRead",
    "LastReadInsideTry", "LastReadInsideFinally",
)
CORE = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28"


def verify_events(work, caller, selected):
    source = sha256(caller.read_bytes()).hexdigest()
    counts = {f"PublicListSpan::{name}": 0 for name in selected}
    callers = {name: set() for name in counts}
    target = None
    active = None
    for row in (work / "managed.tsv").read_text(encoding="utf-8").splitlines():
        fields = row.split("\t")
        if len(fields) not in (8, 9):
            raise AssertionError(f"malformed managed event: {row}")
        if fields[7] != "System.Runtime.InteropServices.CollectionsMarshal::AsSpan":
            continue
        if (len(fields) != 9 or fields[0] not in counts or fields[1] != source or fields[5] != CORE
                or not fields[4].startswith("2B") or not fields[6].startswith("06")):
            raise AssertionError(f"unexpected AsSpan edge: {row}")
        if target is None:
            target = fields[6]
        if target != fields[6]:
            raise AssertionError("inconsistent AsSpan MethodDef")
        if active is None and fields[8] == "enter":
            active = fields[:8]
        elif fields[:8] == active and fields[8] == "return":
            active = None
            counts[fields[0]] += 1
            callers[fields[0]].add(fields[2])
        else:
            raise AssertionError(f"unpaired AsSpan edge: {row}")
    if active is not None or min(counts.values()) < 5:
        raise AssertionError(f"incomplete AsSpan calls: {counts}")
    # The same MethodSpec is used in the outer method and its helper.
    # One event from only the outer method cannot prove callback reentry.
    for name in ("PassSpan", "PassElement", "Callback", "Unwind", "FilterRelease", "Recursive",
                 "SplitOwner", "Generations", "CrossFrame", "AddressOnly"):
        if len(callers[f"PublicListSpan::{name}"]) < 2:
            raise AssertionError(f"missing nested AsSpan caller: {name}")
    for name, amount in GROWTH.items():
        if counts[f"PublicListSpan::{name}"] != amount * 5:
            raise AssertionError(f"wrong number of AsSpan invocations in {name}")
    for name, amount in (("ReturnBeforeRead", 5), ("Redirect", 5), ("BranchBeforeOverwrite", 8),
                         ("LastReadBeforeTry", 5), ("BeforeTryNoRead", 5),
                         ("LastReadInsideTry", 5), ("LastReadInsideFinally", 5)):
        if counts[f"PublicListSpan::{name}"] != amount:
            raise AssertionError(f"wrong number of conditional AsSpan invocations in {name}")
    print(f"PASS managed AsSpan: {sum(counts.values())} returns across {len(selected)} entries")


def run(native, limits, work, audit=None):
    work.mkdir(parents=True)
    (work / "global.json").write_text(
        '{"sdk":{"version":"10.0.403","rollForward":"disable"}}\n', encoding="utf-8")
    (work / "Caller.csproj").write_text(
        '<Project Sdk="Microsoft.NET.Sdk"><PropertyGroup><TargetFramework>net10.0</TargetFramework>'
        '<OutputType>Exe</OutputType><LangVersion>14</LangVersion><NuGetAudit>false</NuGetAudit>'
        '</PropertyGroup></Project>\n', encoding="utf-8")
    shutil.copyfile(Path(__file__).with_name("PublicListSpan.cs.in"), work / "Program.cs")
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"PLATFORM", "LIB"}}
    env.update(DOTNET_NOLOGO="1", DOTNET_CLI_TELEMETRY_OPTOUT="1")
    subprocess.run(["dotnet", "build", "-c", "Release", "--disable-build-servers", "-m:1"],
                   cwd=work, env=env, check=True, timeout=240)
    caller = work / "bin/Release/net10.0/Caller.dll"
    ref = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller], check=True,
                         cwd=work, env=env, text=True, capture_output=True, timeout=60)
    core = Path(ref.stderr.strip())
    if core.parent.name != "10.0.14" or sha256(core.read_bytes()).hexdigest() != CORE:
        raise AssertionError(f"unexpected CoreLib {core}")
    values = [line.split() for line in ref.stdout.splitlines()]
    if len(values) != 5 or any(len(row) != len(METHODS) for row in values):
        raise AssertionError("incomplete reference")
    inputs = dict(zip(METHODS, zip(*values, strict=True), strict=True))
    dependencies = [core, *(core.parent / f"System.{name}.dll" for name in (
        "Runtime", "Collections", "Runtime.InteropServices"))]

    def replay(label, names, images, failure=None, trace=False):
        cases = work / f"{label}.tsv"
        cases.write_text("".join("\t".join(("PublicListSpan", name, *inputs.get(name, inputs["Null"]))) + "\n"
                                 for name in names), encoding="ascii")
        loads = [word for image in images for word in ("--load", image)]
        command = [audit if trace else native, *loads, caller, cases]
        if trace:
            command.extend((work / "raw.tsv", work / "managed.tsv"))
        result = subprocess.run(command, text=True,
                                cwd=work, env=env, capture_output=True, timeout=120)
        (work / f"{label}.log").write_text(result.stdout + result.stderr, encoding="utf-8")
        if failure:
            status, reason = failure
            if (not result.returncode or result.stderr.count(f" status={status}\n") != 5
                    or result.stderr.count(reason) != 5 or "sentinel overwritten" in result.stderr):
                raise AssertionError(f"{label}: {result.stderr}")
            return
        want = [f"PASS PublicListSpan::{name} 5" for name in names]
        want.append(f"NovaCLR priority methods={len(names)} rows={len(names) * 5} exceptions=0")
        if result.returncode or result.stderr or result.stdout.splitlines() != want:
            raise AssertionError(result.stdout + result.stderr)

    replay("matches", METHODS, dependencies)
    replay("missing", ["Alias"], dependencies[:-1], (5, "missing identity"))
    replay("escape", ["Escape"], dependencies, (3, "escaping frame or readonly address"))
    replay("other", ["Other"], dependencies, (5, "unsupported CollectionsMarshal.AsSpan signature"))
    replay("retained", ["Retained"], dependencies, (7, "list storage limit"))
    replay("read_after_finally", ["ReadAfterFinally"], dependencies, (7, "list storage limit"))
    replay("read_finally", ["ReadInFinally"], dependencies, (7, "list storage limit"))
    replay("live_alternate", ["LiveAlternate"], dependencies, (7, "list storage limit"))
    replay("last_borrow", ["LastBorrow"], dependencies, (7, "list storage limit"))
    replay("retained_argument", ["RetainedArgument"], dependencies, (7, "list storage limit"))
    replay("unsupported_copy", ["UnsupportedCopy"], dependencies, (5, "unsupported projected span receiver"))
    replay("escape_by_ref", ["EscapeByRef"], dependencies, (3, "escaping frame or readonly address"))
    replay("filter_retained", ["FilterRetained"], dependencies, (7, "list storage limit"))
    replay("wrong_element", ["WrongElement"], dependencies, (5, "unsupported typed slot"))
    replay("escaping_list", ["EscapingList"], dependencies, (5, "unsupported typed slot"))
    if audit:
        selected = ("PassSpan", "PassReadonly", "PassElement", "Callback", "Unwind", "SliceEdges",
                    "StackOnly", "FilterRelease", "Returned", "Recursive", "Paired",
                    "NullList", "AliasedWrite", "SplitOwner", *GROWTH,
                    "ReturnBeforeRead", "Redirect", "BranchBeforeOverwrite",
                    "LastReadBeforeTry", "BeforeTryNoRead", "LastReadInsideTry", "LastReadInsideFinally")
        replay("audit", selected, dependencies, trace=True)
        verify_events(work, caller, selected)
    checks = subprocess.run([limits, caller, *dependencies], text=True, capture_output=True,
                            cwd=work, env=env, timeout=180)
    (work / "limits.log").write_text(checks.stdout + checks.stderr, encoding="utf-8")
    if checks.returncode or checks.stderr:
        raise AssertionError(checks.stdout + checks.stderr)
    print(checks.stdout, end="")
    print(f"PASS public AsSpan: {len(METHODS) * 5} results, 70 refusal checks")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", required=True, type=Path)
    parser.add_argument("--limits", required=True, type=Path)
    parser.add_argument("--out", type=Path)
    parser.add_argument("--audit", type=Path)
    args = parser.parse_args()
    audit = args.audit.resolve() if args.audit else None
    if args.out:
        run(args.native.resolve(), args.limits.resolve(), args.out.resolve(), audit)
    else:
        with tempfile.TemporaryDirectory(prefix="novaclr-public-span-") as tmp:
            run(args.native.resolve(), args.limits.resolve(), Path(tmp) / "test", audit)


if __name__ == "__main__":
    main()
