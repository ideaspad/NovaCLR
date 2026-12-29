"""TASK-049. Compare a delivered SDK with separate plain and audit hosts.
Use a trusted MSVC x64 prompt and separately retained pins. Review with sdk_review.py.
"""
import argparse
import importlib.util
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

from assign import ROOT, digest, require
import priority
import sdk_distribution as delivery
import sdk_reports
import sdk_sites


CLIENT = Path(__file__).resolve().parents[3] / "tests/compat/coverage/sdk_client.c"
RUNTIME = {
    "Microsoft.VisualBasic.Core.dll": "578203d4915aa43283a3d6fa1083f4b80f333ef544e39ff0fcfdada1b7499a7d",
    "System.Runtime.dll": "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445",
    "System.Private.CoreLib.dll": "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28",
}
FAMILIES = {"CharCases", "CharSpanCases", "Numeric23Cases", "Math21Cases",
            "Decimal20Cases", "Decimal23Cases", "ByteLocals20Cases", "Convert17Cases"}


def load_runner():
    # Avoid a collision with the surface preflight's module named run.
    path = sdk_reports.TESTS / "typed_sdk/run.py"
    spec = importlib.util.spec_from_file_location("delivery_run", path)
    runner = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(runner)
    return runner


def checked_file(path, sha):
    require(digest(path) == sha, f"changed input: {path}")
    return path


def selected_cases(fixture, summary):
    rows = []
    names = []
    for line in (fixture / "cases.tsv").read_text(encoding="utf-8-sig").splitlines():
        fields = line.split("\t")
        if fields[0] in FAMILIES:
            require(len(fields) == 2 + priority.SAMPLES, f"invalid case: {line}")
            names.append("::".join(fields[:2]))
            rows.append(line)
    expected = [n for n in summary["entries"] if n.split("::")[0] in FAMILIES]
    require(sorted(names) == expected and {n.split("::")[0] for n in names} == FAMILIES,
            "selected case names do not match archive")
    return rows, names


def check_output(path, rows):
    result = path.read_text(encoding="ascii").splitlines()
    require(len(result) == len(rows), f"{path}: expected {len(rows)} rows, got {len(result)}")
    for line, (actual, expected) in enumerate(zip(result, rows), 1):
        require(actual == expected, f"{path} row {line}: expected {expected!r}, got {actual!r}")


def run_host(runner, exe, args, work, logs, mode):
    stdout, stderr = logs / (mode + ".tsv"), logs / (mode + ".stderr")
    with stdout.open("xb") as out, stderr.open("xb") as err:
        result = subprocess.run([exe, *args], cwd=work, env=runner.host_environment(),
                                timeout=180, stdout=out, stderr=err, check=False)
    require(result.returncode == 0 and stderr.stat().st_size == 0,
            f"{exe} {mode} status {result.returncode}, inspect {stderr}")
    return stdout


def compile_client(runner, scratch, folder, args, source, cpp, report):
    folder.mkdir()
    package = source == "zip-check"
    settings = argparse.Namespace(
        install=None if package else args.kit / "install",
        package=scratch / "restored" if package else None,
        sha256=args.manifest_sha256 if package else None)
    with tempfile.TemporaryDirectory(dir=scratch) as tmp:
        work = Path(tmp)
        build = runner.compile_consumer(settings, work, CLIENT, cpp=cpp)
        expected = {**report["installation_sha256"][source],
                    "host.cpp" if cpp else "host.c": digest(CLIENT)}
        require(build["inputs_sha256"] == expected, "compiler inputs differ from delivery")
        if package:
            require(all(build[k] == v for k, v in report["package"].items()),
                    "compiler package identity mismatch")
        build["imports"] = runner.sdk.host_imports(work)
        shutil.copyfile(work / "host.exe", folder / "host.exe")
        build["exe_sha256"] = digest(work / "host.exe")
    return build


def run_clients(args, runner, work, names, rows, report, images):
    results = {}
    entries = work / "entries.tsv"
    entries.write_text("".join(name.replace("::", "\t") + "\n" for name in names),
                       encoding="ascii", newline="\n")
    input_hashes = {**images, entries.name: digest(entries)}
    shutil.copyfile(entries, args.output / entries.name)
    for source in ("installed", "zip-check"):
        for cpp in (False, True):
            label = source + ("-cpp17" if cpp else "-c11")
            folder = args.output / label
            build = compile_client(runner, work.parent, folder, args, source, cpp, report)
            exe = work / "host.exe"
            shutil.copyfile(folder / "host.exe", exe)
            expected = {**input_hashes, exe.name: build["exe_sha256"]}
            for mode in ("scalar", "batch"):
                require({p.name: digest(p) for p in work.iterdir()} == expected, "client inputs changed")
                path = run_host(runner, exe, [mode], work, folder, mode)
                check_output(path, rows)
                build[mode + "_sha256"] = digest(path)
            require({p.name: digest(p) for p in work.iterdir()} == expected, "client files changed")
            results[label] = build
    return results


def run_frozen(args, runner, work, rows, names, images, sites):
    folder = args.output / "comparison"
    folder.mkdir()
    (folder / "subset.tsv").write_text("\n".join(rows) + "\n", encoding="ascii", newline="\n")
    argv = [item for file in RUNTIME for item in ("--load", work / file)]
    argv.extend([work / "Priority.dll", "subset.tsv"])
    pins = {"priority_plain.exe": args.plain_sha256, "bcl_audit_host.exe": args.audit_sha256}
    require(len(set(pins.values())) == 2, "identical audit and plain host pins")
    for name, pin in pins.items():
        exe = checked_file(args.frozen / name, pin)
        extra = [] if name == "priority_plain.exe" else ["audit.tsv", "linked.tsv"]
        path = run_host(runner, exe, argv + extra, folder, folder, exe.stem)
        checked_file(exe, pin)
        require(priority.check_pass(path.read_text(encoding="utf-8")) == sorted(names),
                f"{name}: comparison methods differ")
    result = sdk_sites.verify(folder, set(names), sites, images["Priority.dll"],
                              images["System.Private.CoreLib.dll"], args.fixture / "trace.tsv")
    result["executables_sha256"] = pins
    result["artifacts_sha256"] = {p.name: digest(p) for p in folder.iterdir()}
    return result


def verify(args):
    runner = load_runner()
    toolchain = runner.sdk.toolchain()
    require(sdk_reports.package_inputs(ROOT) == args.comparison_inputs_sha256,
            "comparison source inputs changed")
    summary, sites = priority.archived()
    fixture = {"Priority.dll": summary["dll_sha256"], "cases.tsv": summary["cases_sha256"],
               "trace.tsv": summary["trace_sha256"]}
    for name, sha in fixture.items():
        checked_file(args.fixture / name, sha)
    rows, names = selected_cases(args.fixture, summary)
    images = {**RUNTIME, "Priority.dll": fixture["Priority.dll"]}
    args.output.mkdir(parents=True)
    with tempfile.TemporaryDirectory(dir=args.output) as temp:
        scratch = Path(temp)
        kit = delivery.verify(args.source, args.kit, args.library_sha256,
                              args.manifest_sha256, args.archive_sha256, scratch / "restored")
        work = scratch / "client"
        work.mkdir()
        for name, pin in images.items():
            source = args.fixture if name == "Priority.dll" else args.runtime
            shutil.copyfile(source / name, work / name)
            checked_file(work / name, pin)
        clients = run_clients(args, runner, work, names, rows, kit["consumers"], images)
        (work / "host.exe").unlink()
        (work / "entries.tsv").unlink()
        comparison = run_frozen(args, runner, work, rows, names, images, sites)
        for name, pin in images.items():
            checked_file(work / name, pin)
        for name, sha in fixture.items():
            checked_file(args.fixture / name, sha)
    record = {
        "scope": "Independent SDK outputs and separate comparison host observations",
        "release_approval": None, "toolchain": toolchain, "fixture_sha256": fixture,
        "runtime": priority.PACK_VERSION, "runtime_sha256": RUNTIME,
        "client_sha256": digest(CLIENT), "entries_sha256": digest(args.output / "entries.tsv"),
        "comparison_inputs_sha256": args.comparison_inputs_sha256,
        "families": sorted(FAMILIES), "methods": len(names), "rows_per_run": len(names) * priority.SAMPLES,
        "delivery": kit, "sdk_clients": clients, "comparison": comparison,
    }
    raw = json.dumps(record, indent=2, sort_keys=True) + "\n"
    (args.output / "summary.json").write_text(raw, encoding="utf-8", newline="\n")
    return record


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    delivery.arguments(parser)
    parser.add_argument("--fixture", type=Path, required=True, help="retained Priority.dll, cases.tsv, trace.tsv")
    parser.add_argument("--runtime", type=Path, required=True, help="Microsoft.NETCore.App/10.0.14")
    parser.add_argument("--frozen", type=Path, required=True, help="trusted comparison executables")
    parser.add_argument("--comparison-inputs-sha256", required=True, help="comparison source input pin")
    parser.add_argument("--plain-sha256", required=True)
    parser.add_argument("--audit-sha256", required=True)
    parser.add_argument("--output", type=Path, required=True, help="new report directory")
    args = parser.parse_args()
    for field in ("kit", "source", "fixture", "runtime", "frozen", "output"):
        setattr(args, field, getattr(args, field).resolve())
    try:
        record = verify(args)
    except (*delivery.ERRORS, subprocess.SubprocessError) as exc:
        print(f"SDK host comparison failed: {exc}", file=sys.stderr)
        return 1
    print(f"{len(record['sdk_clients'])} SDK clients x 2 modes, 2 comparison hosts, "
          f"{record['methods']} methods, {record['rows_per_run']} rows per run")
    print(f"summary SHA-256 {digest(args.output / 'summary.json')}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
