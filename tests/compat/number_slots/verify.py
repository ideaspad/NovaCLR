"""TASK-029, Windows x64. Run verify.py --hosts DIR --out NEW_DIR.

Inspect real .NET 10.0.14 MethodImpl rows and compare four constrained callers
against NovaCLR plain/audit. Only the wrappers run on NovaCLR. The LINQ sites
are metadata observations. The ordered dispatch check pins the current native
route and should be reviewed explicitly when migrating to managed execution.
"""
import argparse
from hashlib import sha256
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys


IMAGES = {
    "System.Runtime.dll": "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445",
    "System.Private.CoreLib.dll": "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28",
    "System.Linq.dll": "1c6886fb239a6af59da0dc1561d9f010e2e983a1e826d6e8f8a61f7ea42a3af1",
}
# Slot, abstract, MethodImpl, MemberRef, method body, closed signature, IL and native ID.
SLOTS = {
    "get_Zero": ("0600327A", True, "19000453", "0A0005C1", "060016AE", "000008", "162A", "0000002A"),
    "op_Addition": ("060031F7", True, "19000423", "0A000591", "0600167E", "0002080808", "0203582A", "00000000"),
    "op_CheckedAddition": ("060031F8", False, "19000424", "0A000592", "0600167F", "0002080808", "0203D62A", "00000001"),
}
HELPERS = {"Identity": "get_Zero", "Plus": "op_Addition", "CheckedPlus": "op_CheckedAddition"}
ENTRIES = {"Zero": "Identity", "Wrap": "Plus", "Positive": "CheckedPlus", "Negative": "CheckedPlus"}
SUM = {"06000112": ("IL_0021", "IL_004A"), "06000113": ("IL_00AF", "IL_00DC"),
       "0600011A": ("IL_0010", "IL_0048")}


def require(test, message):
    if not test:
        raise ValueError(message)


def digest(file):
    return sha256(file.read_bytes()).hexdigest()


def validate(records):
    helpers, wrappers, sites = {}, {}, set()
    require(len(records) == 13, "wrong number of call sites")
    for row in records:
        if "entry" in row:
            wrappers[row["entry"]] = row
            continue
        name = row["name"]
        fields = ("slot", "abstract_slot", "method_impl", "declaration", "target", "signature", "il")
        require(tuple(row[k] for k in fields) == SLOTS[name][:-1], f"unexpected mapping for {name}")
        require(row["module"] == "System.Private.CoreLib.dll" and row["receiver"] == "System.Int32",
                "wrong module or receiver")
        if row["source"] == "System.Linq.dll":
            require(row["caller"] == "Sum", "wrong LINQ caller")
            sites.add((row["method"], row["offset"], name, row["operand"]))
        else:
            require(row["source"] == "NumberSlots.dll" and HELPERS[row["caller"]] == name, "wrong helper")
            helpers[row["caller"]] = row
    expected = {(method, offsets[i], name, token) for method, offsets in SUM.items()
                for i, (name, token) in enumerate([("get_Zero", "0A0000F5"), ("op_CheckedAddition", "0A00005F")])}
    require(sites == expected and helpers.keys() == HELPERS.keys() and wrappers.keys() == ENTRIES.keys(),
            "unexpected Sum, helper or wrapper sites")
    trace = []
    for entry, helper in ENTRIES.items():
        parent, child = wrappers[entry], helpers[helper]
        require(parent["helper"] == helper and parent["target"] == child["method"], "wrong MethodSpec")
        root, caller = "Numbers::" + entry, "Numbers::" + helper
        # Native dispatch reports the constrained. prefix, six bytes before call.
        offset = f'IL_{int(child["offset"][3:], 16) - 6:04X}'
        trace.extend([
            (root, parent["offset"], "28", parent["operand"], root, parent["method"]),
            (caller, child["offset"], "28", child["operand"], root, child["method"]),
            (caller, offset, "10119", SLOTS[child["name"]][-1], root, child["method"]),
        ] * 5)
    return ["\t".join(row) for row in trace]


def replay(hosts, out):
    out.mkdir()
    env = dict(os.environ, TMP=str(out), TEMP=str(out), DOTNET_CLI_HOME=str(out),
               DOTNET_CLI_TELEMETRY_OPTOUT="1", DOTNET_NOLOGO="1")
    source = Path(__file__).resolve().parent
    files = [source / name for name in ("NumberSlots.csproj", "Reference.cs", "verify.py")]
    for path in files[:2]:
        shutil.copyfile(path, out / path.name)

    def run(label, command):
        result = subprocess.run(command, cwd=out, env=env, capture_output=True, timeout=180)
        (out / (label + ".log")).write_bytes(result.stdout)
        (out / (label + ".err")).write_bytes(result.stderr)
        require(result.returncode == 0, f"{label} failed, see logs in {out}")
        return result

    run("build", ["dotnet", "build", "NumberSlots.csproj", "-c", "Release", "-m:1",
                  "-p:UseSharedCompilation=false", "-p:NuGetAudit=false"])
    dll = out / "bin/Release/net10.0/NumberSlots.dll"
    oracle = run("reference", ["dotnet", "exec", "--fx-version", "10.0.14", dll])
    core, linq, *lines = oracle.stderr.decode().splitlines()
    runtime = Path(core).parent
    require(Path(core) == runtime / "System.Private.CoreLib.dll" and Path(linq) == runtime / "System.Linq.dll",
            "unexpected reference runtime paths")
    for name, expected in IMAGES.items():
        require(digest(runtime / name) == expected, f"unexpected implementation {name}")
    records = [json.loads(line) for line in lines]
    trace = validate(records)
    (out / "mapping.json").write_text(json.dumps(records, indent=2) + "\n", encoding="utf-8")
    cases = out / "cases.tsv"
    cases.write_bytes(oracle.stdout)
    plain, audit = hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe"
    require(digest(plain) != digest(audit), "duplicate hosts")
    inputs = {file.name: digest(file) for file in [*files, dll, cases, plain, audit]}
    inputs.update(IMAGES)
    expected = [f"PASS Numbers::{entry} 5" for entry in ENTRIES]
    expected.append("NovaCLR priority methods=4 rows=20 exceptions=0")
    loads = ["--load", runtime / "System.Runtime.dll", "--load", Path(core)]
    for label, args in [("caller_only", []), ("loaded", loads)]:
        dispatch = out / (label + ".dispatch.tsv")
        managed = out / (label + ".managed.tsv")
        for host, extra in [(plain, []), (audit, [dispatch, managed])]:
            tag = label + "." + host.stem
            result = run(tag, [host, *args, dll, cases, *extra])
            require(not result.stderr and result.stdout.decode().splitlines() == expected, tag + " mismatch")
        require(dispatch.read_text(encoding="utf-8").splitlines() == trace, label + " dispatch changed")
        require(managed.read_bytes() == b"", "managed execution changed, review migration")
    (out / "sha256.json").write_text(json.dumps(inputs, indent=2) + "\n", encoding="utf-8")
    print("3 concrete .NET slots, 6 static Sum sites, 20 cases x 2 load modes x 2 hosts")
    print("Ordered NovaCLR native dispatches 40, managed events 0")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    try:
        replay(args.hosts.resolve(), args.out.resolve())
    except (KeyError, OSError, ValueError, subprocess.SubprocessError) as exc:
        sys.exit(f"number slots failed: {exc}")
