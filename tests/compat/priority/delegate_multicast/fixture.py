"""Build, identify and validate the managed inputs used by the multicast tests."""

from hashlib import sha256
import json
import os
from pathlib import Path
import shutil
import subprocess

HERE = Path(__file__).resolve().parent
SDK = "10.0.403"
RUNTIME = "10.0.14"
IMAGES = ("Client", "East", "West")
DATA = ("cases.tsv", "definitions.tsv", "calls.tsv", "signatures.tsv")
ARTIFACTS = (*DATA, *(name + ".dll" for name in IMAGES))
METHODS = ("Baseline", "Identity", "Immediate", "Alternate", "Local", "Instance",
           "NullAndDuplicate", "Sequence", "Nested", "Interrupt", "StopNested",
           "Notify", "ObjectLast", "ClosedFirst", "Reentrant", "Publish", "Restore",
           "MissingAndNull", "Mismatch", "StopAction", "Captured", "Recovery")
INPUTS = (0, 1, -1, -2147483648, 2147483647)


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def rows(path):
    return [line.split("\t") for line in path.read_text(encoding="utf-8-sig").splitlines()]


def digest(path):
    return sha256(path.read_bytes()).hexdigest()


def run(work, name, *args, status=0):
    env = {k: v for k, v in os.environ.items() if k.upper() not in ("LIB", "PLATFORM")}
    env["DOTNET_CLI_TELEMETRY_OPTOUT"] = "1"
    result = subprocess.run(args, cwd=work, capture_output=True, env=env, timeout=360,
                            encoding="utf-8", errors="replace")
    text = result.stdout + result.stderr
    (work / f"{name}.log").write_text(text, encoding="utf8")
    if result.returncode != status:
        raise RuntimeError(f"{args} exit {result.returncode}, expected {status}\n{text}")
    return text


def compile_reference(work):
    sdk = run(work, "sdk", "dotnet", "--version").strip()
    require(sdk == SDK, f"Check fixture IL against SDK {SDK} before changing SDK, got {sdk}")
    run(work, "build", "dotnet", "build", HERE / "Oracle.csproj", "--nologo", "-m:1",
        "-c", "Release", "-p:NuGetAudit=false", "--artifacts-path", work / "build")
    output = work / "build" / "bin" / "Oracle" / "release"
    for image in IMAGES:
        shutil.copyfile(output / (image + ".dll"), work / (image + ".dll"))
    hashes = {}
    for step in (0, 1):
        version = run(work, f"reference-{step}", "dotnet", "--fx-version", RUNTIME, output / "Oracle.dll")
        require(version.strip() == RUNTIME, f"Unexpected reference runtime {version}")
        for name in DATA:
            actual = digest(work / name)
            require(hashes.setdefault(name, actual) == actual, f"Unstable reference {name}")


def prepare(work, cache):
    # An explicitly selected cache is local to the caller. Never accept a
    # changed DLL or stale input list, even when an earlier run was interrupted.
    sources = {path.name: digest(path) for path in sorted(HERE.iterdir())
               if path.suffix in (".cs", ".csproj", ".props")}
    inputs = {"sdk": SDK, "runtime": RUNTIME, "sources": sources}
    key = sha256(json.dumps(inputs, sort_keys=True).encode()).hexdigest()
    folder = cache / key if cache else work
    index = folder / "inputs.json"
    if not index.exists():
        if cache:
            folder.mkdir(parents=True)
        compile_reference(folder)
        records = {"inputs": inputs, "outputs": {name: digest(folder / name) for name in ARTIFACTS}}
        index.write_text(json.dumps(records, indent=2, sort_keys=True) + "\n", encoding="utf8")
    records = json.loads(index.read_text(encoding="utf8"))
    require(records["inputs"] == inputs, "Unexpected reference input set")
    if cache:
        for name in (*ARTIFACTS, "inputs.json"):
            shutil.copyfile(folder / name, work / name)
    require(records["outputs"] == {name: digest(work / name) for name in ARTIFACTS},
            "Cached assembly or reference output changed")


class Fixture:
    def __init__(self, work):
        self.work = work
        self.cases = {}
        for client, name, *values in rows(work / "cases.tsv"):
            require(client == "Client" and name not in self.cases and len(values) == len(INPUTS),
                    f"Invalid test entry {client}.{name}")
            self.cases[name] = "\t".join([client, name, *values])
        require(tuple(self.cases) == METHODS, f"Unexpected reference entries {tuple(self.cases)}")
        self.images = {digest(work / (name + ".dll")): name for name in IMAGES}
        require(len(self.images) == len(IMAGES), "Duplicate image bytes")
        self.names = {}
        self.tokens = {}
        self.code = {}
        self.locals = {}
        for image, token, name, code, local in rows(work / "definitions.tsv"):
            require(image in IMAGES and (image, token) not in self.names and (image, name) not in self.tokens,
                    f"Duplicate method {image} {token} {name}")
            self.names[image, token] = name
            self.tokens[image, name] = token
            self.code[image, token] = bytes.fromhex(code)
            self.locals[image, token] = local.split(",")
        self.signatures = {(image, token): bytes.fromhex(blob)
                           for image, token, blob in rows(work / "signatures.tsv")}
        require(self.signatures.keys() == self.names.keys(), "Incomplete method signatures")
        for name in ("Emitter::Step", "Emitter::Compute", "Mixer::Join", "Mixer::Nested", "Mixer::Clean"):
            name = "Shared." + name
            require(self.tokens["East", name] == self.tokens["West", name], f"Need equal MethodDef RIDs {name}")
        self.calls = {}
        for image, caller, label, operand, op, library, token, name in rows(work / "calls.tsv"):
            site = image, caller, label, operand
            require(site not in self.calls, f"Repeated IL site {site}")
            offset = int(label[3:], 16)
            size = 2 if op in ("ldftn", "ldvirtftn") else 1
            code = self.code[image, caller]
            require(code[offset + size:offset + size + 4] == int(operand, 16).to_bytes(4, "little"),
                    f"Wrong original operand {site}")
            self.calls[site] = op, library, token, name

    def method(self, image, name):
        return self.tokens[image, name]

    def call(self, image, caller, destination, target):
        token = self.method(image, caller)
        sites = [(int(il[3:], 16), int(operand, 16)) for (source, method, il, operand), data in self.calls.items()
                 if (source, method) == (image, token) and (data[1], data[3]) == (destination, target)]
        require(len(sites) == 1, f"Expected one {caller} -> {target}, found {sites}")
        return sites[0]

    def change(self, image, section, offset, previous, replacement):
        raw = (self.work / (image + ".dll")).read_bytes()
        require(raw.count(section) == 1, f"Ambiguous section in {image}")
        require(previous != replacement and len(previous) == len(replacement)
                and section[offset:offset + len(previous)] == previous, f"Unexpected byte pattern in {image}")
        start = raw.index(section) + offset
        return raw[:start] + replacement + raw[start + len(previous):]
