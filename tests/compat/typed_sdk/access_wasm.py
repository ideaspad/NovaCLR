"""Replay delegate access, date, domain and base references on Windows and Node."""

import argparse
import json
from pathlib import Path
import shutil
import subprocess

from check_pair import check, require
from priority_wasm import INPUTS, build_clients
from supplemental_wasm import fixture_pin
from wasm import Toolchain, digest


# Logical name, generator directory, DLL, reference table.
JOBS = (
    ("serialize", "delegate_protected", "DelegateAccess", "cases"),
    ("allowed", "delegate_protected", "DelegateAccess", "family"),
    ("caught", "delegate_protected", "DelegateAccess", "negative"),
    ("mixed", "delegate_protected", "DelegateAccess", "mixed"),
    ("direct", "delegate_protected", "direct", "cases"),
    ("wrong", "delegate_protected", "wrong", "cases"),
    ("date", "date_refs", "DateRefs", "cases"),
    ("domain", "domain_refs", "DomainRefs", "cases"),
    ("slots", "domain_refs", "DomainRefs", "slots"),
    ("base", "base_refs", "BaseRefs", "cases"),
    ("denied", "base_refs/denied", "BaseRefs", "cases"),
)
REFUSALS = {
    "direct": (5, "object builtin requires virtual dispatch", ((2, 14), (8, 14))),
    "wrong": (5, "unbound external method", ((2, 14), (8, 14))),
    "denied": (3, "inaccessible value base receiver", ((1, 15), (2, 7))),
}


def fixtures(probes):
    files = {}
    for name, folder, dll, table in JOBS:
        files[name + ".dll"] = probes / folder / (dll + ".dll")
        files[name + ".tsv"] = probes / folder / (table + ".tsv")
    return files


def methods():
    # Match the independent .NET generator order. The negative table is an
    # executed catch, unlike the three deliberately rejected images.
    delegates = ("Delegate", "MulticastDelegate")
    operations = {"ObjectCtor": 29, "TypeCtor": 41, "CombineImpl": 2, "RemoveImpl": 1, "Method": 0}
    members = {owner + method: mask for owner in delegates for method, mask in operations.items()}
    members["DelegateDynamic"] = 17
    serialize = [("DelegateAccess", owner + "Serialize", 73) for owner in delegates]
    return {
        "serialize": serialize, "direct": serialize, "wrong": serialize,
        "allowed": [("DelegateAccess", "Allow" + key, mask) for key, mask in members.items()],
        "caught": [("DelegateAccess", "Reject" + key, None) for key in members],
        "mixed": [("DelegateAccess", "Mixed", 17)],
        "date": [("DateRefs", "Ticks", None)],
        "domain": [("DomainRefs", name, 1) for name in ("Domain", "Context")],
        "slots": [("DomainRefs", name, 1) for name in ("DomainSlot", "ContextSlot")],
        "base": [(name, "Exercise", 0) for name in ("ValueTypeBase", "EnumBase+Inside")],
        "denied": [(name, "Exercise", 0) for name in ("Outside", "Inside")],
    }


def expected(name, entries, table, b19=False):
    lines = table.read_text(encoding="ascii").splitlines()
    output, errors = [], []
    for index, ((owner, method, mask), line) in enumerate(zip(entries, lines, strict=True)):
        values = [1 if mask is None else x ^ mask for x in INPUTS]
        if name == "mixed":
            values = [value + 1 for value in values]
        require(line.split("\t") == [owner, method, *map(str, values)], name + " reference")
        if name not in REFUSALS:
            output.append(f"PASS {owner}::{method} {len(INPUTS)}")
            continue
        status, reason, sites = REFUSALS[name]
        if b19 and name == "wrong":
            reason = "unsupported external signature"
        token, site = sites[index]
        assembly = "BaseRefs" if name == "denied" else "DelegateAccess"
        for x, value in zip(INPUTS, values, strict=True):
            sentinel = 2147483647 if value == -2147483648 else -2147483648
            errors.append(f"{owner}::{method} input={x} expected={value} actual={sentinel} status={status}")
            errors.append(f"  invoke: 0x06{token:06X} IL_{site:04X}: {reason} [{assembly}.dll!{owner}.{method}]")
    output.append(f"NovaCLR priority methods={len(entries)} rows={len(entries) * len(INPUTS)} exceptions=0")
    return output, errors


def verify(tools, install, wasm, pair_pin, out, sources, input_pin, b19=False):
    check(wasm, install, pair_pin)
    require(fixture_pin(sources) == input_pin, "trusted access inputs")
    out.mkdir(parents=True)
    for name, source in sources.items():
        shutil.copyfile(source, out / name)
    require(fixture_pin({name: out / name for name in sources}) == input_pin, "copied access inputs")
    entries = methods()
    expected_lines = {k: expected(k, v, out / (k + ".tsv"), b19) for k, v in entries.items()}
    hashes = build_clients(tools, install, wasm, out, sources)
    for name in ("client.exe", "client.js", "client.wasm"):
        hashes[name] = digest(out / name)
    for name, (lines, errors) in expected_lines.items():
        for backend, command in (("windows", [out / "client.exe"]), ("node", [tools.node, "client.js"])):
            proc = subprocess.run([*command, name + ".dll", name + ".tsv"], cwd=out, env=tools.env,
                                  timeout=240, capture_output=True)
            for suffix, content in (("txt", proc.stdout), ("err", proc.stderr)):
                file = out / f"{backend}-{name}.{suffix}"
                file.write_bytes(content)
                hashes[file.name] = digest(file)
            require(proc.returncode == int(bool(errors)) and proc.stdout.decode().splitlines() == lines
                    and proc.stderr.decode().splitlines() == errors, backend + " " + name)
    check(wasm, install, pair_pin)
    require(fixture_pin(sources) == input_pin and all(digest(out / k) == h for k, h in hashes.items()),
            "changed access artifacts")
    rows = {k: len(v) * len(INPUTS) for k, v in entries.items()}
    accepted = sum(n for k, n in rows.items() if k not in REFUSALS)
    rejected = sum(rows[k] for k in REFUSALS)
    report = {"paired_summary_sha256": pair_pin, "inputs_sha256": input_pin, "sha256": hashes,
              "rows": rows, "matched": accepted, "refused": rejected, "caught_access_errors": rows["caught"]}
    if not b19:
        report["wrong_signature_reason"] = REFUSALS["wrong"][1]
    (out / "summary.json").write_text(json.dumps(report, indent=2, sort_keys=True) + "\n", encoding="ascii")
    print(f"Windows and Node matched {accepted} results including {rows['caught']} caught errors, "
          f"and {rejected} refusals")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--probes", type=Path, required=True)
    parser.add_argument("--b19", action="store_true", help="expect the .19 wrong-signature diagnostic")
    parser.add_argument("--print-pin", action="store_true", help="Only fingerprint trusted input files")
    for key in ("install", "wasm", "packs", "out"):
        parser.add_argument("--" + key, type=Path)
    parser.add_argument("--sha256")
    parser.add_argument("--inputs-sha256")
    args = parser.parse_args()
    files = fixtures(args.probes.resolve())
    if args.print_pin:
        print(fixture_pin(files))
    elif not all((args.install, args.wasm, args.packs, args.out, args.sha256, args.inputs_sha256)):
        parser.error("provide --install, --wasm, --packs, --out, --sha256 and --inputs-sha256")
    else:
        verify(Toolchain(args.packs.resolve()), args.install.resolve(), args.wasm.resolve(),
               args.sha256.lower(), args.out.resolve(), files, args.inputs_sha256.lower(), args.b19)
