"""Isolated C# 14 compilation. No package feeds, project build, or compilation of NovaCLR."""
from hashlib import sha256
import json
import os
from pathlib import Path
import shutil
import subprocess

import gaps
from assign import PACK_VERSION, SDK, digest, require

HERE = Path(__file__).resolve().parent
READERS = [
    Path("tools/compat/coverage/Calls.cs"),
    Path("tools/compat/surface/Signatures.cs"),
    gaps.ARCHIVE / "FamilyCases.cs",
]
FILES = [HERE / name for name in ("AssemblyCases.cs", "Oracle.cs", "Payload.cs")] + READERS
CONFIG = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
          "framework": {"name": "Microsoft.NETCore.App", "version": PACK_VERSION}}}
ARTIFACTS = ("priority/AssemblyCases.dll", "Oracle.dll", "Reader.dll", "runtime.json",
             "low/Peer.dll", "high/Peer.dll")


def invoke(command, path, **kwargs):
    return subprocess.run(command, cwd=path, capture_output=True, timeout=150, **kwargs)


def run(command, work):
    result = invoke(command, work)
    if result.returncode or result.stderr:
        message = (result.stdout + result.stderr).decode("utf8", errors="replace")
        raise ValueError(f"failed command {command[0]} with exit {result.returncode}\n{message}")
    return result.stdout


class Fixture:
    def __init__(self, dotnet):
        self.dotnet = dotnet.resolve()
        base = self.dotnet.parent
        self.csc = base / "sdk" / SDK / "Roslyn/bincore/csc.dll"
        self.pack = base / "packs/Microsoft.NETCore.App.Ref" / PACK_VERSION / "ref/net10.0"
        self.references = sorted(self.pack.glob("*.dll"))
        require(len(self.references) == 167, "incorrect reference assembly inventory")
        self.hashes = {path.name: digest(path) for path in [self.csc, *FILES, Path(__file__)]}
        self.hashes["pack"] = sha256("".join(digest(path) for path in self.references).encode()).hexdigest()
        require(self.hashes["pack"] == "184f28bcb165c069140837e5f8291e05fbd251c7dc19b964a3482084be92d328",
                "unexpected 10.0.14 reference images")

    def compile(self, work, target, files, resources=(), extra=(), exe=False):
        folder = (work / target).parent
        folder.mkdir(parents=True, exist_ok=True)
        lines = ["-nologo", "-nostdlib+", "-nullable:enable", "-optimize+", "-deterministic+",
                 "-langversion:14.0", "-utf8output", "-warnaserror+", "-debug-",
                 "-target:" + ("exe" if exe else "library"), f'-out:"{target}"']
        lines.extend(f'-r:"{ref}"' for ref in self.references)
        lines.extend(f'-resource:"{file}",{key}' for file, key in resources)
        lines.extend(extra)
        lines.extend(f'"{path.resolve()}"' for path in files)
        response = folder / (Path(target).stem + ".rsp")
        response.write_text("\n".join(lines) + "\n", encoding="utf-8-sig")
        run([self.dotnet, self.csc, "-noconfig", "@" + str(response)], work)

    def build(self, work):
        manifest = work / "build.json"
        prior = json.loads(manifest.read_bytes()) if manifest.exists() else {}

        def ready(file, *inputs):
            keys = ("pack", "csc.dll", *inputs)
            return (all(self.hashes[k] == prior.get("inputs", {}).get(k) for k in keys)
                    and (work / file).is_file() and digest(work / file) == prior["artifacts"].get(file))

        work.mkdir(parents=True, exist_ok=True)
        (work / "runtime.json").write_text(json.dumps(CONFIG), encoding="utf8")
        for name, word in (("high", "751df009"), ("low", "248a001e"), ("self", "19ce347b")):
            (work / (name + ".bin")).write_bytes(bytes.fromhex(word))
        for tag in ("low", "high"):
            if not ready(tag + "/Peer.dll", "Payload.cs", "fixture.py"):
                self.compile(work, tag + "/Peer.dll", [HERE / "Payload.cs"],
                             [(tag + ".bin", "marker.bin")], ["-define:" + tag.upper()])
        inputs = ("fixture.py", "Payload.cs", "AssemblyCases.cs")
        if not ready("priority/AssemblyCases.dll", *inputs):
            self.compile(work, "priority/AssemblyCases.dll", [HERE / "AssemblyCases.cs"],
                         [("high/Peer.dll", "high.dll"), ("low/Peer.dll", "low.dll"), ("self.bin", "marker.bin")])
        if not ready("Oracle.dll", *inputs, "Oracle.cs"):
            self.compile(work, "Oracle.dll", [HERE / "Oracle.cs"],
                         extra=["-r:priority/AssemblyCases.dll"], exe=True)
        imports = work / "Imports.cs"
        imports.write_text("".join(f"global using System{ns};\n" for ns in
                           ("", ".Collections.Generic", ".IO", ".Linq", ".Net.Http", ".Threading",
                            ".Threading.Tasks")), encoding="utf8")
        if not ready("Reader.dll", "fixture.py", *(p.name for p in READERS)):
            self.compile(work, "Reader.dll", [imports, *READERS], exe=True)
        state = {"inputs": self.hashes, "artifacts": {k: digest(work / k) for k in ARTIFACTS}}
        manifest.write_text(json.dumps(state, indent=2, sort_keys=True) + "\n", encoding="utf8")
        return state

    def reference(self, cache, out):
        # Keep exactly one copy of the fixture in this replay. Resolve all runs
        # against these same bytes, independent of the upstream priority corpus.
        self.build(cache)
        app = out / "priority/AssemblyCases.dll"
        app.parent.mkdir()
        for name in ("AssemblyCases.dll", "Oracle.dll", "runtime.json"):
            src = cache / ("priority" if name == app.name else "") / name
            shutil.copyfile(src, app.parent / name)
        oracle = run([self.dotnet, "exec", "--runtimeconfig", "runtime.json", "Oracle.dll"], app.parent)
        metadata = run([self.dotnet, "exec", "--runtimeconfig", "runtime.json", cache / "Reader.dll", app],
                       app.parent)
        rows = [row for row in map(json.loads, metadata.splitlines()) if row["suite"] == "priority"]
        (out / "calls.json").write_text(json.dumps(rows, sort_keys=True, indent=2) + "\n", encoding="utf8")
        (out / "cases.tsv").write_bytes(oracle)
        require(digest(app) == digest(cache / "priority/AssemblyCases.dll"), "fixture mutated")
        return app


def isolate(tmp):
    tmp.mkdir(parents=True, exist_ok=True)
    os.environ.update(TEMP=str(tmp), TMP=str(tmp), DOTNET_CLI_HOME=str(tmp), DOTNET_NOLOGO="1",
                      DOTNET_CLI_TELEMETRY_OPTOUT="1", DOTNET_CLI_UI_LANGUAGE="en",
                      DOTNET_SKIP_FIRST_TIME_EXPERIENCE="1", DOTNET_CLI_WORKLOAD_UPDATE_NOTIFY_DISABLE="1")
