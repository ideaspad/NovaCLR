"""Build once and keep the reference methods, fields, call sites and cases with the exact PE."""
from dataclasses import dataclass
from hashlib import sha256
import json
import os
from pathlib import Path
import shutil
import subprocess

HERE = Path(__file__).resolve().parent
DLL = "AsyncCallbacks.dll"
SDK = "10.0.403"
FX = "10.0.14"
INPUTS = (0, 1, -1, -2147483648, 2147483647)
POSITIVE = ("Control", "Suspended", "SuspendedValue", "Synchronous", "Inside", "InsideValue",
            "Outside", "OutsideValue", "VoidListener", "Canceled", "InputFault", "NullListener",
            "PrivateSpill", "Interleave", "Ambient", "Nested", "Closure", "TwoDelegates",
            "DifferentResult", "Recovery")
PENDING = ("AbandonTask", "AbandonValue")
FILES = (DLL, "cases.tsv", "pending.tsv", "fields.tsv", "methods.tsv", "sites.tsv")


def require(ok, message):
    if not ok:
        raise ValueError(message)


def digest(path):
    return sha256(path.read_bytes()).hexdigest()


def rows(path):
    return [line.split("\t") for line in path.read_text(encoding="utf-8-sig").splitlines()]


def run(work, label, *cmd, expected=0, tier=None):
    ignored = ("PLATFORM", "LIB", "DOTNET_TIEREDCOMPILATION", "COMPLUS_TIEREDCOMPILATION")
    env = {k: v for k, v in os.environ.items() if k.upper() not in ignored}
    if tier is not None:
        env["DOTNET_TieredCompilation"] = str(tier)
    env["DOTNET_CLI_TELEMETRY_OPTOUT"] = "1"
    proc = subprocess.run(cmd, cwd=work, capture_output=True, text=True, encoding="utf8",
                          errors="replace", timeout=360, env=env)
    out, err = proc.stdout, proc.stderr
    (work / (label + ".out")).write_text(out, encoding="utf8")
    (work / (label + ".err")).write_text(err, encoding="utf8")
    if proc.returncode != expected:
        raise RuntimeError(f"Unexpected status {proc.returncode} for {cmd}\n{out}\n{err}")
    return out.splitlines(), err.splitlines()


def manifest(work):
    return {"sdk": SDK, "runtime": FX, "files": {name: digest(work / name) for name in FILES},
            "sources": {p.name: digest(p) for p in HERE.iterdir() if p.suffix in (".csproj", ".cs")}}


def prepare(work, cached=None):
    if cached:
        for file in (*FILES, "inputs.json"):
            shutil.copyfile(cached / file, work / file)
        require(json.loads((work / "inputs.json").read_text(encoding="utf8")) == manifest(work),
                "Managed sources, image or reference evidence changed")
    else:
        require(run(work, "sdk", "dotnet", "--version") == ([SDK], []), f"Expected SDK {SDK}")
        run(work, "build", "dotnet", "build", HERE / "AsyncCallbacks.csproj", "-c", "Release",
            "--nologo", "-m:1", "-p:NuGetAudit=false", "--artifacts-path", work / "build")
        assembly = work / "build/bin/AsyncCallbacks/release" / DLL
        shutil.copyfile(assembly, work / DLL)
        hashes = {}
        for tier in (0, 1):
            result = run(work, f"reference-{tier}", "dotnet", "--fx-version", FX, assembly, tier=tier)
            require(result == ([FX], []), f"Unexpected runtime {result}")
            for name in FILES:
                actual = digest(work / name)
                require(hashes.setdefault(name, actual) == actual, f"Unstable reference {name}")
        (work / "inputs.json").write_text(json.dumps(manifest(work), sort_keys=True, indent=2) + "\n",
                                          encoding="utf8")
    return Fixture(work)


@dataclass(frozen=True)
class Site:
    token: str
    label: str
    opcode: int
    operand: str
    target: str

    @property
    def offset(self):
        return int(self.label[3:], 16)


class Fixture:
    def __init__(self, work):
        self.work = work
        self.image = (work / DLL).read_bytes()
        self.cases = {}
        for name, entries in (("cases.tsv", POSITIVE), ("pending.tsv", PENDING)):
            observations = rows(work / name)
            require(tuple(row[1] for row in observations) == entries, f"Unexpected entry order {name}")
            for owner, method, *values in observations:
                require(owner == "Listeners" and len(values) == len(INPUTS) and
                        all(-2147483648 <= int(x) < 2147483648 for x in values), f"Bad values {method}")
                self.cases[method] = "\t".join([owner, method, *values])
        self.names, self.tokens, self.bodies, self.signatures = {}, {}, {}, {}
        for token, name, signature, body in rows(work / "methods.tsv"):
            require(token not in self.names and name not in self.tokens, f"Duplicate method {name}")
            self.names[token] = name
            self.tokens[name] = token
            self.bodies[token] = bytes.fromhex(body)
            self.signatures[token] = bytes.fromhex(signature)
        self.fields = {}
        for token, owner, name, visibility, signature in rows(work / "fields.tsv"):
            require(token not in self.fields, f"Duplicate field {token}")
            self.fields[token] = owner, name, int(visibility, 16), bytes.fromhex(signature)
        self.sites = {}
        for method, label, opcode, operand, name in rows(work / "sites.tsv"):
            site = Site(method, label, int(opcode, 16), operand, name)
            raw = site.opcode.to_bytes(1 if site.opcode < 256 else 2, "big")
            raw += int(operand, 16).to_bytes(4, "little")
            require(self.bodies[method][site.offset:site.offset + len(raw)] == raw,
                    f"Operand absent from original method {site}")
            require((method, label) not in self.sites, f"Repeated IL offset {site}")
            self.sites[method, label] = site
        # Derive each MoveNext from the actual owner of the builder field.
        self.moves = {}
        for site in self.sites.values():
            if site.opcode != 0x7d or not site.target.endswith("::<>t__builder"):
                continue
            name = self.names[site.token]
            owner = self.fields[site.operand][0]
            require(name.startswith("Listeners::") and name not in self.moves, f"Invalid kickoff {name}")
            self.moves[name] = self.tokens[owner + "::MoveNext"]

    def method(self, name):
        return self.tokens["Listeners::" + name]

    def move(self, name):
        return self.moves["Listeners::" + name]

    def one(self, method, opcode, suffix):
        sites = [site for site in self.sites.values()
                 if site.token == method and site.opcode == opcode and site.target.endswith(suffix)]
        require(len(sites) == 1, f"Expected one {self.names[method]} {opcode} {suffix}, got {sites}")
        return sites[0]

    def change(self, section, offset, old, new):
        require(len(old) == len(new) and old != new and section[offset:offset + len(old)] == old and
                self.image.count(section) == 1, f"Ambiguous change at byte {offset} in {section.hex()}")
        pos = self.image.index(section) + offset
        return self.image[:pos] + new + self.image[pos + len(new):]
