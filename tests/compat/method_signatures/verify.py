"""Compare C# 14 and CoreLib metadata with .NET 10 SRM, optionally including all framework DLLs."""

import argparse
from collections import Counter
import csv
import hashlib
from itertools import zip_longest
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parent


def catalog(work: Path, group: str, directory: Path) -> list[Path]:
    """Require explicit classification of every input, including native runtime components."""
    reports = sorted((work / group).glob("*.dll.txt"))
    omitted = sorted((work / group).glob("*.dll.native"))
    entries = {path.name for path in directory.glob("*.dll")}
    if {p.stem for p in reports + omitted} != entries or len(reports) + len(omitted) != len(entries):
        raise ValueError(f"{group} metadata reports do not partition the DLLs")
    required = "System.Private.CoreLib.dll" if group == "runtime" else "System.Runtime.dll"
    if not any(path.stem == required for path in reports):
        raise ValueError(f"{group} lacks {required}")
    if group == "reference" and omitted:
        raise ValueError("reference pack contains a DLL without CLI metadata")
    print(f"{group} {len(reports)} managed, {len(omitted)} without CLI metadata", flush=True)
    return reports


def counts(rows: list[str]) -> tuple[str, list[int]]:
    header = rows[0].split()
    if len(header) != 7 or len(bytes.fromhex(header[0])) != 16:
        raise ValueError("expected a module identity and six table counts")
    expected = [int(item) for item in header[1:]]
    if min(expected) < 0 or sum(expected) != len(rows) - 1:
        raise ValueError("invalid table count or incomplete report")
    start = 1
    field_refs = locals_ = 0
    for table, count in zip((4, 6, 10, 17, 27, 43), expected):
        for row in range(1, count + 1):
            token, offset, size, _, tree = rows[start].split()
            if int(token) != (table << 24) | row:
                raise ValueError(f"wrong order or incomplete token at report line {start + 1}")
            if int(offset) < 0 or int(size) < 1 or tree == "-":
                raise ValueError(f"missing signature at report line {start + 1}")
            if tree.startswith("field("):
                if table not in (4, 10) or not tree.endswith(")") or tree == "field()":
                    raise ValueError(f"invalid field at report line {start + 1}")
                field_refs += table == 10
            elif table == 4:
                raise ValueError(f"missing FieldDef type at report line {start + 1}")
            elif table == 17 and tree.startswith("locals("):
                locals_ += 1
            elif table in (6, 10, 17) and not tree.startswith("fn("):
                raise ValueError(f"invalid method at report line {start + 1}")
            start += 1
    fields, definitions, references, standalone, types, methods = expected
    return header[0], [fields, definitions, references - field_refs, field_refs,
                       standalone - locals_, locals_, types, methods]


def compare(label: str, expected: list[str], actual: list[str]) -> None:
    for line, (wanted, found) in enumerate(zip_longest(expected, actual), 1):
        if wanted != found:
            raise ValueError(f"{label} line {line}\nSRM      {wanted}\nNovaCLR  {found}")


def check_fixture(declarations: list[str], calls: list[str]) -> None:
    """Require the intended shapes even if the SDK changes its emitted rows."""
    def signatures(lines: list[str], table: int) -> list[str]:
        return [line.split()[-1] for line in lines[1:] if int(line.split()[0]) >> 24 == table]

    if declarations[0].split()[0] == calls[0].split()[0]:
        raise ValueError("fixture modules share an MVID")
    methods = signatures(declarations, 0x06)
    references = signatures(calls, 0x0A)
    standalone = signatures(calls, 0x11)
    overloads = {"fn(0;1;p8;p8)", "fn(0;1;p9;p9)", "fn(0;1;ptr(p8);ptr(p8))",
                 "fn(0;1;vector(p8);vector(p8))", "fn(0;1;array(p8;2;;0,0);array(p8;2;;0,0))"}
    if not overloads.issubset(methods) or not overloads.issubset(references):
        raise ValueError("missing same-arity overloads")
    if "fn(5;1;p1;p8)" not in methods or not {"fn(5;1;p1;p8,p10,p14)", "fn(5;1;p1;p8,p13)"}.issubset(references):
        raise ValueError("missing vararg definition or optional arguments")
    nested = "fn(48;3;!!0;array(!0;3;;0,0,0),vector(vector(!1)),!!0)"
    if nested not in methods or nested not in references:
        raise ValueError("missing nested generic type and method variables")
    if "fn(0;4;p1;p22,p24,p25,ptr(ptr(p1)))" not in methods or not any("vector(inst(" in s for s in references):
        raise ValueError("missing typed reference, native integers, pointers or closed generic arrays")
    required = {"field(p8)", "field(ptr(p8))", "field(byref(!0))",
                "field(vector(!0))", "field(array(!1;2;;0,0))"}
    for group in (signatures(declarations, 4), references):
        if (not required.issubset(group) or not any(s.startswith("field(req(") for s in group)
                or not any(s.startswith("field(fn(9;") and s.count("opt(") == 2 for s in group)
                or not any(s.startswith("field(inst(") and s.count("inst(") == 2 for s in group)):
            raise ValueError("missing field definition or reference shape")
    if references.count("field(array(!1;2;;0,0))") < 2:
        raise ValueError("missing closed or open declaring type for the generic field")
    if not any(s.startswith("locals(") and "pinned(" in s for s in standalone):
        raise ValueError("missing pinned local")
    for group in (methods, references, standalone):
        if not any("req(" in s for s in group) or not any("fn(9;" in s and s.count("opt(") == 2 for s in group):
            raise ValueError("missing ordered modifiers or unmanaged convention")
    if "fn(0;2;!0;!0,!!0)" not in standalone:
        raise ValueError("missing generic calli")
    print(f"Fixture {len(signatures(declarations, 4))} FieldDef, "
          f"{len(methods) + len(signatures(calls, 0x06))} MethodDef, "
          f"{len(references) + len(signatures(declarations, 0x0A))} MemberRef, "
          f"{len(standalone)} StandAloneSig", flush=True)


def reject_fields(work: Path, native: Path, assemblies: dict[str, Path]) -> None:
    """Use the SRM byte ranges of valid fixtures. Mutated copies go only to NovaCLR."""
    location = work / "invalid"
    location.mkdir()
    cases = (
        ("Calls", 10, "field(p8)", "0608", 1, 0xff, 1, "unknown-element"),
        ("Calls", 10, "field(byref(!0))", "06101300", 2, 0x1e, 3, "method-variable"),
        ("Declarations", 4, "field(vector(!0))", "061d1300", 3, 2, 3, "owner-arity"),
        ("Declarations", 4, "field(ptr(p8))", "060f08", 0, 7, 0, "field-header"),
    )
    for name, table, shape, original, delta, value, error_at, reason in cases:
        rows = (work / f"{name}.txt").read_text(encoding="utf-8").splitlines()[1:]
        matches = [line.split() for line in rows if line.endswith(" " + shape)
                   and int(line.split()[0]) >> 24 == table]
        if len(matches) != 1:
            raise ValueError(f"{reason} requires one distinct field")
        token, offset, size = map(int, matches[0][:3])
        data = bytearray(assemblies[name].read_bytes())
        if data[offset:offset + size] != bytes.fromhex(original):
            raise ValueError(f"unexpected field encoding for {reason}")
        data[offset + delta] = value
        path = location / f"{reason}.dll"
        path.write_bytes(data)
        run = subprocess.run([native, path, "all"], cwd=work, capture_output=True, timeout=60)
        path.with_suffix(".stderr").write_bytes(run.stderr)
        expected = f"token 0x{token:08X} status 3 offset {offset + error_at}: ".encode()
        if run.returncode != 1 or not run.stderr.startswith(expected) or not run.stderr[len(expected):].strip():
            raise ValueError(f"wrong rejection for {reason}: {run.returncode} {run.stderr!r}")
    print(f"Rejected {len(cases)} field mutations with exact token and byte offsets", flush=True)


def check_typed_fields(work: Path, native: Path) -> None:
    """Keep the emitted byref-like fields separate from the C# and framework inventories."""
    for name, table in (("TypedFields", 4), ("TypedRefs", 10)):
        expected = (work / f"{name}.txt").read_text(encoding="utf-8").splitlines()
        counts(expected)
        fields = [line.split()[-1] for line in expected[1:]
                  if int(line.split()[0]) >> 24 == table and line.split()[-1].startswith("field(")]
        if (len(fields) != 2 or fields[0] != "field(p22)" or
                not re.fullmatch(r"field\(req\(t0:\d+;opt\(t0:\d+;p22\)\)\)", fields[1])):
            raise ValueError(f"missing direct or modified TypedReference in {name}: {fields}")
        report = work / f"{name}.actual"
        with report.open("wb") as output:
            subprocess.run([native, work / f"{name}.dll", "all"], cwd=work,
                           stdout=output, check=True, timeout=60)
        compare(name, expected, report.read_text(encoding="utf-8").splitlines())
    print("TypedReference matched 2 FieldDefs and 2 field MemberRefs, including ordered modifiers", flush=True)


def verify(work: Path, native: Path, framework: bool, refs: Path | None) -> None:
    env = {**os.environ, "Platform": "AnyCPU", "LIB": "", "DOTNET_CLI_UI_LANGUAGE": "en"}
    sdk = subprocess.check_output(["dotnet", "--version"], cwd=work, env=env, timeout=30, text=True)
    if not sdk.startswith("10."):
        raise RuntimeError("Use .NET 10 SDK")
    print("SDK", sdk.strip(), flush=True)
    for project in ("Calls", "SignatureOracle"):
        subprocess.run(["dotnet", "build", ROOT / f"{project}.csproj", "-c", "Release",
                        "--artifacts-path", work, "--nologo", "-m:1"], cwd=work,
                       env=env, check=True, timeout=150)
    assemblies = {name: work / "bin" / name / "release" / f"{name}.dll"
                  for name in ("Declarations", "Calls")}
    command = ["dotnet", work / "bin/SignatureOracle/release/SignatureOracle.dll",
               assemblies["Declarations"], assemblies["Calls"]]
    if framework:
        command.append("--framework")
        if refs:
            command.append(refs)
    subprocess.run(command, cwd=work, env=env, check=True, timeout=180 if framework else 60)
    core = Path((work / "core.path").read_text(encoding="utf-8")).resolve(strict=True)
    check_fixture((work / "Declarations.txt").read_text(encoding="utf-8").splitlines(),
                  (work / "Calls.txt").read_text(encoding="utf-8").splitlines())
    check_typed_fields(work, native)
    reject_fields(work, native, assemblies)
    jobs = [("fixture", dll, work / f"{name}.txt", "all") for name, dll in assemblies.items()]
    if framework:
        for group, source in (("runtime", core.parent), ("reference", refs)):
            if source is None:
                continue
            reports = catalog(work, group, source)
            jobs.extend((group, source / path.stem, path, "catalog") for path in reports)
    else:
        jobs.append(("runtime", core, work / "CoreLib.txt", "definitions"))

    columns = ("field_def", "method_def", "method_ref", "field_ref", "call_site",
               "local_sig", "type_spec", "method_spec")
    totals: dict[str, Counter] = {}
    with (work / "matched.tsv").open("w", encoding="utf-8", newline="") as stream:
        writer = csv.writer(stream, delimiter="\t", lineterminator="\n")
        writer.writerow(("group", "assembly", "sha256", "mvid", *columns))
        for group, dll, oracle, mode in jobs:
            expected = oracle.read_text(encoding="utf-8").splitlines()
            report = oracle.with_suffix(".actual")
            with report.open("wb") as output:
                subprocess.run([native, dll, mode], cwd=work, stdout=output, check=True, timeout=60)
            rows = report.read_text(encoding="utf-8").splitlines()
            compare(f"{group}/{dll.name}", expected, rows)
            mvid, classified = counts(rows)
            digest = hashlib.sha256(dll.read_bytes()).hexdigest()
            writer.writerow((group, dll.name, digest, mvid, *classified))
            totals.setdefault(group, Counter()).update(dict(zip(columns, classified)))
            print(f"NovaCLR {group}/{dll.name} {len(rows) - 1} rows matched SHA-256 {digest}", flush=True)
    for group, summary in totals.items():
        print(group, summary.total(), "rows", *(f"{name}={summary[name]}" for name in columns))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--out", type=Path, help="retain reports in a new directory")
    parser.add_argument("--framework", action="store_true", help="check all managed runtime DLLs")
    parser.add_argument("--refs", type=Path, help="also check the matching ref/net10.0 directory")
    args = parser.parse_args()
    if args.refs and not args.framework:
        parser.error("--refs requires --framework")
    references = args.refs.resolve(strict=True) if args.refs else None
    executable = args.native.resolve(strict=True)
    if args.out:
        directory = args.out.resolve()
        directory.mkdir(parents=True)
        verify(directory, executable, args.framework, references)
    else:
        directory = Path(tempfile.mkdtemp(prefix="novaclr-method-signatures-"))
        try:
            verify(directory, executable, args.framework, references)
        except BaseException:
            print("Failed fixture retained in", directory)
            raise
        shutil.rmtree(directory)
