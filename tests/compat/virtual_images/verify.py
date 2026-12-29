"""Cross-image class slots, hidden declarations and checked metadata negatives."""

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
FX = "10.0.14"
SDK = "10.0.403"
INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)
LIBS = ("SlotBase", "SlotTwin")
ENTRIES = ("Original", "External", "Override", "Nested", "NewSlot", "NewNested",
           "Sealed", "Alias", "AliasNested", "EqualRid", "Varying", "Save", "Restore", "Null",
           "Abstract", "AbstractNested")
BAD = {
    "final-parent": ("Original", 3, "dispatch: override of final method"),
    "final-import": ("Original", 3, "dispatch: override of final method"),
    "visibility": ("Original", 3, "dispatch: reduced override visibility"),
    "no-slot": ("Original", 5, "dispatch: no local virtual slot"),
    "signature": ("Original", 4, "missing imported method"),
    "ambiguous": ("Original", 3, "dispatch: duplicate method"),
    "wrong-image": ("Alias", 3, "operand type mismatch"),
    "overload": ("Original", 3, "operand type mismatch"),
    "abstract-call": ("Abstract", 3, "direct call to imported abstract method"),
    "missing-body": ("Abstract", 3, "missing imported virtual implementation"),
    "wrong-owner": ("NewNested", 3, "operand type mismatch"),
}


def run(work, label, *command, tier=0, exit_code=0):
    ignored = {"platform", "dotnet_tieredcompilation", "complus_tieredcompilation"}
    env = {k: v for k, v in os.environ.items() if k.casefold() not in ignored}
    env.update(DOTNET_CLI_UI_LANGUAGE="en", DOTNET_TieredCompilation=str(tier))
    proc = subprocess.run(command, cwd=work, env=env, timeout=360, capture_output=True,
                          encoding="utf-8", errors="replace")
    for suffix, text in (("out", proc.stdout), ("err", proc.stderr)):
        (work / f"{label}.{suffix}").write_text(text, encoding="utf-8")
    if proc.returncode != exit_code:
        raise RuntimeError(f"{label} exited {proc.returncode}\n{proc.stdout}\n{proc.stderr}")
    return proc.stdout.splitlines(), proc.stderr.splitlines()


def reference(work, folder):
    dll = folder / "SlotClient.dll"
    for name in (*LIBS, "SlotClient"):
        print(name, hashlib.sha256((folder / f"{name}.dll").read_bytes()).hexdigest(), flush=True)
    result = None
    for tier in (0, 1):
        lines, errors = run(work, f"reference-{tier}", "dotnet", "--fx-version", FX, dll, tier=tier)
        if errors or not lines or lines[0] != FX or len(lines) != len(ENTRIES) + 1:
            raise ValueError(f"unexpected reference output {lines} {errors}")
        if result is not None and lines != result:
            raise ValueError("reference execution changed with tiering")
        result = lines
    rows = {}
    for name, line in zip(ENTRIES, result[1:], strict=True):
        owner, method, *values = line.split("\t")
        if (owner != "SlotClient" or method != name or len(values) != len(INPUTS) or
                any(not -(2**31) <= int(v) < 2**31 for v in values)):
            raise ValueError(f"invalid reference row {line}")
        rows[name] = line
    print(f".NET {FX} virtual identities verified, methods={len(rows)} rows={len(rows) * 5}", flush=True)
    return rows


def command(work, host, folder, rows, entries, libs):
    table = work / "expected.tsv"
    table.write_text("".join(rows[name] + "\n" for name in entries), encoding="utf-8", newline="\n")
    loads = [arg for name in libs for arg in ("--load", folder / f"{name}.dll")]
    return host, *loads, folder / "SlotClient.dll", table


def compare(work, host, folder, rows, label, entries=ENTRIES, libs=LIBS):
    case = work / label
    case.mkdir()
    output, errors = run(case, "native", *command(case, host, folder, rows, entries, libs))
    expected = [f"PASS SlotClient::{name} 5" for name in entries]
    expected.append(f"NovaCLR priority methods={len(entries)} rows={5 * len(entries)} exceptions=0")
    if output != expected or errors:
        raise ValueError(f"{label} mismatch {output} {errors}")
    print(label, output[-1], flush=True)


def reject(work, host, folder, rows, label, entry, status, reason, libs=LIBS):
    case = work / label
    if label in BAD:
        if len(list(case.glob("*.dll"))) != 1:
            raise ValueError(f"expected a single changed DLL in {case}")
        for image in (*LIBS, "SlotClient"):
            target = case / f"{image}.dll"
            if not target.exists():
                shutil.copyfile(folder / target.name, target)
            elif target.read_bytes() == (folder / target.name).read_bytes():
                raise ValueError(f"mutation did not change {target}")
        folder = case
    else:
        case.mkdir()
    args = command(case, host, folder, rows, (entry,), libs)
    output, errors = run(case, "native", *args, exit_code=1)
    values = rows[entry].split("\t")[2:]
    expected = []
    for x, value in zip(INPUTS, values, strict=True):
        mark = 2**31 - 1 if int(value) == -(2**31) else -(2**31)
        expected.append(f"SlotClient::{entry} input={x} expected={value} actual={mark} status={status}")
    method = ("SlotBase.dll!Remote.Kernel.Probe" if label == "wrong-owner"
              else f"SlotClient.dll!SlotClient.{entry}")
    if (output != ["NovaCLR priority methods=1 rows=5 exceptions=0"] or
            len(errors) != len(expected) * 2 or errors[::2] != expected or
            any(reason not in line or "IL_" not in line or f"[{method}]" not in line
                for line in errors[1::2])):
        raise ValueError(f"{label} unexpected rejection {output} {errors}")
    print(label, "5 rejected", status, flush=True)


def verify(work, host):
    sdk, _ = run(work, "sdk", "dotnet", "--version")
    if sdk != [SDK]:
        raise RuntimeError(f"recheck IL against SDK {SDK} before using {sdk}")
    run(work, "build", "dotnet", "build", HERE / "SlotClient.csproj", "--nologo", "-m:1",
        "-c", "Release", "--artifacts-path", work, "-p:NuGetAudit=false")
    folder = work / "bin/SlotClient/release"
    rows = reference(work, folder)
    if host is None:
        return
    compare(work, host, folder, rows, "direct")
    compare(work, host, folder, rows, "reverse", libs=LIBS[::-1])
    subset = tuple(name for name in ENTRIES if name not in ("Alias", "AliasNested"))
    compare(work, host, folder, rows, "base-only", subset, ("SlotBase",))
    # The writer opens intact inputs only. Mutated images are never loaded by .NET.
    cases, errors = run(work, "copies", "dotnet", "--fx-version", FX, folder / "SlotClient.dll", work)
    if cases != list(BAD) or errors:
        raise ValueError(f"unexpected negative set {cases} {errors}")
    for name, spec in BAD.items():
        reject(work, host, folder, rows, name, *spec)
    reject(work, host, folder, rows, "missing-base", "Original", 5, "unsupported", ("SlotTwin",))
    reject(work, host, folder, rows, "missing-twin", "Alias", 5, "unsupported", ("SlotBase",))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--native", type=Path, help="path to priority_plain")
    mode.add_argument("--reference-only", action="store_true")
    parser.add_argument("--output", type=Path, help="fresh directory to retain all inputs and logs")
    args = parser.parse_args()
    if args.output:
        out = args.output.resolve()
        out.mkdir(parents=True)
    else:
        out = Path(tempfile.mkdtemp(prefix="novaclr-virtual-images-")).resolve()
    try:
        verify(out, args.native.resolve(strict=True) if args.native else None)
    except BaseException:
        print("Retained inputs and results", out)
        raise
    if not args.output:
        shutil.rmtree(out)
