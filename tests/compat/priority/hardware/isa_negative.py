"""Negative controls for direct ISA execution and evidence replay."""
import argparse
from pathlib import Path
import shutil
import tempfile

import isa
import isa_direct as direct
from isa import digest, require


# Each edit preserves the length of a unique string or public key token in
# the pinned image. Several edits refer to real names but invalid overloads.
TOKEN = bytes.fromhex("cc7b13ffcd2ddd51")
MUTATIONS = (
    ("owner", "X86Base", "Pause", b"X86Base\0", b"Avx512F\0"),
    ("method", "AdvSimd", "Abs", b"Abs\0", b"Add\0"),
    ("width", "AdvSimd", "Abs", b"Vector128\x601\0", b"Vector512\x601\0"),
    ("inner", "AdvSimd+Arm64", "Abs", b"Arm64\0", b"Arm65\0"),
    ("space", "X86Base", "Pause", b"System.Runtime.Intrinsics.X86\0", b"System.Runtime.Intrinsics.X87\0"),
    ("assembly", "X86Base", "Pause", b"System.Runtime.Intrinsics\0", b"System.Runtime.IntrinsicX\0"),
    ("identity", "X86Base", "Pause", TOKEN, b"\0" + TOKEN[1:]),
    ("wasm", "PackedSimd", "Abs", b"PackedSimd\0", b"PackedSimx\0"),
)


def variants(directory, rows):
    image = (directory / direct.IMAGE).read_bytes()
    lines = (directory / direct.CASES).read_bytes().splitlines(keepends=True)
    for key, owner, name, old, new in MUTATIONS:
        require(len(old) == len(new) and old != new and image.count(old) == 1, key)
        i = next(i for i, row in enumerate(rows)
                 if row["type"].endswith("." + owner) and row["name"] == name)
        yield key, rows[i], lines[i], image.replace(old, new)


def negative_hosts(directory, output, plain, native):
    rows = direct.checked_input(directory)
    output.mkdir(parents=True)
    hosts = direct.host_digests(plain, native)
    report = {}
    for key, row, line, mutated in variants(directory, rows):
        here = output / key
        here.mkdir()
        dll = here / "Isa.dll"
        dll.write_bytes(mutated)
        cases = here / "cases.tsv"
        cases.write_bytes(line)
        trace = here / "raw.tsv"
        result = {"probe": row["probe"], "dll": digest(dll)}
        for name, exe in (("plain", plain), ("traced", native)):
            command = [exe.resolve(), dll, cases] + ([trace] if name == "traced" else [])
            proc = isa.execute(here, name, command, direct.environment())
            require(proc.returncode == 1 and b"PASS " not in proc.stdout, key)
            require(proc.stdout.splitlines() == [b"NovaCLR priority methods=1 rows=5 exceptions=0"],
                    f"{key} incomplete execution")
            prefix = ("IsaCases::" + row["probe"] + " ").encode()
            errors = [s for s in proc.stderr.splitlines() if s.startswith(prefix)]
            require(len(errors) == len(isa.INPUTS), f"{key} missing rejection")
            for x, error in zip(isa.INPUTS, errors, strict=True):
                expected = ~x
                sentinel = 2147483647 if expected == -2147483648 else -2147483648
                message = f"input={x} expected={expected} actual={sentinel} status=".encode()
                require(error in (prefix + message + b"3", prefix + message + b"5"), key)
            result[name] = digest(here / (name + ".err"))
        require(result["plain"] == result["traced"] and not trace.read_bytes(), key)
        report[key] = result
    require(direct.host_digests(plain, native) == hosts, "changed host")
    (output / "rejections.json").write_bytes(direct.encode({"hosts": hosts, "mutations": report}))
    print("Rejected", len(report), "mutated images in both hosts")


def expect_rejection(label, *args):
    try:
        direct.verify(*args)
    except ValueError:
        return
    raise ValueError("accepted changed evidence " + label)


def negative_evidence(directory, run, plain, native):
    direct.verify(directory, run, plain, native)
    expect_rejection("same host", directory, run, plain, plain)
    expect_rejection("swapped hosts", directory, run, native, plain)
    keys = [*direct.LOCK, "reference.err", "sdk.out"]
    logs = ["summary.json", "trace.tsv", "raw.tsv", "plain.err", "traced.err", "plain.out", "traced.out"]
    with tempfile.TemporaryDirectory(prefix="isa-replay-") as tmp:
        local = Path(tmp)
        target = local / "output"
        paths = []
        for source, destination, names in ((directory, local, keys), (run, target, logs)):
            for name in names:
                file = destination / name
                file.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(source / name, file)
                paths.append(file)
        direct.verify(local, target, plain, native)
        for file in paths:
            saved = file.read_bytes()
            if file.name == "raw.tsv":
                # Adding a sixth trace for one entry cannot replace a missing
                # trace for the next, even if the row count is unchanged.
                lines = saved.splitlines(keepends=True)
                lines[5] = lines[4]
                changed = b"".join(lines)
            elif file.name == "trace.tsv":
                changed = saved.replace(b"\t28\t", b"\t6F\t", 1)
            elif file.name == "summary.json":
                changed = saved.replace(b'"methods": 7258', b'"methods": 7257')
            else:
                changed = saved[:-1] + b"?"
            require(changed != saved, "invalid evidence control")
            file.write_bytes(changed)
            expect_rejection(file.name, local, target, plain, native)
            file.write_bytes(saved)
        direct.verify(local, target, plain, native)
    print("Rejected", len(paths) + 2, "host and artifact substitutions")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("directory", "run", "plain", "native", "output"):
        parser.add_argument("--" + name, type=Path, required=True)
    args = parser.parse_args()
    negative_evidence(args.directory, args.run, args.plain, args.native)
    negative_hosts(args.directory, args.output, args.plain, args.native)


if __name__ == "__main__":
    main()
