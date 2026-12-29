"""Independent Release build, .NET input evidence and original IL map."""
from hashlib import sha256
import json
import os
from pathlib import Path
import shutil
import subprocess

HERE = Path(__file__).resolve().parent
SDK = "10.0.403"
FRAMEWORK = "10.0.14"
DLL = "AsyncDeferred.dll"
FILES = (DLL, "cases.tsv", "fields.tsv", "methods.tsv", "sites.tsv")
INPUTS = (0, 1, -1, -2147483648, 2147483647)
ROUTES = ("Publish", "Cancel", "Fail", "Zero")
CYCLE = ("Begin", "Collect", "Poll", "", "Collect", "Poll", "Retry", "ReadTask", "ReadValue", "Release")
SUFFIX = ("StartChain", "Advance", "InspectChain", "Release", "Begin", "Direct", "FinishOnly", "Poll",
          "FinishOther", "ReadTask", "Direct", "Release", "Control")


def require(ok, message):
    if not ok:
        raise ValueError(message)


def digest(path):
    return sha256(path.read_bytes()).hexdigest()


def rows(path):
    return [line.split("\t") for line in path.read_text(encoding="utf-8-sig").splitlines()]


def run(work, tag, command, status=0, tier=None):
    ignored = ("PLATFORM", "LIB", "DOTNET_TIEREDCOMPILATION", "COMPLUS_TIEREDCOMPILATION")
    env = {key: value for key, value in os.environ.items() if key.upper() not in ignored}
    env["DOTNET_CLI_TELEMETRY_OPTOUT"] = "1"
    if tier is not None:
        env["DOTNET_TieredCompilation"] = str(tier)
    proc = subprocess.run(command, cwd=work, env=env, capture_output=True, timeout=300 if tier is not None else 180)
    for extension, data in ((".out", proc.stdout), (".err", proc.stderr)):
        (work / (tag + extension)).write_bytes(data)
    require(proc.returncode == status, f"{tag} exited {proc.returncode}. See {work}")
    return proc.stdout.decode().splitlines(), proc.stderr.decode().splitlines()


def manifest(work):
    return {"sdk": SDK, "framework": FRAMEWORK, "files": {name: digest(work / name) for name in FILES},
            "sources": {p.name: digest(p) for p in HERE.iterdir() if p.suffix in (".csproj", ".cs")}}


def prepare(work, cached=None):
    if cached:
        for name in (*FILES, "inputs.json"):
            shutil.copyfile(cached / name, work / name)
        saved = json.loads((work / "inputs.json").read_text(encoding="utf8"))
        require(saved == manifest(work), "Managed input, image or reference drift")
    else:
        require(run(work, "sdk", ["dotnet", "--version"]) == ([SDK], []), f"Expected SDK {SDK}")
        run(work, "build", ["dotnet", "build", HERE / "AsyncDeferred.csproj", "--nologo",
                            "-c", "Release", "-m:1", "-p:NuGetAudit=false", "--artifacts-path", work / "artifacts"])
        image = work / "artifacts/bin/AsyncDeferred/release" / DLL
        shutil.copyfile(image, work / DLL)
        hashes = {}
        for tier in (0, 1):
            out, err = run(work, f"ref{tier}", ["dotnet", "--fx-version", FRAMEWORK, image], tier=tier)
            require(out[0] == FRAMEWORK and not err, f"Unexpected reference version or output {err}")
            (work / "cases.tsv").write_text("\n".join(out[1:]) + "\n", encoding="ascii")
            for name in FILES:
                actual = digest(work / name)
                require(hashes.setdefault(name, actual) == actual, f"Unstable reference {name}")
        (work / "inputs.json").write_text(json.dumps(manifest(work), sort_keys=True, indent=2) + "\n",
                                          encoding="utf8")
    return Fixture(work)


class Fixture:
    def __init__(self, work):
        self.image = (work / DLL).read_bytes()
        self.cases = rows(work / "cases.tsv")
        order = tuple(method or route for route in ROUTES for method in CYCLE) + SUFFIX
        require(tuple(line[1] for line in self.cases) == order, "Incorrect order or missing reference cases")
        for line in self.cases:
            require(len(line) == 7 and line[0] == "Deferred" and all(-2**31 <= int(x) < 2**31 for x in line[2:]),
                    f"Bad reference row {line}")
        self.names, self.code, self.tokens = {}, {}, {}
        for token, name, _, body in rows(work / "methods.tsv"):
            require(token not in self.names, f"Duplicate MethodDef {token}")
            self.names[token] = name
            self.code[token] = bytes.fromhex(body)
            self.tokens[name] = token
        self.fields = {(owner, name): (token, bytes.fromhex(blob))
                       for token, owner, name, _, blob in rows(work / "fields.tsv")}
        self.sites = {}
        for method, label, op, operand, target in rows(work / "sites.tsv"):
            offset = int(label[3:], 16)
            code = int(op, 16)
            raw = code.to_bytes(1 if code < 256 else 2, "big") + int(operand, 16).to_bytes(4, "little")
            require((method, label) not in self.sites and self.code[method][offset:].startswith(raw),
                    f"Unverified original site {method} {label}")
            self.sites[method, label] = code, operand, target
        self.moves = {token: name.split("<", 1)[1].split(">", 1)[0] for token, name in self.names.items()
                      if name.startswith("Deferred+<") and name.endswith("::MoveNext")}
        require(sorted(self.moves.values()) == ["Chain", "Compute", "Read", "Twice"], f"Machines {self.moves}")
