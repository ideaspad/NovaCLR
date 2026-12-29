"""Check the nine direct Decimal operators against .NET 10.0.14."""
import argparse
import hashlib
from pathlib import Path
import runpy
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
run = runpy.run_path(str(HERE.parent / "verify.py"))["run"]
NAMES = ("FromByte", "FromChar", "FromInt16", "FromInt64", "FromSByte",
         "FromUInt16", "FromUInt32", "FromUInt64", "UnaryPlus")
ENTRIES = [f"DecimalOperatorRefs::{name}" for name in NAMES]


def check_trace(work):
    expected = []
    targets = []
    for i, caller in enumerate(ENTRIES, 1):
        method = f"{0x06000000 + i:08X}"
        offset = 6 if i == 9 else 2
        target = f"{caller}\tIL_{offset:04X}\t28\t{0x0A000002 + i:08X}\t{caller}\t{method}"
        support = f"{caller}\tIL_{offset + 5:04X}\t28\t0A000001\t{caller}\t{method}"
        ctor = [f"{caller}\tIL_0001\t73\t0A000002\t{caller}\t{method}"] if i == 9 else []
        targets.append(target)
        expected.extend((ctor + [target, support]) * 5)
    sites = (work / "sites.tsv").read_text(encoding="ascii").splitlines()
    raw = (work / "raw.tsv").read_text(encoding="ascii").splitlines()
    if sites != targets or raw != expected:
        raise ValueError("decimal operator or auxiliary call trace changed")
    with (work / "target.tsv").open("x", encoding="ascii", newline="\n") as stream:
        print(*(row for row in raw if row in sites), sep="\n", file=stream)
    print("DecimalOperatorRefs raw=95 targets=45 declarations=9")


def dependencies(work):
    directory = Path((work / "runtime.txt").read_text(encoding="utf-8"))
    manifest = HERE.parents[3] / "docs/evidence/bcl-phase3/inputs.sha256"
    locked = dict(line.split("  ", 1)[::-1] for line in manifest.read_text().splitlines())
    images = [directory / leaf for leaf in ("System.Runtime.dll", "System.Private.CoreLib.dll")]
    for image in images:
        if hashlib.sha256(image.read_bytes()).hexdigest() != locked["runtime/" + image.name]:
            raise ValueError(f"expected .NET 10.0.14 implementation image for {image.name}")
    return images


def loads(images):
    return [arg for image in images for arg in ("--load", image)]


def check_refusal(work, plain, traced, audit, images):
    # Omit UnaryPlus: it has a separately supported route and is a positive
    # control. Only the eight implicit operators require the linked images.
    rows = (work / "cases.tsv").read_text(encoding="ascii").splitlines()[:-1]
    (work / "implicit.tsv").write_text("".join(row + "\n" for row in rows), encoding="ascii")
    expected = []
    for row in rows:
        owner, method, *values = row.split("\t")
        for x, wanted in zip((0, 1, -1, -2147483648, 2147483647), map(int, values), strict=True):
            sentinel = 2147483647 if wanted == -2147483648 else -2147483648
            expected.append(f"{owner}::{method} input={x} expected={wanted} actual={sentinel} status=5")
    caller = "DecimalOperatorRefs.dll"
    original = (work / caller).read_bytes()
    key = bytes.fromhex("b03f5f7f11d50a3a")
    if original.count(key) != 1:
        raise ValueError("ambiguous System.Runtime AssemblyRef")
    wrong = "mismatched.dll"
    (work / wrong).write_bytes(original.replace(key, key[:-1] + b"\x3b"))
    for label, deps, image in (("absent", [], caller), ("no-core", images[:1], caller),
                               ("no-facade", images[1:], caller), ("mismatch", images, wrong)):
        hosts = [(plain, ()), (traced, (label + ".raw.tsv",))]
        if audit:
            hosts.append((audit, (label + ".dispatch.tsv", label + ".managed.tsv")))
        for host, names in hosts:
            result = subprocess.run([host, *loads(deps), image, "implicit.tsv", *names], cwd=work,
                                    capture_output=True, timeout=120)
            log = result.stderr.decode("utf-8").splitlines()
            if (result.returncode != 1 or result.stdout.decode("utf-8").splitlines() !=
                    ["NovaCLR priority methods=8 rows=40 exceptions=0"] or
                    [line for line in log if " input=" in line] != expected or
                    any("sentinel overwritten" in line for line in log) or
                    any((work / path).stat().st_size for path in names)):
                raise ValueError(f"{host} failed {label} rejection, entry or sentinel check")
    print("DecimalOperatorRefs refusal=4x40 no executed calls")


def check_audit(work, client):
    # The runtime's implementation operators and their actual newobj operands
    # are collected by reflection before either NovaCLR host is invoked.
    rows = (work / "frames.tsv").read_text(encoding="ascii").splitlines()
    routes = [row.split("\t") for row in rows]
    if [row[0] for row in routes] != ENTRIES[:-1]:
        raise ValueError("incomplete reference operator bodies")
    core = hashlib.sha256(dependencies(work)[1].read_bytes()).hexdigest()
    dispatch = (work / "dispatch.tsv").read_text(encoding="ascii").splitlines()
    raw = (work / "raw.tsv").read_text(encoding="ascii").splitlines()
    if dispatch[::2] != raw or len(dispatch) != 2 * len(raw):
        raise ValueError("audit host saw different physical call sites")
    expected, events = [], []
    for line in raw:
        caller, il, opcode, token, _, method = line.split("\t")
        index = ENTRIES.index(caller)
        if token == "0A000001":
            target, family, op = caller, "100C7", "00000009"
        elif token == "0A000002":
            target, family, op = caller, "100C7", "00000000"
        elif index == 8:
            target, family, op = caller, "100C7", "00000014"
        else:
            _, op, at, ctor = routes[index]
            target, family = "System.Decimal::op_Implicit", "20000"
            root = [caller, client, method, il, token, core, op, target]
            nested = [caller, core, op, at, ctor, core, ctor, "System.Decimal::.ctor"]
            for edge, event in ((root, "enter"), (nested, "enter"), (nested, "return"), (root, "return")):
                events.append("\t".join([*edge, event]))
        expected.append("\t".join([target, il, family, op, caller, method]))
    if dispatch[1::2] != expected or (work / "managed.tsv").read_text(encoding="ascii").splitlines() != events:
        raise ValueError("operator, constructor or observer route changed")
    print(f"DecimalOperatorRefs original=40 nested=40 managed={len(events)} native=55")


def verify(work, traced, plain, audit=None):
    run(work, "dotnet", "build", HERE / "Oracle.csproj", "--artifacts-path", work,
        "-c", "Release", "--nologo", "-m:1", "-p:NuGetAudit=false")
    version, = run(work, "dotnet", "--fx-version", "10.0.14", work / "bin/Oracle/release/Oracle.dll")
    if version != "10.0.14 9":
        raise ValueError(version)
    images = dependencies(work)
    files = [work / name for name in ("DecimalOperatorRefs.dll", "cases.tsv", "sites.tsv", "frames.tsv", "runtime.txt")]
    before = [path.read_bytes() for path in files]
    print("DecimalOperatorRefs.dll SHA256", hashlib.sha256(before[0]).hexdigest())
    expected = [f"PASS {entry} 5" for entry in ENTRIES]
    expected.append("NovaCLR priority methods=9 rows=45 exceptions=0")
    hosts = [(plain, images, []), (traced, reversed(images), ["raw.tsv"])]
    if audit:
        hosts.append((audit, images, ["dispatch.tsv", "managed.tsv"]))
    for host, deps, options in hosts:
        if run(work, host, *loads(deps), "DecimalOperatorRefs.dll", "cases.tsv", *options) != expected:
            raise ValueError(f"incomplete decimal host output from {host}")
    check_refusal(work, plain, traced, audit, images)
    if before != [path.read_bytes() for path in files]:
        raise ValueError("reference inputs changed")
    print(expected[-1])
    check_trace(work)
    if audit:
        check_audit(work, hashlib.sha256(before[0]).hexdigest())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--audit", type=Path, help="Optional independent bcl_audit_host for managed events")
    parser.add_argument("--output", type=Path, help="Fresh directory for reference and traces")
    args = parser.parse_args()
    native, plain = (host.resolve(strict=True) for host in (args.native, args.plain))
    if native.samefile(plain):
        parser.error("use separate traced and plain hosts")
    audit = args.audit.resolve(strict=True) if args.audit else None
    if audit and any(audit.samefile(path) for path in (plain, native)):
        parser.error("the audit host must be independent of traced and plain hosts")
    if args.output:
        directory = args.output.resolve()
        directory.mkdir(parents=True)
        verify(directory, native, plain, audit)
    else:
        with tempfile.TemporaryDirectory(prefix="nclr-decimal-operator-refs-") as directory:
            verify(Path(directory), native, plain, audit)
