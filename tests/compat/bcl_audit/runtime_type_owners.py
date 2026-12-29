"""Recheck Priority type-handle and namespace queries on the original inputs.

Run with --hosts PRIORITY_BIN --runtime FX --dll Priority.dll --cases CASES.tsv
--out NEW_DIRECTORY. --before verifies the NY22 failure profile instead.
"""
import argparse
import hashlib
from pathlib import Path
import subprocess


SIX = ("Microsoft.VisualBasic.Core", "System.Runtime", "System.Private.CoreLib",
       "System.Memory", "System.Text.Encodings.Web", "System.Text.Json")
EXTRA = ("System.Threading.Thread", "System.Linq.Expressions",
         "System.Diagnostics.Tracing", "System.Runtime.InteropServices", "System.Reflection.Metadata")
METHODS = ("CallSitesCases::RuntimeType", "Type21Cases::NamedEnum",
           "Type21Cases::NestedEnum", "Type21Cases::StructOwners")
INPUTS = (0, 1, -1, -2147483648, 2147483647)


def require(condition, message):
    if not condition:
        raise ValueError(message)


def verify(hosts, runtime, dll, cases, out, before):
    out.mkdir(parents=True)
    chosen = {}
    for line in cases.read_text(encoding="utf-8").splitlines():
        values = line.split("\t")
        name = "::".join(values[:2])
        if name in METHODS:
            require(name not in chosen and len(values) == 7, f"bad oracle row {name}")
            chosen[name] = line
    require(set(chosen) == set(METHODS), "incomplete oracle")
    files = {name: runtime / (name + ".dll") for name in SIX + EXTRA}
    plain = hosts / "priority_plain.exe"
    audit = hosts / "bcl_audit_host.exe"
    inputs = [dll, cases, plain, audit, *files.values()]

    def hashes():
        return "".join(hashlib.sha256(f.read_bytes()).hexdigest() + "  " + str(f) + "\n" for f in inputs)

    prior = hashes()
    (out / "inputs.sha256").write_text(prior, encoding="utf-8")

    def run(tag, loads, methods=METHODS, rejected=None):
        selection = out / f"{tag}.tsv"
        selection.write_text("".join(chosen[k] + "\n" for k in methods), encoding="utf-8")
        command = [part for file in loads for part in ("--load", file)] + [dll, selection]
        managed = out / f"{tag}.managed.tsv"
        results = []
        for host in (plain, audit):
            trace = [out / f"{tag}.raw.tsv", managed] if host == audit else []
            p = subprocess.run([host, *command, *trace], cwd=out, capture_output=True, timeout=600)
            for field in ("stdout", "stderr"):
                (out / f"{tag}.{host.stem}.{field}").write_bytes(getattr(p, field))
            results.append((p.returncode, p.stdout, p.stderr))
        require(results[0] == results[1], f"{tag} dual-host mismatch")
        rc, stdout, stderr = results[0]
        rejected = rejected or {}
        expected = [f"PASS {m} 5" for m in methods if m not in rejected]
        expected.append(f"NovaCLR priority methods={len(methods)} rows={5*len(methods)} exceptions=0")
        require(rc == int(bool(rejected)) and stdout.decode().splitlines() == expected,
                f"{tag} rc={rc}, {stdout!r} {stderr[:1200]!r}")
        failures = []
        for line in stderr.decode().splitlines():
            if line.startswith("  invoke:"):
                continue
            name, raw, expected_value, actual_value, status = line.split()
            arg = int(raw.removeprefix("input="))
            oracle = int(chosen[name].split("\t")[2 + INPUTS.index(arg)])
            sentinel = 2147483647 if oracle == -2147483648 else -2147483648
            require(status in ("status=4", "status=5") and expected_value == f"expected={oracle}" and
                    actual_value == f"actual={sentinel}", f"{tag} unexpected failure {line}")
            failures.append((name, arg))
        require(failures == [(name, arg) for name in methods for arg in rejected.get(name, ())],
                f"{tag} incorrect refused rows {failures}")
        if not rejected and loads:
            rows = [row.split("\t") for row in managed.read_text(encoding="utf-8").splitlines()]
            for name in methods:
                if not name.startswith("Type21Cases::"):
                    continue
                for callee in ("System.RuntimeType::get_Namespace", "System.Reflection.MetadataImport::GetNamespace"):
                    events = [row[-1] for row in rows if row[0] == name and row[-2] == callee]
                    require(events.count("enter") == 5 and events.count("return") == 5,
                            f"{tag} {name} missing linked {callee} {events}")
        print(f"PASS {tag} dual hosts, {len(methods)*5} rows, {len(failures)} refused", flush=True)

    missing = {METHODS[0]: INPUTS, METHODS[1]: (0, 1, 2147483647), METHODS[3]: INPUTS}
    full = list(files.values())
    if before:
        run("old-six", [files[n] for n in SIX], rejected={**missing, METHODS[2]: INPUTS})
        run("old-eleven", full, rejected={METHODS[0]: INPUTS, METHODS[2]: INPUTS,
                                           METHODS[3]: (-1, -2147483648)})
    else:
        run("six", [files[n] for n in SIX], rejected=missing)
        run("forward", full)
        run("reverse", full[::-1])
        for index, name in enumerate(EXTRA[1:]):
            target = files[name]
            damaged = out / name / target.name
            damaged.parent.mkdir()
            raw = bytearray(target.read_bytes())
            raw[-1] ^= 1
            damaged.write_bytes(raw)
            method, args = ((METHODS[0], INPUTS), (METHODS[1], (0, 1, 2147483647)),
                            (METHODS[3], (0, 1, 2147483647)), (METHODS[3], (-1, -2147483648)))[index]
            run(f"tamper-{name}", [damaged if p == target else p for p in full], (method,), {method: args})
        run("restored", full)
    run("bare", [])
    require(hashes() == prior, "input or host changed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("hosts", "runtime", "dll", "cases", "out"):
        parser.add_argument("--" + option, type=Path, required=True)
    parser.add_argument("--before", action="store_true")
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.dll.resolve(),
           args.cases.resolve(), args.out.resolve(), args.before)
