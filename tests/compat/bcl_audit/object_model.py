"""Compare ObjectModel operations with the matching .NET runtime and audit the actual CoreLib path."""
import hashlib
from pathlib import Path
import subprocess
import sys

CORE = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28"
ASSEMBLIES = {
    "System.Private.CoreLib.dll": CORE,
    "System.Runtime.dll": "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445",
    "System.Collections.dll": "78d429a901a73a09cda6037befaa56b79bfa557000b2a69ba1c1210253c0b21d",
    "System.ObjectModel.dll": "16f21d6da2db3ce7a1c0b904bc2f3658685156a2155e5aaba8a3d45f4bc06c74",
}


def require(ok, reason):
    if not ok:
        raise RuntimeError(reason)


def main(hosts, runtime, out):
    out.mkdir(parents=True, exist_ok=False)
    dependencies = [runtime / name for name in ASSEMBLIES]
    for path in dependencies:
        require(hashlib.sha256(path.read_bytes()).hexdigest() == ASSEMBLIES[path.name], str(path))
    src = Path(__file__).with_name("ObjectModelCases.cs")
    (out / src.name).write_bytes(src.read_bytes())
    proj = out / "ObjectModelCases.csproj"
    proj.write_text("""<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <OutputType>Exe</OutputType>
    <TargetFramework>net10.0</TargetFramework>
    <LangVersion>14</LangVersion>
    <NuGetAudit>false</NuGetAudit>
  </PropertyGroup>
</Project>""", encoding="utf-8")
    subprocess.run(["dotnet", "build", proj, "-c", "Release"], cwd=out, check=True, timeout=240)
    dll = out / "bin/Release/net10.0/ObjectModelCases.dll"
    oracle = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", dll], cwd=out,
                            capture_output=True, text=True, check=True, timeout=45)
    require(Path(oracle.stderr.strip()).resolve() == dependencies[0].resolve(), "wrong reference CoreLib")
    (out / "oracle.tsv").write_text(oracle.stdout, encoding="ascii")
    rows = {row.split("\t")[1]: row for row in oracle.stdout.splitlines()}
    for name, row in rows.items():
        require(len(row.split("\t")) == 7, f"missing oracle values for {name}")

    def run(tag, names, modules, expect_ok=True):
        cases = out / (tag + ".tsv")
        cases.write_text("".join(rows[name] + "\n" for name in names), encoding="ascii")
        loads = [item for module in modules for item in ("--load", module)]
        disp = out / (tag + ".dispatch.tsv")
        managed = out / (tag + ".managed.tsv")
        results = []
        for host, trace in (("priority_plain", []), ("bcl_audit_host", [disp, managed])):
            proc = subprocess.run([hosts / (host + ".exe"), *loads, dll, cases, *trace],
                                  cwd=out, capture_output=True, text=True, timeout=120)
            (out / (tag + "." + host + ".log")).write_text(proc.stdout + proc.stderr, encoding="utf-8")
            results.append((proc.returncode, proc.stdout, proc.stderr))
        require(results[0] == results[1], f"{tag}: dual-host mismatch")
        code, stdout, stderr = results[0]
        result = stdout + stderr
        if expect_ok:
            require(code == 0, result)
            for name in names:
                require(f"PASS Entry::{name} 5" in result, result)
        return managed, code, result

    # The remaining collection and mixed dictionary probes retain independent
    # reference outputs. Keep the focused gate separate from the wider suite.
    names = ["ReadOnlyDictionaryIntInt", "LiveDictionaryView", "Control"]
    if "--full" in sys.argv:
        names = list(rows)
    forward, _, _ = run("forward", names, dependencies)
    reverse, _, _ = run("reverse", names, dependencies[::-1])
    require(forward.read_bytes() == reverse.read_bytes(), "assembly order changed managed calls")
    from priority_queue_linked import PeMethods
    from dictionary_mutation_linked import check_managed_balance
    core, app = PeMethods(dependencies[0]), PeMethods(dll)
    counts = check_managed_balance(forward)
    prefix = "System.Collections.ObjectModel.ReadOnlyDictionary`2::"
    target = "System.Collections.Generic.Dictionary`2::"
    tokens = {}
    events = [line.split("\t") for line in forward.read_text(encoding="utf-8").splitlines()]
    for i, ev in enumerate(events):
        if ev[8] != "enter" or not ev[7].startswith(prefix):
            continue
        op = ev[7][len(prefix):]
        if op not in ("get_Item", "ContainsKey", "TryGetValue"):
            continue
        require(ev[1] == app.digest and ev[5] == CORE, f"bad wrapper assembly: {ev}")
        app.check_site(ev[2], ev[3], ev[4], ev[8])
        require(core.methods[ev[6]][0] == op, f"incorrect wrapper method: {ev}")
        require(tokens.setdefault(op, ev[6]) == ev[6], f"ambiguous wrapper token: {ev}")
        child = events[i + 1]
        require(child[1] == child[5] == CORE and child[2] == ev[6] and child[7] == target + op and
                child[8] == "enter" and core.methods[child[6]][0] == op, f"wrong virtual call: {child}")
        core.check_site(child[2], child[3], child[4], child[8])
    require(set(tokens) == {"ContainsKey", "TryGetValue", "get_Item"}, f"missing CoreLib paths: {tokens}")
    require(counts[(prefix + "get_Item", "unwind")] >= 5, "missing key exceptions")
    for op, token in tokens.items():
        _, offset, length = core.methods[token]
        data = bytearray(core.data)
        require(length > 2 and data[offset + 1] == 0x7B, f"unexpected field load: {op}")
        data[offset + 1] = 0x00
        bad = out / (op + ".dll")
        bad.write_bytes(data)
        log, code, text = run("bad_" + op, ["LiveDictionaryView", "Control"], [bad, *dependencies[1:]], False)
        errors = [line for line in text.splitlines() if line.startswith("Entry::LiveDictionaryView ")]
        require(code != 0 and len(errors) == 5 and all("status=5" in line for line in errors), text)
        require("PASS Entry::Control 5" in text, text)
        require(not log.read_bytes(), "malformed CoreLib executed managed events")
    print(f"ObjectModel dual-host {len(names)} methods, {len(names)*5} rows, two load orders, 3 IL refusals")


if __name__ == "__main__":
    main(*map(lambda arg: Path(arg).resolve(), sys.argv[1:4]))
