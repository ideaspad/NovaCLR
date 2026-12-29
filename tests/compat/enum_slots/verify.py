"""Compare named enum slots on real cross-assembly generic calls with .NET 10."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parent


def capture(args, work):
    return subprocess.check_output(args, text=True, cwd=work, timeout=240).splitlines()


def compiler(work):
    sdk = capture(["dotnet", "--version"], work)[0]
    rows = capture(["dotnet", "--list-sdks"], work)
    home = next((Path(line[len(sdk) + 2:-1]) for line in rows if line.startswith(sdk + " [")), None)
    if not home or not sdk.startswith("10."):
        raise RuntimeError("Use a .NET 10 SDK")
    refs = home.parent / "packs" / "Microsoft.NETCore.App.Ref"
    ref = max((p for p in refs.iterdir() if re.fullmatch(r"10\.0\.\d+", p.name)),
              key=lambda p: int(p.name.rsplit(".", 1)[1]))
    print("SDK", sdk, "reference pack", ref.name, flush=True)
    return home / sdk / "Roslyn/bincore/csc.dll", ref / "ref/net10.0"


def build(work):
    csc, reference = compiler(work)
    normal = work / "normal"
    normal.mkdir()

    def assembly(name, source, libraries=(), out=normal, define=None):
        kind = "exe" if name == "Caller" else "library"
        command = ["dotnet", csc, "-nologo", "-noconfig", "-nostdlib+", "-langversion:14",
                   "-warnaserror+", "-optimize+", "-deterministic+", "-debug-", "-target:" + kind,
                   "-out:" + str(out / (name + ".dll"))]
        for lib in ("System.Runtime", "System.Console", "System.Collections"):
            command.append("-r:" + str(reference / (lib + ".dll")))
        for lib in libraries:
            alias = "mirror=" if lib == "Mirror" else ""
            command.append("-r:" + alias + str(out / (lib + ".dll")))
        if define:
            command.append("-define:" + define)
        subprocess.run([*command, ROOT / (source + ".cs")], cwd=out, timeout=180, check=True)

    assembly("Codes", "Codes")
    assembly("Mirror", "Codes")
    refs = ["Codes", "Mirror"]
    assembly("Leaf", "Leaf", refs)
    assembly("Relay", "Relay", [*refs, "Leaf"])
    assembly("Caller", "Caller", [*refs, "Leaf", "Relay"])
    framework = {"name": "Microsoft.NETCore.App", "version": "10.0.0"}
    config = {"runtimeOptions": {"tfm": "net10.0", "framework": framework}}
    (normal / "Caller.runtimeconfig.json").write_text(json.dumps(config), encoding="utf8")
    for mode in ("strict", "wrong"):
        out = work / mode
        shutil.copytree(normal, out)
        assembly("Leaf", "Leaf", refs, out, mode.upper())


def verify(work, native, frames):
    single = batch = rejected = 0
    for mode in ("normal", "strict", "wrong"):
        folder = work / mode
        rows = capture(["dotnet", "Caller.dll"], folder)
        if len(rows) != 22 or not rows[0].startswith("10."):
            raise RuntimeError("incomplete reference")
        (work / (mode + ".txt")).write_text("\n".join(rows) + "\n", encoding="utf8")
        core = Path(rows[1])
        runtime = core.with_name("System.Runtime.dll")
        print(mode, rows[0], *rows[2:], sep="\n", flush=True)
        for file in [*sorted(folder.glob("*.dll")), runtime, core]:
            print(file.name, hashlib.sha256(file.read_bytes()).hexdigest(), flush=True)
        exceptions = {row for row in rows[2:] if len(row.split()) != 11}
        required = {"strict": {"Strict VerificationException", "Chain VerificationException"},
                    "wrong": {"Direct MissingMethodException"}}.get(mode, set())
        if exceptions != required:
            raise RuntimeError((required, exceptions))
        if not native:
            continue
        if frames:
            subprocess.run([frames, mode], cwd=folder, check=True, timeout=180)
        expected = [row.split()[0] + " rejected" if row in required or row.startswith("Guard ") else row
                    for row in rows[2:]] + [rows[2]]
        offline = [row.split()[0] + " rejected" if row.split()[0] in ("Day", "Kind") else row
                   for row in expected]
        runs = [(mode, [], offline), (mode, [runtime, core], expected)]
        if mode == "normal":
            if frames:
                subprocess.run([frames, runtime, core], cwd=folder, check=True, timeout=180)
            missing = ["ReadOther rejected", "Strict rejected", "Relay rejected", "Chain rejected"]
            runs.append(("missing", [], missing + offline))
            late = ["Day rejected", "Kind rejected"] * 2
            runs.append(("late", [runtime, core], late + expected))
            # Invalid metadata is a native rejection control only. Keep the
            # reference inputs and the other Shared.Code declaration intact.
            broken = work / "broken"
            shutil.copytree(folder, broken)
            mirror = broken / "Mirror.dll"
            data = mirror.read_bytes()
            if data.count(b"value__\0") != 1:
                raise RuntimeError("expected a unique enum storage name")
            mirror.write_bytes(data.replace(b"value__\0", b"vAlue__\0"))
            runs.append(("broken", [], [rows[2], "ReadOther rejected", rows[2]]))
        for label, extra, want in runs:
            location = work / "broken" if label == "broken" else folder
            actual = capture([native, label, *extra], location)
            if actual != want:
                raise RuntimeError((label, want, actual))
            category = "registered" if extra else "offline"
            (work / (label + "-" + category + ".txt")).write_text("\n".join(actual) + "\n", encoding="utf8")
            failed = sum(row.endswith(" rejected") for row in actual)
            single += 10 * (len(actual) - failed)
            batch += len(actual) - failed
            rejected += 2 * failed
            print(label, category, "matched", flush=True)
    if native:
        print("single", single, "batch", batch, "rejected", rejected, flush=True)


def run(work, native, frames):
    os.environ.update(Platform="AnyCPU", LIB="", DOTNET_CLI_UI_LANGUAGE="en",
                      DOTNET_CLI_TELEMETRY_OPTOUT="1", DOTNET_NOLOGO="1")
    build(work)
    verify(work, native, frames)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    choice = parser.add_mutually_exclusive_group(required=True)
    choice.add_argument("--reference-only", action="store_true")
    choice.add_argument("--native", type=Path)
    parser.add_argument("--frames", type=Path)
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    if args.frames and args.reference_only:
        parser.error("--frames requires --native")
    program = args.native.resolve(strict=True) if args.native else None
    probe = args.frames.resolve(strict=True) if args.frames else None
    if args.out:
        folder = args.out.resolve()
        folder.mkdir(parents=True)
        run(folder, program, probe)
    else:
        with tempfile.TemporaryDirectory(prefix="novaclr-enum-slots-") as temp:
            run(Path(temp).resolve(), program, probe)
