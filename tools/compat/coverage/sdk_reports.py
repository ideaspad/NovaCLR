"""TASK-049. Cross-check complete Windows SDK report sets without running a VM.

Python 3.11+, standard library. Example from a matching checkout:
  python -B tools/compat/coverage/sdk_reports.py --kit . tests/compat/typed_sdk
  python -B tools/compat/coverage/sdk_reports.py --artifacts --kit . path/to/kit
Repeat --kit SOURCE REPORTS for other builds, using each build's source snapshot.
The report directory contains either NAME-summary.json or NAME/summary.json.
Save stdout as UTF-8 JSON. Recheck the same ordered inputs with --expect FILE.
An exit of 0 means consistent offline evidence only. Invalid evidence exits 1,
invalid arguments exit 2. No files are written and no input code is imported.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import sys

from assign import ROOT, SDK, digest, require
from preflight import TESTS, check_sdk

sys.path.insert(0, str(TESTS))
sys.path.insert(0, str(ROOT / "tools/sdk"))
from language_host import verify as matrix
import local_sdk
from local_sdk import FILES, HEADER, LIB as LIBRARY


INSTALL = ("installed", "extra", "values", "installed-suites")
EXPANDED = ("zip-check", "zip-extra", "zip-values", "zip-suites")
PROVENANCE = ("package_sha256", "package_inputs_sha256", "package_base_commit")
FLAGS = ["/nologo", "/TC", "/std:c11", "/MD", "/W4", "/WX", "/utf-8",
         "/Iinclude", "host.c", "/Fehost.exe", "/link", "/machine:x64", LIBRARY]
# Independent inventory matching the TASK-052 public C11 consumers. Never derive
# the denominator, a path to read, or compiler options from a supplied manifest.
LIVE = {
    "block_exec", "boxed_dispatch", "boxing", "calendar_exec", "calli_exec", "fnptr_local",
    "generic_exec", "generic_owner_exec", "generic_static_exec", "instances", "integer",
    "interfaces", "intrinsics", "linq_exec", "module_init", "sizeof_exec", "span_slice",
    "struct_array_exec", "tail_exec", "typed_strings", "typedref_exec", "vectors", "volatile_exec",
}
HOSTS = {"language_host": "language_host/host.c", "boxed_dispatch": "struct_exec/consumer.c",
         "interfaces": "interfaces/constrained_test.c"}
# The archived two-file consumer never loaded framework images. Bind that
# form only to its exact recorded source and reference inputs.
ARCHIVED_STRING_HOST = "c8acba69b3718200914b7d758a883119fce8facc62f6c22087a7ec397d4bde64"
ARCHIVED_STRING_INPUTS = {
    "fixture.dll": "a3a6873d1e184baba8ba901eeae35b850bf10d01a8111d679d3bac3920e0705b",
    "rows.txt": "705c973de4f656e5c05d19b08b09fa425a9b0921dd9fe7b4f3c4c3d12bb4714c",
}
STRING_IMAGES = {
    "System.Runtime.dll": "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445",
    "System.Private.CoreLib.dll": "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28",
}
EXTRA = {"dynamic_strings": {"fixture.dll", "rows.txt", *STRING_IMAGES},
         "typed_handlers": {"fixture.dll", "fault.dll"},
         "statics": {"fixture.dll", "direct.txt", "forward.txt"}}
VALUE_INPUTS = {
    "static_refs": {name: {"StaticRefs.dll", f"{name}--7.txt", f"{name}-31.txt"}
                    for name in ("strings", "arrays", "classes", "delegates", "closures",
                                 "mixed", "twins", "broken")},
    "struct_exec": {"full": {"StructExec.dll", "rows.txt"}},
    "array_ops": {"arrays": {"ArrayProbe.dll", "expected.txt"}},
    "number_exec": {"numbers": {"Numbers.dll", "cases.txt"}, "ledger": {"Numbers.dll", "ledger.txt"},
                    "finite": {"Finite.dll", "finite.txt"}, "invalid": {"Invalid.dll"}},
}


def unique_object(pairs):
    result = {}
    for key, value in pairs:
        require(key not in result, f"duplicate JSON key {key!r}")
        result[key] = value
    return result


def load_record(path):
    raw = path.read_bytes()
    data = json.loads(raw.decode("utf-8"), object_pairs_hook=unique_object)
    require(isinstance(data, dict), f"{path.name}: expected JSON object")
    return data, hashlib.sha256(raw).hexdigest()


def valid_digest(value, size=64):
    return isinstance(value, str) and re.fullmatch(f"[0-9a-f]{{{size}}}", value) is not None


def load_reports(root):
    names = INSTALL + EXPANDED
    archive = {n: root / (n + "-summary.json") for n in names}
    raw = {n: root / n / "summary.json" for n in names}
    has_archive = any(p.is_file() for p in archive.values())
    require(not (has_archive and any(p.is_file() for p in raw.values())), "mixed report layouts")
    reports, hashes = {}, {}
    for name, path in (archive if has_archive else raw).items():
        try:
            reports[name], hashes[name] = load_record(path)
        except (OSError, ValueError) as error:
            raise ValueError(f"{name}: {error}") from error
    return reports, hashes


def check_fixtures(extra, values):
    require(values["fixture_sdk"] == SDK, "wrong fixture SDK")
    for report in (extra, values):
        require(valid_digest(report["fixtures_sha256"]), "invalid fixture manifest digest")
    for name, files in EXTRA.items():
        fixture = extra["suites"][name]
        inputs = fixture["fixture_sha256"]
        if name == "dynamic_strings":
            if fixture["inputs_sha256"]["host.c"] == ARCHIVED_STRING_HOST:
                require(inputs == ARCHIVED_STRING_INPUTS, "archived string fixture drift")
                continue
            require(all(inputs.get(f) == h for f, h in STRING_IMAGES.items()), "string image drift")
        require(inputs.keys() == files and all(map(valid_digest, inputs.values())),
                f"{name}: invalid fixture inputs")
    for name, cases in VALUE_INPUTS.items():
        seen = {}
        for label, files in cases.items():
            case = values["suites"][name]["cases"][label]
            inputs = case["inputs"]
            require(inputs.keys() == files and all(map(valid_digest, inputs.values())),
                    f"{name}/{label}: invalid value inputs")
            # A successful negative IL case may intentionally emit no lines.
            require(isinstance(case["stdout"], list) and
                    all(isinstance(line, str) and line for line in case["stdout"]),
                    f"{name}/{label}: missing stdout")
            # All cases in a suite use the same executable and share fixture files.
            for key, value in {**inputs, "host.exe": case["host_sha256"]}.items():
                require(valid_digest(value) and seen.setdefault(key, value) == value,
                        f"{name}/{label}: inconsistent {key}")


def check_group(tests, group, packaged):
    language, extra, values, live = group
    installation = check_sdk(group[:3])
    require(type(language["cases"]) is int and type(language["counts"]["passed"]) is int,
            "invalid language counts")
    reference, sha = load_record(tests / "csharp14/reference.json")
    require(language["reference_sha256"] == sha and language["image_sha256"] == reference["sha256"].lower()
            and language["cases_sha256"] == digest(tests / "csharp14/expected.tsv")
            and language["baseline_sha256"] == digest(tests / "language_host/baseline.tsv"),
            "language input drift")
    package = {key: language[key] for key in PROVENANCE}
    require(all((value is not None) == packaged for value in package.values()), "wrong package origin")
    require(live["accepted"] is True and live["reference"] == "live Microsoft .NET 10"
            and live["backend"] == language["backend"] and live["subject"] == language["subject"],
            "wrong live execution subject")
    require(live["installation_sha256"] == installation, "different live installation")
    require(live["suites"].keys() == LIVE, "live suite inventory drift")
    check_fixtures(extra, values)
    consumers = {"language_host": language, **extra["suites"], **values["suites"], **live["suites"]}
    for name, result in consumers.items():
        source = HOSTS.get(name, name + "/consumer.c")
        expected = {**installation, "host.c": digest(tests / source)}
        require(result["inputs_sha256"] == expected, f"{name}: consumer or installation drift ({source})")
        require(all(result[key] == package[key] for key in PROVENANCE), f"{name}: inconsistent package")
        require(result["compiler_flags"] == FLAGS, f"{name}: compiler flag drift")
        if name not in VALUE_INPUTS:
            require(valid_digest(result["host_sha256"]), f"{name}: invalid host digest")
        if name in LIVE:
            require(result["accepted"] is True and type(result["returncode"]) is int
                    and result["returncode"] == 0, f"{name}: failed live consumer")
            require(result["options"] == (["--constrained"] if name == "interfaces" else []),
                    f"{name}: option drift")
            require(result["driver_sha256"] == digest(tests / name / "verify.py"), f"{name}: driver drift")
            require(valid_digest(result["log_sha256"]), f"{name}: invalid log digest")
    return installation


def check_pair(source, reports):
    tests = source / "tests/compat"
    head = reports["installed"]["verifier_git_head"]
    toolchain = reports["installed"]["toolchain"]
    require(head is None or valid_digest(head, 40), "invalid verifier revision")
    require(toolchain.keys() == {"VCToolsVersion", "WindowsSDKVersion"}
            and all(isinstance(v, str) and re.fullmatch(r"[0-9.]+", v) for v in toolchain.values()),
            "invalid toolchain")
    for name, report in reports.items():
        require(report["verifier_git_head"] == head and report["toolchain"] == toolchain,
                f"{name}: verifier or toolchain drift")
    # The install and the packaged SDK are independently linked builds. Within
    # each path all 31 consumers must use one header and one library.
    installs = {}
    for names, packaged in ((INSTALL, False), (EXPANDED, True)):
        try:
            install = check_group(tests, [reports[n] for n in names], packaged)
            require(install[HEADER] == digest(source / "docs/contracts/novaclr.h"), "SDK header drift")
            installs[names[0]] = install
        except (ValueError, KeyError, TypeError, AttributeError) as error:
            raise ValueError(f"{names[0]}: {error}") from error
    for name in ("extra", "values"):
        left, right = reports[name], reports["zip-" + name]
        require(left["fixtures_sha256"] == right["fixtures_sha256"], f"{name}: fixture manifest drift")
        for suite, result in left["suites"].items():
            other = right["suites"][suite]
            if name == "extra":
                require(result["fixture_sha256"] == other["fixture_sha256"], f"{suite}: fixture drift")
            else:
                for label, case in result["cases"].items():
                    compare = other["cases"][label]
                    require(case["inputs"] == compare["inputs"] and case["stdout"] == compare["stdout"],
                            f"{suite}/{label}: value input or output drift")
    return installs


def check_fixture_files(root, reports, name):
    folder = root / ("fx-" + name)
    record, sha = load_record(folder / "fixtures.json")
    suites = reports[name]["suites"]
    require(sha == reports[name]["fixtures_sha256"] == (root / (name + ".pin")).read_text("utf-8").strip(),
            f"{name}: fixture pin mismatch")
    require(record["version"] == 1 and record["executor"] == "Microsoft .NET"
            and record["suites"].keys() == suites.keys(), f"{name}: wrong fixture source")
    if name == "values":
        require(record["sdk"] == SDK, "fixture SDK drift")
    for suite, result in suites.items():
        oracle = record["suites"][suite]
        require(oracle["consumer_sha256"] == result["inputs_sha256"]["host.c"], f"{suite}: fixture host drift")
        if name == "extra":
            inputs = result["fixture_sha256"]
            outputs = {Path(suite): oracle["expected"]}
        else:
            inputs = {k: v for case in result["cases"].values() for k, v in case["inputs"].items()}
            expected = {label: case["stdout"] for label, case in result["cases"].items()}
            require(oracle["expected"] == expected, f"{suite}: value oracle drift")
            outputs = {Path(suite, label): lines for label, lines in expected.items()}
        require(oracle["inputs"] == inputs, f"{suite}: fixture record drift")
        for file, value in inputs.items():
            require(digest(folder / suite / file) == value, f"{suite}/{file}: fixture bytes drift")
        for path, lines in outputs.items():
            for prefix in ("", "zip-"):
                actual = (root / (prefix + name) / path / "stdout.txt").read_text("utf-8").splitlines()
                require(actual == lines, f"{prefix}{name}/{path}: output drift")


def package_inputs(source):
    """Digest the format 3 local_sdk.snapshot input set without copying or building it."""
    names = ["CMakeLists.txt", "cmake/NovaCLRConfig.cmake", "docs/contracts/novaclr.h",
             "tools/sdk/local_sdk.py", *local_sdk.NOTICE_HASHES]
    names.extend("tests/scalar/" + Path(name).name for name in (local_sdk.SAMPLE, local_sdk.BATCH_SAMPLE))
    names.extend("docs/examples/Probe/" + name for name in local_sdk.PROBE_INPUTS)
    names.extend(p.relative_to(source).as_posix() for p in (source / "src").rglob("*")
                 if p.suffix in {".h", ".cpp", ".hpp", ".inc"})
    hashes = {name: digest(source / name) for name in names}
    return local_sdk.digest(local_sdk.encode(hashes))


def check_artifacts(source, root, reports, installs):
    # Reuse the trusted checkout's pure parser. Do not import verifier code
    # from the source snapshot or execute any program from the supplied kit.
    oracle = root / "installed/oracle"
    language = reports["installed"]
    require(digest(oracle / "CSharp14.dll") == language["image_sha256"]
            and digest(oracle / "cases.tsv") == language["cases_sha256"]
            and digest(oracle / "reference.json") == language["reference_sha256"], "language oracle drift")
    expected = matrix.read_inputs(oracle, language["image_sha256"])
    for names, folder in ((INSTALL, "install"), (EXPANDED, "expanded")):
        for file, sha in installs[names[0]].items():
            require(digest(root / folder / file) == sha, f"{folder}/{file}: installation bytes drift")
        host = root / names[0]
        rows, counts, ok = matrix.compare(*expected, (host / "host.tsv").read_text("utf-8"), strict=True)
        require(ok and counts == language["counts"] and rows == (host / "matrix.tsv").read_text("utf-8"),
                f"{host.name}: language results drift")
        for name, suite in reports[names[-1]]["suites"].items():
            require(digest(root / names[-1] / (name + ".log")) == suite["log_sha256"],
                    f"{names[-1]}/{name}: log drift")
    manifest, sha = load_record(root / "expanded/manifest.json")
    package = reports["zip-check"]
    require(sha == package["package_sha256"] == (root / "manifest.pin").read_text("utf-8").strip(),
            "package pin mismatch")
    require(package_inputs(source) == package["package_inputs_sha256"], "package source input drift")
    require(manifest["inputs_sha256"] == package["package_inputs_sha256"]
            and manifest["base_commit"] == package["package_base_commit"]
            and manifest["fixture_sdk"] == SDK and manifest["format"] == 3
            and re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._-]{0,63}", manifest["version"])
            and manifest["backend"] == "NovaCLR-static" and manifest["abi"] == 1
            and manifest["target"] == "windows-x64" and manifest["product_enabled"] is False
            and manifest["sha256"].keys() == set(FILES)
            and all(manifest["sha256"][f] == v for f, v in installs["zip-check"].items()),
            "package manifest drift")
    for file in sorted(set(FILES) - {HEADER, LIBRARY}):
        require(digest(root / "expanded" / file) == manifest["sha256"][file],
                f"expanded/{file}: package file drift")
    for name in ("extra", "values"):
        check_fixture_files(root, reports, name)
    return manifest["version"]


def audit(kits, artifacts=False):
    result = {"scope": "offline SDK report consistency", "fixture_sdk": SDK,
              "release_approval": None, "artifacts_checked": artifacts, "kits": []}
    for index, (source, root) in enumerate(kits, start=1):
        try:
            reports, hashes = load_reports(root)
            installs = check_pair(source, reports)
            version = check_artifacts(source, root, reports, installs) if artifacts else None
            language, package = reports["installed"], reports["zip-check"]
            result["kits"].append({
                "group": index, "version": version, "verifier_git_head": language["verifier_git_head"],
                "subject": language["subject"], "backend": language["backend"],
                "toolchain": language["toolchain"], "reports_sha256": hashes,
                "installation_sha256": installs, "package": {key: package[key] for key in PROVENANCE},
                "fixtures_sha256": {n: reports[n]["fixtures_sha256"] for n in ("extra", "values")},
                "per_installation": {"language_cases": language["cases"], "extra_suites": len(EXTRA),
                                     "value_suites": len(VALUE_INPUTS), "live_suites": len(LIVE)},
            })
        except (OSError, ValueError, KeyError, TypeError, AttributeError) as error:
            raise ValueError(f"group {index} ({root.name}): {error}") from error
    require(result["kits"], "no SDK reports")
    return result


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--kit", type=Path, nargs=2, action="append", required=True,
                        metavar=("SOURCE", "REPORTS"), help="source checkout and matching report directory")
    parser.add_argument("--artifacts", action="store_true",
                        help="also require and check local kit files, pins, fixtures and execution logs")
    parser.add_argument("--expect", type=Path, metavar="FILE",
                        help="require an exact match to an independently saved UTF-8 audit summary")
    args = parser.parse_args(argv)
    try:
        report = audit(args.kit, args.artifacts)
        if args.expect:
            expected, _ = load_record(args.expect)
            # JSON distinguishes true from 1 and integer counts from floats.
            require(json.dumps(expected, sort_keys=True) == json.dumps(report, sort_keys=True),
                    "saved audit mismatch (check report digests, group order and --artifacts)")
    except (OSError, ValueError) as error:
        print(f"SDK reports failed: {error}", file=sys.stderr)
        return 1
    print(json.dumps(report, indent=2, sort_keys=True))
    return 0


if __name__ == "__main__":
    sys.exit(main())
