"""Replay trusted language references through separate C11 and C++17 SDK clients.

Use verify_early.py, csharp14/verify.py and orders.py prepare once. Retain
independent SHA256s of early/summary.json, both reference.json files, the
ordinary installation's library and the SDK manifest. These builds can have
different static archives. They must have identical public ABI headers.
Use --recheck with the original report digest to check retained raw outputs
without launching the consumers. Both modes require x64 MSVC for dumpbin.

From an x64 Developer PowerShell, prepare the references outside the checkout.
Use two distinct trusted builds of the priority host (audit and ordinary).

    python -B tests/compat/language_history/early/verify_early.py --native $audit --plain $plain --output $early
    python -B tests/compat/csharp14/verify.py $reference
    python -B tests/compat/typed_sdk/orders.py prepare --output $orders

Retain the preparation hashes separately. The installation may contain only
include/novaclr.h and lib/novaclr.lib. Supply --package with the extracted
format 3 base SDK and --sha256 with the manifest digest from its producer.
Run with a new --output directory, then add --recheck and the printed digest
to the same command to verify that evidence without rerunning the assemblies.
"""

import argparse
from contextlib import nullcontext
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
from types import SimpleNamespace

import orders
import run
from early_wasm import collect
from run import matrix, sdk
from csharp14 import verify as language


CLIENT = run.HERE / "language_client.c"
SDK = "10.0.403"
RUNTIME = "10.0.14"
DOWNGRADES = {
    "2": "CS8022", "3": "CS8023", "4": "CS8024", "5": "CS8025",
    "6": "CS8026", "7": "CS8059", "7.1": "CS8107", "7.2": "CS1738",
}


def pinned_json(path, pin):
    data = path.read_bytes()
    sdk.require(sdk.digest(data) == pin, f"{path.name} digest mismatch")
    return json.loads(data)


def sha256_arg(value):
    if not re.fullmatch(r"[a-fA-F0-9]{64}", value):
        raise argparse.ArgumentTypeError("expected 64 hexadecimal digits")
    return value.lower()


def references(args):
    early = pinned_json(args.early / "summary.json", args.early_sha256)
    sdk.require(early["sdk"] == SDK and early["downgrades"] == DOWNGRADES
                and len(early["hosts"]) == 2
                and all(re.fullmatch("[0-9a-f]{64}", digest) for digest in early["hosts"]),
                "early SDK or downgrade controls differ")
    files, cases = collect(args.early, args.early_sha256)
    sdk.require(len(cases) == 18 and sum(len(names) * 5 for _, names in cases) == 450,
                "incomplete early language matrix")

    current = pinned_json(args.reference / "reference.json", args.reference_sha256)
    sdk.require(current["sdk"] == SDK and current["compiler_ref_pack"] == RUNTIME
                and current["runtime"] == ".NET " + RUNTIME and current["architecture"] == "X64",
                "C# 14 SDK, compiler pack, runtime or architecture differ")
    image = matrix.digest(args.reference / "CSharp14.dll")
    expected, _, tokens = matrix.read_inputs(args.reference, image)
    sdk.require(len(expected) == 17 and list(expected) == list(matrix.rows(
        (args.reference / "cases.tsv").read_text(encoding="utf-8"))), "C# 14 case order")
    language.validate_il(current["methods"])
    controls = current["csharp13"]
    sdk.require(isinstance(controls, dict) and controls.keys() == language.EXPECTED_DIAGNOSTICS.keys()
                and all(codes <= set(controls[name])
                        for name, codes in language.EXPECTED_DIAGNOSTICS.items()),
                "incomplete C# 13 downgrade controls")

    bill = pinned_json(args.orders / "reference.json", args.orders_sha256)
    sdk.require(bill["sdk"] == SDK and bill["runtime"] == RUNTIME
                and bill["source_sha256"] == orders.sources()
                and bill["image_sha256"] == matrix.digest(args.orders / orders.IMAGE)
                and bill["oracle_sha256"] == matrix.digest(args.orders / "oracle.txt"),
                "Orders version, sources, image or oracle differ")
    rows = (args.orders / "oracle.txt").read_text(encoding="ascii").splitlines()
    orders.check_rows(rows)
    modern = [f"Language14\t{name}\t{value}" for name, (value,) in expected.items()]
    samples = []
    for folder, names in cases:
        previous = (args.early / folder / "early.tsv").read_text(encoding="utf-8").splitlines()
        # Use only the Share failure and its repaired batch from the Orders oracle.
        samples.append((folder, [*names, "--", *expected], [rows[5], *previous, *modern, *rows[6:]]))
    inputs = {
        "early_summary_sha256": args.early_sha256, "early_files_sha256": files,
        "reference_sha256": args.reference_sha256, "language14_sha256": image,
        "language14_cases_sha256": matrix.digest(args.reference / "cases.tsv"),
        "language14_tokens": tokens, "orders_reference_sha256": args.orders_sha256,
        "orders_image_sha256": bill["image_sha256"], "sdk": SDK, "runtime": RUNTIME,
    }
    return inputs, samples


def provenance(args):
    sdk.require(not (args.install / "manifest.json").exists(), "expected an ordinary installation")
    sdk.require(matrix.digest(args.install / sdk.LIB) == args.library_sha256, "installed library")
    header = matrix.digest(run.ROOT / "docs/contracts/novaclr.h")
    sdk.require(matrix.digest(args.install / sdk.HEADER) == header, "installed ABI header")
    record = sdk.validate(args.package, args.sha256, args.output)
    sdk.require(record["fixture_sdk"] == SDK and record["sha256"][sdk.HEADER] == header,
                "SDK compiler version or ABI header")
    return {
        "client_sha256": matrix.digest(CLIENT), "driver_sha256": matrix.digest(Path(__file__)),
        "compiler_driver_sha256": matrix.digest(Path(run.__file__)),
        "header_sha256": header, "install_library_sha256": args.library_sha256,
        "manifest_sha256": args.sha256, "package_library_sha256": record["sha256"][sdk.LIB],
        "package_version": record["version"], "package_base_commit": record["base_commit"],
        "package_inputs_sha256": record["inputs_sha256"], "toolchain": sdk.toolchain(),
    }


def build(args, source, cpp, target, metadata):
    target.mkdir()
    options = SimpleNamespace(install=args.install if source == "install" else None,
                              package=args.package if source == "package" else None,
                              sha256=args.sha256 if source == "package" else None)
    with tempfile.TemporaryDirectory(dir=target) as temp:
        folder = Path(temp)
        evidence = run.compile_consumer(options, folder, CLIENT, cpp=cpp)
        expected = {
            "host.cpp" if cpp else "host.c": metadata["client_sha256"],
            sdk.LIB: metadata[source + "_library_sha256"], sdk.HEADER: metadata["header_sha256"],
        }
        sdk.require(evidence["inputs_sha256"] == expected, f"{target}: unexpected link inputs")
        shutil.copyfile(folder / "host.exe", target / "host.exe")


def check_copies(work, pins):
    sdk.require({file.name for file in work.iterdir()} == pins.keys(), "unexpected client files")
    for name, digest in pins.items():
        sdk.require(matrix.digest(work / name) == digest, f"changed copy of {name}")


def execute(args, work, exe_pin, destination, folder, names, inputs):
    destination.mkdir(parents=True)
    # Each process starts fresh. Replace only the varying DLL between launches.
    earlier = folder / "Earlier.dll"
    shutil.copyfile(args.early / earlier, work / earlier.name)
    pins = {"host.exe": exe_pin, earlier.name: inputs["early_files_sha256"][earlier.as_posix()],
            "CSharp14.dll": inputs["language14_sha256"], orders.IMAGE: inputs["orders_image_sha256"]}
    check_copies(work, pins)
    with (destination / "stdout.tsv").open("xb") as out, (destination / "stderr.txt").open("xb") as err:
        result = subprocess.run([work / "host.exe", *names], cwd=work, env=run.host_environment(),
                                stdout=out, stderr=err, timeout=120)
    sdk.require(result.returncode == 0, f"{destination}: host exited {result.returncode}")
    check_copies(work, pins)


def observed(data):
    lines = data.decode("ascii").splitlines()
    sdk.require(lines, "missing host diagnostic")
    rows = re.findall(r"\brow=\d+\b", lines[0])
    errors = re.findall(r"\bSystem\.\w+Exception\b", lines[0])
    sdk.require(len(rows) == len(errors) == 1 and "[Orders.dll!Shop.Invoice.Share]" in lines[0]
                and re.search(r"\bIL_[0-9A-F]{4,8}\b", lines[0]), "invalid Share diagnostic")
    return [rows[0] + " " + errors[0], *lines[1:]]


def client(args, source, cpp, metadata, inputs, samples):
    label = source + ("-cpp17" if cpp else "-c11")
    target = args.output / label
    if not args.recheck:
        build(args, source, cpp, target, metadata)
    exe = target / "host.exe"
    exe_pin = matrix.digest(exe)
    imports = sdk.host_imports(target)
    outputs = {}
    scratch = nullcontext() if args.recheck else tempfile.TemporaryDirectory(dir=target)
    with scratch as temp:
        if not args.recheck:
            for path in (exe, args.reference / "CSharp14.dll", args.orders / orders.IMAGE):
                shutil.copyfile(path, Path(temp) / path.name)
        for folder, names, expected in samples:
            destination = target / folder
            if not args.recheck:
                execute(args, Path(temp), exe_pin, destination, folder, names, inputs)
            data = (destination / "stdout.tsv").read_bytes()
            sdk.require(not (destination / "stderr.txt").read_bytes(), f"{destination}: host stderr")
            sdk.require(observed(data) == expected, f"{destination}: unexpected rows")
            outputs[folder.as_posix()] = sdk.digest(data)
    sdk.require(matrix.digest(exe) == exe_pin, f"{label}: client changed")
    print(label, "matched", len(outputs), "assembly combinations", flush=True)
    return label, {"host_sha256": exe_pin, "imports": imports, "outputs_sha256": outputs,
                   "library_sha256": metadata[source + "_library_sha256"]}


def verify(args):
    for root in (run.ROOT, args.early, args.reference, args.orders, args.install, args.package):
        sdk.require(not args.output.is_relative_to(root), f"choose an output directory outside {root}")
    summary = args.output / "summary.json"
    if args.recheck:
        pinned_json(summary, args.recheck)
    else:
        args.output.mkdir(parents=True)
    inputs, samples = references(args)
    metadata = provenance(args)
    hosts = {}
    for source in ("install", "package"):
        for cpp in (False, True):
            label, evidence = client(args, source, cpp, metadata, inputs, samples)
            hosts[label] = evidence
            sdk.require(evidence["outputs_sha256"] == hosts["install-c11"]["outputs_sha256"],
                        f"{label}: raw output differs between clients")
    sdk.require(provenance(args) == metadata and references(args) == (inputs, samples),
                "inputs changed during verification")
    report = sdk.encode({"subject": "NovaCLR Windows x64 C ABI v1", "backend": "interpreter",
                         "inputs": inputs, "build": metadata, "hosts": hosts, "accepted": True})
    if args.recheck:
        sdk.require(sdk.digest(report) == args.recheck and summary.read_bytes() == report,
                    "retained report differs from inputs and raw evidence")
    else:
        with summary.open("xb") as output:
            output.write(report)
    print("summary.json SHA256", sdk.digest(report))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for name in ("early", "reference", "orders", "install", "package", "output"):
        parser.add_argument("--" + name, type=lambda s: Path(s).resolve(), required=True)
    pins = {"early-sha256": "early/summary.json", "reference-sha256": "reference/reference.json",
            "orders-sha256": "orders/reference.json", "library-sha256": "install/lib/novaclr.lib",
            "sha256": "package/manifest.json"}
    for name, path in pins.items():
        parser.add_argument("--" + name, type=sha256_arg, required=True,
                            help=f"independent SHA256 for {path}")
    parser.add_argument("--recheck", type=sha256_arg, help="verify an existing report with this SHA256")
    args = parser.parse_args()
    try:
        verify(args)
    except (OSError, ValueError, TypeError, KeyError, IndexError, RuntimeError,
            subprocess.SubprocessError) as exc:
        print(f"Language client verification failed: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
