"""Reference input, exact original IL and ordering for suspended cleanup."""
import json
from pathlib import Path
import shutil
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from async_deferred.fixture import FRAMEWORK, SDK, INPUTS, digest, rows, require, run

DLL = "AsyncResume.dll"
FILES = (DLL, "cases.tsv", "methods.tsv", "fields.tsv", "sites.tsv")
CONTROL = ("Reject", "Escape", "Cancel", "Publish")
ACTIVE = (("Escape", "Finish"), ("Reject", "Finish"), ("Cancel", "Finish"),
          ("Escape", "CleanupFault"), ("Reject", "CleanupFault"), ("Reject", "CleanupCancel"),
          ("Cancel", "ThrowInFinally"),
          ("Publish", "ThrowInFinally"), ("Publish", "Finish"))
ROUTES = tuple(("Control", start, "Finish") for start in CONTROL) + tuple(("Start", *pair) for pair in ACTIVE)


def manifest(folder):
    return {"sdk": SDK, "runtime": FRAMEWORK, "files": {n: digest(folder / n) for n in FILES},
            "sources": {p.name: digest(p) for p in HERE.iterdir() if p.suffix in (".cs", ".csproj")}}


def prepare(folder, cache=None):
    if cache:
        for name in (*FILES, "inputs.json"):
            shutil.copyfile(cache / name, folder / name)
        old = json.loads((folder / "inputs.json").read_text(encoding="utf8"))
        require(old == manifest(folder), "Cached fixture, image or reference drift")
    else:
        require(run(folder, "sdk", ["dotnet", "--version"]) == ([SDK], []), f"Expected SDK {SDK}")
        run(folder, "build", ["dotnet", "build", HERE / "AsyncResume.csproj", "--nologo", "-m:1",
                             "-c", "Release", "-p:NuGetAudit=false", "--artifacts-path", folder / "artifacts"])
        image = folder / "artifacts/bin/AsyncResume/release" / DLL
        shutil.copyfile(image, folder / DLL)
        before = None
        for mode in (0, 1):
            out, err = run(folder, "ref" + str(mode), ["dotnet", "--fx-version", FRAMEWORK, image], tier=mode)
            require(out and out[0] == FRAMEWORK and not err, f"Unexpected reference output {err}")
            (folder / "cases.tsv").write_text("\n".join(out[1:]) + "\n", encoding="ascii")
            evidence = manifest(folder)
            require(before is None or before == evidence, "Unstable reference inputs")
            before = evidence
        (folder / "inputs.json").write_text(json.dumps(before, sort_keys=True, indent=2) + "\n", encoding="utf8")
    return Fixture(folder)


class Fixture:
    def __init__(self, folder):
        self.image = (folder / DLL).read_bytes()
        self.cases = rows(folder / "cases.tsv")
        order = [m for entry, a, b in ROUTES for m in (entry, "Poll", a, "Poll", b, "Poll", "Inspect", "Clear")]
        require([r[1] for r in self.cases] == order + ["State"], "Wrong order or missing cycle")
        for item in self.cases:
            require(len(item) == 2 + len(INPUTS) and item[0] == "Resume" and
                    all(-2**31 <= int(x) < 2**31 for x in item[2:]), f"Invalid reference {item}")
        self.names, self.tokens, self.code, self.sites = {}, {}, {}, {}
        for token, name, sig, body in rows(folder / "methods.tsv"):
            require(token not in self.names and name not in self.tokens and sig, f"Duplicate method {name}")
            self.names[token] = name
            self.tokens[name] = token
            self.code[token] = bytes.fromhex(body)
        for token, label, op, operand, target in rows(folder / "sites.tsv"):
            offset = int(label[3:], 16)
            code = int(op, 16)
            raw = code.to_bytes(1 if code < 256 else 2, "big") + int(operand, 16).to_bytes(4, "little")
            require((token, label) not in self.sites and self.code[token][offset:].startswith(raw),
                    f"Invalid original IL {token} {label}")
            self.sites[token, label] = (code, operand, target)
        self.moves = {token: name.split("<", 1)[1].split(">", 1)[0] for token, name in self.names.items()
                      if name.startswith("Resume+<") and name.endswith("::MoveNext")}
        require(sorted(self.moves.values()) == ["AwaitFinally", "Observe", "SynchronousFinally"], "Missing MoveNext")
        self.fields = rows(folder / "fields.tsv")
        self.spills = [row for row in self.fields if row[1].startswith("Resume+<AwaitFinally>")
                       and row[3:] == ["0001", "061C"]]
        require(len(self.spills) == 1, "Missing private System.Object spill")
