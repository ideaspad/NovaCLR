"""Exercise C# 14 interactions against both NovaCLR public hosts in Release and Debug."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
INPUTS = (0, 1, -1, -2147483648, 2147483647)
METHODS = ("AddressOwner", "AliasAfterEvent", "BoxKey", "ConditionalBox", "EnumeratorCopy",
           "EventOrder", "FoldAfterWrite", "InvalidAlias", "Recovery", "StackAndHeap", "VariableArgs")
GAPS = ("BooleanArgument", "CollectionDuringEvent", "EventField")
# Both original images have Receiver::.ctor(int) at this MethodDef.
# Its IL_0006 is stfld Receiver::handlers (field 0x04000003).
RECEIVER_CTOR = "06000006"
# The byref newobj follows ldflda StrongBox<int>.Value. Debug has a leading nop.
SPAN_SITES = {"AddressOwner": 0x0B, "EnumeratorCopy": 0x0D, "InvalidAlias": 0x0F}


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def framework():
    # The SDK assembly references System.Runtime. The forwarded byref constructors
    # execute from CoreLib, so neither image on its own satisfies the reference.
    runtime = Path(shutil.which("dotnet")).resolve().parent / "shared/Microsoft.NETCore.App/10.0.14"
    manifest = HERE.parents[3] / "docs/evidence/bcl-phase3/inputs.sha256"
    locked = dict(line.split("  ", 1)[::-1] for line in manifest.read_text().splitlines())
    images = [runtime / name for name in ("System.Runtime.dll", "System.Private.CoreLib.dll")]
    for image in images:
        if digest(image) != locked["runtime/" + image.name]:
            raise ValueError(f"expected the pinned 10.0.14 {image.name}")
    return images


def run(work, name, *command):
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"PLATFORM", "LIB"}}
    env["DOTNET_PROCESSOR_COUNT"] = "1"
    result = subprocess.run(command, cwd=work, env=env, capture_output=True, timeout=240)
    (work / f"{name}.log").write_bytes(result.stdout)
    (work / f"{name}.err").write_bytes(result.stderr)
    return result.returncode, result.stdout.decode().splitlines(), result.stderr.decode().splitlines()


def prepare(folder, mode, unsupported, legacy_field):
    folder.mkdir()
    rc, _, errors = run(folder, "build", "dotnet", "build", HERE / "Interop16.csproj",
                        "--artifacts-path", folder, "-c", mode, "--nologo", "-m:1",
                        "-p:NuGetAudit=false")
    if rc or errors:
        raise ValueError(f"{mode} compiler failed, see {folder}")
    dll = folder / "bin/Interop16" / mode.lower() / "Interop16.dll"
    original = digest(dll)
    rc, output, errors = run(folder, "oracle", "dotnet", "--fx-version", "10.0.14", dll)
    if rc or errors or output[:1] != ["10.0.14"] or digest(dll) != original:
        raise ValueError(f"{mode} oracle failed")
    callback, *rows = output[1:]
    identities = [("InteropCases", name) for name in METHODS]
    identities.extend(("InteropBoundaries", name) for name in GAPS)
    tokens, cases, probes = {callback}, [], []
    if not legacy_field:
        if callback == RECEIVER_CTOR:
            raise ValueError("callback and constructor identities overlap")
        tokens.add(RECEIVER_CTOR)
    rejected, unlinked, sites = [], [], {}
    for row, entry in zip(rows, identities, strict=True):
        token, owner, method, *raw = row.split("\t")
        values = list(map(int, raw))
        if (token in tokens or (owner, method) != entry or len(values) != len(INPUTS) or
                any(not -(2**31) <= x < 2**31 for x in values)):
            raise ValueError(f"unexpected oracle row {row}")
        tokens.add(token)
        target = row.split("\t", 1)[1]
        if owner == "InteropCases":
            cases.append(target)
            if method not in SPAN_SITES or legacy_field:
                continue
            offset = SPAN_SITES[method] + (mode == "Debug")
            sites[f"{owner}::{method}"] = (token, f"IL_{offset:04X}")
        else:
            probes.append(target)
            if method not in unsupported:
                continue
        site = owner + "." + method
        errors = unlinked if owner == "InteropCases" else rejected
        if owner == "InteropCases":
            reason = "unbound span signature"
        elif method == "CollectionDuringEvent":
            site, token = "ThinReceiver.Collect", callback
            offset = 1 if mode == "Debug" else 0
            reason = "unsupported collection during callback"
        elif method == "BooleanArgument":
            offset, reason = 5, "unsupported call signature"
        elif not legacy_field:
            site, token = "Receiver..ctor", RECEIVER_CTOR
            offset, reason = 6, "unsupported type outside a local slot"
        else:
            offset, reason = 0, "unsupported method, sections or locals"
        for x, value in zip(INPUTS, values, strict=True):
            sentinel = 2147483647 if value == -2147483648 else -2147483648
            errors.append(f"{owner}::{method} input={x} expected={value} actual={sentinel} status=5")
            errors.append(f"  invoke: 0x{token} IL_{offset:04X}: {reason} [Interop16.dll!{site}]")
    if not all(re.fullmatch(r"06[0-9A-F]{6}", t) for t in tokens):
        raise ValueError("invalid MethodDef identity")
    probes.append(cases[METHODS.index("Recovery")])
    for file, lines in (("cases.tsv", cases), ("boundaries.tsv", probes)):
        (folder / file).write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")
    return dll, rejected, unlinked, sites


def verify(work, hosts, baseline=False, b20=False, legacy_field=False):
    if hosts[0].samefile(hosts[1]):
        raise ValueError("supply distinct traced and plain hosts")
    before = {str(path): digest(path) for path in hosts}
    unsupported = GAPS if baseline else GAPS[1:] if b20 else GAPS[2:]
    legacy_field = baseline or b20 or legacy_field
    supported = [name for name in GAPS if name not in unsupported]
    images = [] if legacy_field else framework()
    loads = [part for image in images for part in ("--load", image)]
    report = {"hosts": before, "assemblies": {}, "subject": "NovaCLR C ABI interpreter",
              "reference": "Microsoft .NET 10.0.14", "inputs": INPUTS, "cases": METHODS,
              "unsupported": unsupported, "source": {f: digest(HERE / f) for f in
                                             ("InteropCases.cs", "Program.cs", "Interop16.csproj")}}
    if images:
        report["dependencies"] = {str(image): digest(image) for image in images}
    passed = [f"PASS InteropCases::{name} 5" for name in METHODS]
    partial = [row for name, row in zip(METHODS, passed, strict=True) if name not in SPAN_SITES]
    passed.append(f"NovaCLR priority methods={len(METHODS)} rows={len(METHODS) * 5} exceptions=0")
    boundary = ["PASS InteropCases::Recovery 5", "NovaCLR priority methods=4 rows=20 exceptions=0"]
    if supported:
        report["supported_boundaries"] = supported
        boundary[:0] = [f"PASS InteropBoundaries::{name} 5" for name in supported]
    failures = []
    for mode in ("Release", "Debug"):
        folder = work / mode
        dll, rejected, unlinked, sites = prepare(folder, mode, unsupported, legacy_field)
        pins = {p: digest(p) for p in (dll, folder / "cases.tsv", folder / "boundaries.tsv")}
        for name, exe in zip(("native", "plain"), hosts, strict=True):
            trace = ["raw.tsv"] if name == "native" else []
            if images:
                result = run(folder, name + "-unlinked", exe, dll, "cases.tsv")
                if result != (1, [*partial, passed[-1]], unlinked):
                    failures.append(f"{mode}/{name}-unlinked.log or .err")
            result = run(folder, name, exe, *loads, dll, "cases.tsv", *trace)
            if result != (0, passed, []):
                failures.append(f"{mode}/{name}.log or .err")
            result = run(folder, name + "-boundary", exe, *loads, dll, "boundaries.tsv")
            if result != (1, boundary, rejected):
                failures.append(f"{mode}/{name}-boundary.log or .err")
        if not all(digest(p) == h for p, h in pins.items()):
            raise ValueError("host inputs changed")
        traced = set()
        constructors = dict.fromkeys(sites, 0)
        for row in (folder / "raw.tsv").read_text(encoding="ascii").splitlines():
            caller, site, opcode, token, entry, method = row.split("\t")
            if (not caller or not re.fullmatch(r"IL_[0-9A-F]{4}", site)
                    or not re.fullmatch(r"06[0-9A-F]{6}", method)
                    or not re.fullmatch(r"[0-9A-F]{8}", token)
                    or not re.fullmatch(r"[0-9A-F]{2,4}", opcode)):
                raise ValueError("invalid trace row")
            traced.add(entry)
            if caller == entry and sites.get(entry) == (method, site):
                if opcode != "73" or not token.startswith("0A") or token == "0A000000":
                    raise ValueError("invalid span newobj trace")
                constructors[entry] += 1
        if any(count != len(INPUTS) for count in constructors.values()):
            failures.append(mode + "/span newobj trace")
        if traced != {f"InteropCases::{name}" for name in METHODS}:
            failures.append(mode + "/raw.tsv")
        report["assemblies"][mode] = {"dll": digest(dll), "cases": pins[folder / "cases.tsv"],
                                      "boundaries": pins[folder / "boundaries.tsv"],
                                      "trace": digest(folder / "raw.tsv")}
    release, debug = report["assemblies"].values()
    if release["dll"] == debug["dll"] or any(release[k] != debug[k] for k in ("cases", "boundaries")):
        raise ValueError("expected distinct images with equal Microsoft results")
    if before != {str(path): digest(path) for path in hosts}:
        raise ValueError("host changed during execution")
    if any(digest(image) != report["dependencies"][str(image)] for image in images):
        raise ValueError("dependency changed during execution")
    report["failures"] = failures
    report["accepted"] = not failures
    (work / "summary.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    if failures:
        raise ValueError(f"unexpected results in {work}: {failures}")
    print("Release and Debug, each host per mode:", passed[-1],
          f"plus {len(supported) * 5} boundary rows, {len(unsupported) * 5} rejections and recovery")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--output", type=Path)
    versions = parser.add_mutually_exclusive_group()
    versions.add_argument("--baseline", action="store_true", help="Expect the three SDK16 rejections")
    versions.add_argument("--b20", action="store_true", help="Expect SDK17 through SDK20 callback rejection")
    versions.add_argument("--legacy-field", action="store_true",
                          help="Expect the previous EventField entry rejection after callback support")
    args = parser.parse_args()
    hosts = (args.native.resolve(strict=True), args.plain.resolve(strict=True))
    if args.output:
        work = args.output.resolve()
        work.mkdir(parents=True)
    else:
        work = Path(tempfile.mkdtemp(prefix="nclr-interop16-")).resolve()
    print("Output", work, flush=True)
    verify(work, hosts, args.baseline, args.b20, args.legacy_field)
