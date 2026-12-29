"""TASK-049/052. Recheck retained Windows SDK consumers across deliveries.

Supply each source snapshot with its own original kit, Priority run and berth
run. Each report directory must have a separately retained summary.json pin.
Repeated --delivery groups compare results for the same fixed test inputs.
No host, compiler or .NET process is run. The trusted Python verifiers read
the original evidence and use temporary space to check the ZIP and audit rows.
The samples are local tests. No third-party product or release is certified.

  python -B tools/compat/coverage/sdk_consumers.py --priority-fixture DIR
    --berth-reference DIR --comparison-hosts DIR
    --delivery SOURCE KIT PRIORITY_REPORT PRIORITY_PIN BERTH_REPORT BERTH_PIN

Save stdout as UTF-8 JSON and optionally supply it with --expect on replay.
Exit codes are 0 for consistent evidence, 1 for invalid data and 2 for usage.
"""
import argparse
import json
from pathlib import Path
import re
import subprocess
import sys

from assign import PACK_VERSION, digest, require
import sdk_cross_host as cross
import sdk_distribution as distribution
import sdk_reports
import sdk_review


BERTH = Path(__file__).resolve().parents[3] / "tests/compat/typed_sdk/berths.py"
LANGUAGES = ("c11", "cpp17")
ORIGINS = {"install": "installed", "zip": "zip-check"}


def pinned_record(folder, pin):
    report, actual = sdk_reports.load_record(folder / "summary.json")
    require(actual == pin, f"{folder.name}: independent summary digest mismatch")
    return report


def exact(left, right, message):
    # Evidence includes booleans, counts and nulls. Keep the JSON types.
    require(json.dumps(left, sort_keys=True) == json.dumps(right, sort_keys=True), message)


def bind_origins(delivery, berth):
    group = delivery["consumers"]
    package = group["package"]
    expected = {short: group["installation_sha256"][key] for short, key in ORIGINS.items()}
    exact(berth["origins"], expected, "berth and Priority consumers use different libraries or headers")
    require(berth["archive_sha256"] == delivery["archive_sha256"]
            and berth["package_version"] == group["version"]
            and berth["manifest_sha256"] == package["package_sha256"]
            and berth["package_inputs_sha256"] == package["package_inputs_sha256"]
            and berth["package_base_commit"] == package["package_base_commit"],
            "berth and Priority consumers use different packages")
    return expected


def validate_clients(priority, berth):
    """Require each real compile record to refer to the corresponding SDK copy."""
    delivery = priority["delivery"]
    origins = bind_origins(delivery, berth)
    clients = priority["sdk_clients"]
    expected = {f"{label}-{lang}" for label in ORIGINS.values() for lang in LANGUAGES}
    require(clients.keys() == expected, "expected four Priority consumers")
    stats = {}
    for short, label in ORIGINS.items():
        for lang in LANGUAGES:
            client = clients[f"{label}-{lang}"]
            app = berth["clients"][f"{short}-{lang}"]
            file = "host.c" if lang == "c11" else "host.cpp"
            exact(client["inputs_sha256"], {**origins[short], file: priority["client_sha256"]},
                  f"{label} {lang}: Priority compiler inputs changed")
            # The standalone berth verifier checks the full compiler/linker
            # command against the trusted implementation for each language.
            exact(client["compiler_flags"], app["compiler_flags"], f"{label} {lang}: compiler flags differ")
            for key in ("package_sha256", "package_inputs_sha256", "package_base_commit"):
                require(client[key] == app[key], f"{label} {lang}: {key} differs")
            imports = client["imports"]
            rule = r"(advapi32|kernel32|msvcp140|vcruntime140(_1)?|ucrtbase|api-ms-win-crt-[a-z0-9-]+)\.dll"
            require(isinstance(imports, list) and imports == sorted(set(imports))
                    and "kernel32.dll" in imports and all(re.fullmatch(rule, n) for n in imports),
                    f"{label} {lang}: invalid host imports")
            for name, value in (("priority_results", client["scalar_sha256"]),
                                ("priority_results", client["batch_sha256"]),
                                ("berth_results", app["stdout_sha256"]),
                                ("berth_diagnostics", app["diagnostics_sha256"])):
                require(sdk_reports.valid_digest(value) and value == stats.setdefault(name, value),
                        f"{label} {lang}: inconsistent {name}")
    return stats


def verify_berth(folder, pin, reference, reference_pin, kit, delivery):
    # The existing verifier imports typed_sdk/run.py. Use a clean interpreter
    # to avoid aliasing coverage's surface module of the same name. Only the
    # trusted checkout's script is used, never code from an input directory.
    group = delivery["consumers"]
    lib = group["installation_sha256"]["installed"][sdk_reports.LIBRARY]
    proc = subprocess.run([
        sys.executable, "-E", "-B", BERTH, "verify", "--report", folder,
        "--summary-sha256", pin, "--reference", reference, "--reference-sha256", reference_pin,
        "--install", kit / "install", "--library-sha256", lib, "--archive", kit / "kit.zip",
        "--archive-sha256", delivery["archive_sha256"],
        "--manifest-sha256", group["package"]["package_sha256"],
    ], capture_output=True, timeout=180)
    require(proc.returncode == 0, "berth review failed: " + proc.stderr.decode("utf-8", "replace").strip())


def verify_one(spec, fixture, reference, frozen):
    source, kit, priority_root, priority_pin, berth_root, berth_pin = spec
    source, kit = Path(source), Path(kit)
    priority_root, berth_root = Path(priority_root), Path(berth_root)
    priority = pinned_record(priority_root, priority_pin)
    berth = pinned_record(berth_root, berth_pin)
    delivery = priority["delivery"]
    require(priority["release_approval"] is None and berth["release_approval"] is None
            and berth["fixture_kind"] == "synthetic C# 14 fixture", "unsupported evidence scope")
    versions = priority["toolchain"]
    require(versions.keys() == {"VCToolsVersion", "WindowsSDKVersion"}
            and all(re.fullmatch(r"[0-9.]+", v) for v in versions.values()), "invalid Priority toolchain")
    exact(priority["families"], sorted(cross.FAMILIES), "wrong Priority families")
    require(priority["runtime"] == PACK_VERSION, "wrong Priority runtime")
    hosts = {name: digest(frozen / name) for name in ("priority_plain.exe", "bcl_audit_host.exe")}
    require(len(set(hosts.values())) == 2, "identical comparison hosts")
    exact(priority["comparison"]["executables_sha256"], hosts, "comparison host mismatch")
    bind_origins(delivery, berth)
    # Both independent audits re-read raw outputs and verify the original
    # installation, ZIP members and separately recorded reference inputs.
    _, _, joined = sdk_review.inspect_reports(priority_root, priority_pin, source, kit, fixture)
    verify_berth(berth_root, berth_pin, reference, berth["reference_sha256"], kit, delivery)
    stats = validate_clients(priority, berth)
    group = delivery["consumers"]
    package = group["package"]
    common = {
        "priority": {k: priority[k] for k in ("client_sha256", "fixture_sha256", "runtime_sha256",
                     "entries_sha256", "families", "methods", "rows_per_run", "comparison_inputs_sha256")},
        "comparison_hosts_sha256": hosts, "comparison_observations": joined,
        "comparison_declarations_sha256": priority["comparison"]["artifacts_sha256"]["declarations.csv"],
        "berths": {"kind": berth["fixture_kind"], "reference_sha256": berth["reference_sha256"],
                   "rows": berth["reference"]["rows"], "consumer_sha256": berth["consumer_sha256"]},
        "client_outputs_sha256": stats,
    }
    item = {
        "version": group["version"], "base_commit": package["package_base_commit"],
        "source_inputs_sha256": package["package_inputs_sha256"], "archive_sha256": delivery["archive_sha256"],
        "manifest_sha256": package["package_sha256"], "origins": berth["origins"],
        "sdk_reports_sha256": group["reports_sha256"],
        "priority_report_sha256": priority_pin, "berth_report_sha256": berth_pin,
        "toolchains": {"sdk": group["toolchain"], "priority": versions, "berths": berth["toolchain"]},
        "priority_hosts_sha256": {name: row["exe_sha256"] for name, row in priority["sdk_clients"].items()},
        "berth_hosts_sha256": {name: row["host_sha256"] for name, row in berth["clients"].items()},
    }
    require(digest(priority_root / "summary.json") == priority_pin
            and digest(berth_root / "summary.json") == berth_pin, "report changed during verification")
    return common, item


def combine(verified):
    result = {"scope": "Windows x64 SDK consumer evidence", "release_approval": None,
              "third_party_products": [], "deliveries": []}
    seen = set()
    for common, item in verified:
        stamp = item["archive_sha256"], item["origins"]["install"][sdk_reports.LIBRARY]
        require(stamp not in seen, "duplicate installation and archive")
        seen.add(stamp)
        exact(common, result.setdefault("shared", common),
              "consumer inputs, outputs or comparison observations differ across deliveries")
        result["deliveries"].append(item)
    require(seen, "missing SDK delivery")
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--priority-fixture", type=Path, required=True)
    parser.add_argument("--berth-reference", type=Path, required=True)
    parser.add_argument("--comparison-hosts", type=Path, required=True)
    parser.add_argument("--delivery", nargs=6, action="append", required=True,
                        metavar=("SOURCE", "KIT", "PRIORITY", "PRIORITY_PIN", "BERTH", "BERTH_PIN"))
    parser.add_argument("--expect", type=Path, help="independently retained result for the same ordered kits")
    args = parser.parse_args()
    try:
        report = combine(verify_one(spec, args.priority_fixture, args.berth_reference, args.comparison_hosts)
                         for spec in args.delivery)
        if args.expect:
            expected, _ = sdk_reports.load_record(args.expect)
            exact(expected, report, "saved consumer evidence differs")
    except (*distribution.ERRORS, AttributeError, subprocess.SubprocessError) as error:
        print(f"SDK consumers rejected: {error}", file=sys.stderr)
        return 1
    print(json.dumps(report, indent=2, sort_keys=True))
    return 0


if __name__ == "__main__":
    sys.exit(main())
