"""Strict TASK-052 Language14 check against a trusted Windows x64 Release installation."""

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
sys.path.insert(0, str(HERE.parent))
sys.path.insert(0, str(ROOT / "tools/sdk"))
import local_sdk as sdk
from language_host import verify as matrix


def compile_consumer(args, work, consumer=matrix.HERE / "host.c", *, cpp=False):
    # Do not let a quoted include resolve beside the original source or build tree.
    record = None
    prefix = args.install or args.package
    if args.package:
        record = sdk.validate(args.package.absolute(), args.sha256, work)
    elif (prefix / "manifest.json").exists():
        raise ValueError("use --package and the separately recorded --sha256 for an SDK")
    hashes = {}
    for name in (sdk.HEADER, sdk.LIB):
        target = work / name
        target.parent.mkdir()
        shutil.copyfile(prefix / name, target)
        hashes[name] = matrix.digest(target)
        if record:
            sdk.require(hashes[name] == record["sha256"][name], f"changed SDK file: {name}")
    source = work / ("host.cpp" if cpp else "host.c")
    shutil.copyfile(consumer, source)
    hashes[source.name] = matrix.digest(source)
    language = ["/TP", "/std:c++17", "/EHsc"] if cpp else ["/TC", "/std:c11"]
    flags = ["/nologo", *language, "/MD", "/W4", "/WX", "/utf-8",
             "/Iinclude", source.name, "/Fehost.exe", "/link", "/machine:x64", sdk.LIB]
    env = os.environ.copy()
    for key in ("CL", "_CL_", "LINK", "_LINK_"):
        env.pop(key, None)
    sdk.run(work, "cl", *flags, env=env)
    return {
        "inputs_sha256": hashes, "compiler_flags": flags,
        "package_sha256": args.sha256,
        "package_base_commit": record["base_commit"] if record else None,
        "package_inputs_sha256": record["inputs_sha256"] if record else None,
    }


def host_environment():
    system = os.environ["SystemRoot"]
    return {"SystemRoot": system, "PATH": str(Path(system) / "System32")}


def verify(args):
    toolchain = sdk.toolchain()
    out = args.output.resolve()
    out.mkdir(parents=True)
    reference = args.reference
    if reference is None:
        reference = out / "oracle"
        subprocess.run([sys.executable, "-B", matrix.ORACLE / "verify.py", reference],
                       check=True, timeout=900)
    image = reference / "CSharp14.dll"
    image_hash = matrix.digest(image)
    expected, baseline, tokens = matrix.read_inputs(reference, image_hash)
    with tempfile.TemporaryDirectory(prefix="NCLR-language-") as temp:
        work = Path(temp).resolve()
        sdk.require(not work.is_relative_to(ROOT), "choose TEMP outside the checkout")
        evidence = compile_consumer(args, work)
        isolated = work / "run"
        isolated.mkdir()
        exe = isolated / "host.exe"
        shutil.copyfile(work / "host.exe", exe)
        shutil.copyfile(image, isolated / image.name)
        sdk.require(matrix.digest(isolated / image.name) == image_hash, "assembly changed")
        evidence.update({
            "subject": "NovaCLR installed C ABI v1", "toolchain": toolchain,
            "backend": "interpreter", "verifier_git_head": matrix.revision(),
            "strict": True, "cases": len(expected), "image_sha256": image_hash,
            "host_sha256": matrix.digest(exe), "baseline_sha256": matrix.digest(matrix.BASELINE),
            "reference_sha256": matrix.digest(reference / "reference.json"),
            "cases_sha256": matrix.digest(reference / "cases.tsv"),
        })
        raw = out / "host.tsv"
        with raw.open("xb") as stdout, (out / "host.stderr").open("xb") as stderr:
            subprocess.run([exe, image.name, *expected], cwd=isolated, env=host_environment(),
                           stdout=stdout, stderr=stderr, check=True, timeout=120)
    rows, counts, accepted = matrix.compare(expected, baseline, tokens,
                                             raw.read_text(encoding="utf-8"), strict=True)
    evidence.update(counts=counts, accepted=accepted)
    (out / "matrix.tsv").write_text(rows, encoding="utf-8", newline="\n")
    (out / "summary.json").write_bytes(sdk.encode(evidence))
    print(rows, end="")
    print(f"TASK-052 Language14 strict=True accepted={accepted} {dict(counts)}")
    return 0 if accepted else 1


def add_source_arguments(parser):
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--install", type=Path, help="trusted CMake Release install prefix")
    source.add_argument("--package", type=Path, help="trusted self-built format 3 base SDK")
    parser.add_argument("--sha256", help="independent manifest digest for --package")
    parser.add_argument("--output", required=True, type=Path, help="new report directory")


def check_source_arguments(parser, args):
    if (args.package is None) != (args.sha256 is None):
        parser.error("supply --sha256 only with --package, and always with it")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    add_source_arguments(parser)
    parser.add_argument("--reference", type=Path, help="trusted existing TASK-014 oracle directory")
    args = parser.parse_args()
    check_source_arguments(parser, args)
    try:
        return verify(args)
    except (OSError, RuntimeError, KeyError, ValueError, TypeError, subprocess.SubprocessError) as exc:
        print(f"TASK-052 verification failed: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
