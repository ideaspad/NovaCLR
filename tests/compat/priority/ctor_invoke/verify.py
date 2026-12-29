"""Constructor reflection differential. Build the .NET oracle and replay identical input on NovaCLR."""
import argparse
from collections import Counter
from hashlib import sha256
import json
from pathlib import Path
import shutil
import subprocess
import tempfile


FX = "10.0.14"
SDK = "10.0.403"
CORE_SHA = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28"
HERE = Path(__file__).resolve().parent


def check(ok, message):
    if not ok:
        raise RuntimeError(message)


def run(work, label, *cmd):
    result = subprocess.run([str(c) for c in cmd], cwd=work, capture_output=True, timeout=300)
    (work / (label + ".out")).write_bytes(result.stdout)
    (work / (label + ".err")).write_bytes(result.stderr)
    return result


def build(work):
    dotnet = Path(shutil.which("dotnet")).resolve()
    root = dotnet.parent
    sdk = root / "sdk" / SDK
    ref = root / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    runtime = root / "shared/Microsoft.NETCore.App" / FX
    core = runtime / "System.Private.CoreLib.dll"
    check(sha256(core.read_bytes()).hexdigest() == CORE_SHA, "unexpected CoreLib patch or architecture")
    csc = [dotnet, sdk / "Roslyn/bincore/csc.dll", "-nologo", "-nostdlib+", "-noconfig",
           "-optimize+", "-langversion:14", "-deterministic+", "-debug-",
           *(f"-r:{dll}" for dll in sorted(ref.glob("*.dll")))]
    run(work, "dep", *csc, "-target:library", "-out:CtorDep.dll", HERE / "CtorDep.cs").check_returncode()
    run(work, "fixture", *csc, "-target:exe", "-out:CtorInvokeCases.dll",
        "-r:CtorDep.dll", HERE / "CtorInvokeCases.cs").check_returncode()
    config = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                                 "framework": {"name": "Microsoft.NETCore.App", "version": FX}}}
    (work / "CtorInvokeCases.runtimeconfig.json").write_text(json.dumps(config), encoding="ascii")
    oracle = run(work, "oracle", dotnet, "CtorInvokeCases.dll")
    oracle.check_returncode()
    rows = oracle.stdout.decode("ascii").splitlines()
    check(rows == (HERE / "expected.tsv").read_text(encoding="ascii").splitlines(), "oracle values changed")
    check(len(rows) == 15 and len(set(rows)) == 15, "incomplete fixture")
    (work / "cases.tsv").write_text("\n".join(rows) + "\n", encoding="ascii")
    return [core, runtime / "System.Runtime.dll", work / "CtorDep.dll"], rows


def audit(work):
    entries = Counter()
    calls = []
    for line in (work / "managed.tsv").read_text(encoding="ascii").splitlines():
        row = line.split("\t")
        check(len(row) == 9, "invalid managed event " + line)
        phase = row[-1]
        if phase == "enter":
            calls.append(row[:8])
            if row[5] == CORE_SHA:
                entries[row[7]] += 1
        elif phase in ("return", "unwind"):
            check(calls and calls.pop() == row[:8], "unbalanced managed event " + line)
        else:
            check(phase in ("suspend", "resume", "throw", "service"), "unknown event " + line)
    check(not calls, "unclosed managed calls")
    for owners, member in [(("System.Type", "System.RuntimeType"), "GetConstructor"),
                           (("System.Type", "System.RuntimeType"), "GetConstructors"),
                           (("System.Reflection.ConstructorInfo", "System.Reflection.RuntimeConstructorInfo"), "Invoke"),
                           (("System.Activator",), "CreateInstance")]:
        check(any(entries[o + "::" + member] for o in owners), "missing CoreLib IL " + member)


def validate(hosts, work):
    print("constructor evidence", work, flush=True)
    loads, rows = build(work)
    expected = ["PASS CtorInvokeCases::" + row.split("\t")[1] + " 5" for row in rows]
    expected.append("NovaCLR priority methods=15 rows=75 exceptions=0")
    failures = []
    for host, extra in (("priority_plain", []), ("compat_priority", ["trace.tsv"]),
                        ("bcl_audit_host", ["dispatch.tsv", "managed.tsv"])):
        order = loads[::-1] if host == "bcl_audit_host" else loads
        args = [part for lib in order for part in ("--load", lib)]
        result = run(work, host, hosts / (host + ".exe"), *args, "CtorInvokeCases.dll", "cases.tsv", *extra)
        if result.returncode or result.stdout.decode("ascii").splitlines() != expected:
            failures.append(host)
            print(host, result.returncode, result.stderr[:450].decode(errors="replace"), flush=True)
        elif host == "bcl_audit_host":
            audit(work)
    refusal = [next(row for row in rows if "\tGetConstructorRemote\t" in row),
               next(row for row in rows if "\tGetConstructorsLocalFlags\t" in row)]
    (work / "missing.tsv").write_text("\n".join(refusal) + "\n", encoding="ascii")
    missing = run(work, "missing", hosts / "priority_plain.exe", "--load", loads[0],
                  "--load", loads[1], "CtorInvokeCases.dll", "missing.tsv")
    rejected = [line for line in missing.stderr.splitlines() if
                line.startswith(b"CtorInvokeCases::GetConstructorRemote ") and
                line.endswith((b"status=4", b"status=5"))]
    check(missing.returncode != 0 and len(rejected) == 5 and
          b"PASS CtorInvokeCases::GetConstructorsLocalFlags 5" in missing.stdout.splitlines(),
          "missing dependency refusal and recovery did not match")
    check(not failures, "constructor host failures " + str(failures))
    print("PASS constructor reflection 15 methods, 75 rows per host, audit and refusal/recovery")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", required=True, type=Path)
    parser.add_argument("--work", required=True, type=Path)
    args = parser.parse_args()
    args.work.mkdir(exist_ok=True, parents=True)
    validate(args.hosts.resolve(strict=True), Path(tempfile.mkdtemp(prefix="ctor-", dir=args.work.resolve())))
