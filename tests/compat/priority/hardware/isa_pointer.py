"""TASK-034 independent, acceleration-disabled pointer-overload checks."""
import argparse
import csv
import hashlib
from pathlib import Path
import re

import catalog
import isa
import isa_direct
from isa import digest, require

COUNT = 1756
WORKLIST = "28973ade0234e254a6a7254fa3d5027ecf0bbf65c6aeb7b89e056da4109f5882"
CONTRACT = "08b21a119faf14f61fcbc949ead4962bfbed4088b3eb8502700d24734b3ecdac"
TABLE = catalog.OUTPUT.with_name("isa_pointer_catalog.inc")


def inventory(path):
    require(digest(path) == WORKLIST, "expected partition28/other.csv")
    with path.open(encoding="utf-8", newline="") as stream:
        rows = [r for r in csv.DictReader(stream) if r["kind"] == "method"
                and r["type"].startswith(catalog.OWNERS) and "*" in r["signature"]]
    keys = []
    for r in rows:
        require(r["assembly_identity"] == catalog.ASSEMBLY and r["task"] == "TASK-034"
                and r["scope"] == "public", r)
        keys.append((r["type"], r["name"], r["signature"]))
    keys.sort()
    require(len(set(keys)) == len(rows) == COUNT, "member count")
    require(hashlib.sha256("".join("\t".join(key) + "\n" for key in keys).encode("ascii"))
            .hexdigest() == CONTRACT, "declaration digest")
    return rows, keys


def gather(row):
    return row["type"] == "System.Runtime.Intrinsics.X86.Avx2" and row["name"].startswith("Gather")


def emit(directory, rows):
    owners = sorted({row["type"].replace("+", ".") for row in rows})
    lines = ["#pragma warning disable SYSLIB5003, SYSLIB5004, SYSLIB0055",
             "using System;", "using System.Linq;", "using System.Reflection;"]
    lines += [f'if ({name}.IsSupported) throw new InvalidOperationException("{name}");'
              for name in owners]
    lines += [isa.RUN, "public static unsafe class IsaCases", "{"]
    for i, row in enumerate(rows):
        name = row["type"].replace("+", ".") + "." + row["name"]
        result, params = catalog.split_signature(row["signature"])
        require("*" not in result and sum(t.endswith("*") for t in params) == 1, row)
        args = []
        for param in params:
            kind = re.sub(r"valuetype \[[\w.]+\]|\x60\d+", "", param)
            require(re.fullmatch(r"[\w.,<>]+|\w+\*", kind), kind)
            args.append("default(" + ("void*" if kind == "Void*" else kind) + ")")
        if gather(row):
            require(params[-1] == "Byte", row)
            args[-1] = "unchecked((byte)x)"
        call = name + "(" + ", ".join(args) + ")"
        lines += [f"    public static int M{i:04d}(int x)", "    {",
                  "        try { " + call + "; return x; }",
                  "        catch (PlatformNotSupportedException) { return ~x; }",
                  "        catch (ArgumentOutOfRangeException) { return x ^ 555; }", "    }"]
    lines += ["}", ""]
    project = isa.PROJECT.replace("</PropertyGroup>", "  <AllowUnsafeBlocks>true</AllowUnsafeBlocks>\n  </PropertyGroup>")
    (directory / "Program.cs").write_bytes("\n".join(lines).encode("ascii"))
    (directory / "Isa.csproj").write_bytes(project.encode("ascii"))


def reference(directory, rows):
    directory.mkdir(parents=True)
    emit(directory, rows)
    env = isa_direct.environment()
    sdk = isa.execute(directory, "sdk", ["dotnet", "--version"], env)
    require(sdk.returncode == 0 and sdk.stdout.strip().decode() == isa_direct.SDK, "SDK")
    cmd = ["dotnet", "build", "Isa.csproj", "-c", "Release", "-m:1", "-p:NuGetAudit=false", "--nologo"]
    require(isa.execute(directory, "build", cmd, env).returncode == 0, "build.out")
    image = directory / "bin/Release/net10.0/Isa.dll"
    isa.verify_calls(directory, image, rows, env)
    require(digest(directory / isa_direct.IMAGE) == digest(image), "inspected image mismatch")
    ref = isa.execute(directory, "reference", ["dotnet", "--fx-version", isa_direct.VERSION, image],
                      dict(env, DOTNET_EnableHWIntrinsic="0"))
    require(ref.returncode == 0 and not ref.stderr, "reference.err")
    for i, (row, line) in enumerate(zip(rows, ref.stdout.decode("ascii").splitlines(), strict=True)):
        probe = f"M{i:04d}"
        values = [x ^ 555 if gather(row) and x & 255 not in (1, 2, 4, 8) else ~x for x in isa.INPUTS]
        require(line.split("\t") == ["IsaCases", probe, *map(str, values)], probe)
        row["probe"] = probe
    with (directory / "members.csv").open("x", encoding="utf-8", newline="") as output:
        writer = csv.DictWriter(output, fieldnames=list(rows[0]), lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)

def reject_nonzero(directory, row, plain, native):
    # Change only the proven null pointer of the first call. This image is
    # never passed to the reference runtime or used for coverage.
    image = (directory / isa_direct.IMAGE).read_bytes()
    token = int(row["member_ref"], 16).to_bytes(4, "little")
    start = bytes.fromhex("16 e0 28") + token
    require(image.count(start) == 1 and not gather(row), "expected unique ldc.i4.0 conv.u call")
    here = directory / "reject"
    here.mkdir()
    dll, cases, trace = here / "Isa.dll", here / "cases.tsv", here / "raw.tsv"
    dll.write_bytes(image.replace(start, b"\x17" + start[1:]))
    cases.write_bytes((directory / isa_direct.CASES).read_bytes().splitlines(keepends=True)[0])
    for label, host in (("plain", plain), ("traced", native)):
        cmd = [host, dll, cases] + ([trace] if label == "traced" else [])
        result = isa.execute(here, label, cmd, isa_direct.environment())
        require(result.returncode == 1 and b"PASS " not in result.stdout, label)
        errors = [line for line in result.stderr.splitlines() if line.startswith(b"IsaCases::")]
        for x, line in zip(isa.INPUTS, errors, strict=True):
            sentinel = 2147483647 if ~x == -2147483648 else -2147483648
            expected = f"IsaCases::{row['probe']} input={x} expected={~x} actual={sentinel} status=5"
            require(line == expected.encode(), line)
        require(result.stderr.count(b"expected null native ISA pointer") == len(isa.INPUTS), label)
    require(not trace.read_bytes(), "unexpected execution of a rejected instruction")


def collect(directory, rows, plain, native):
    run = directory / "run"
    run.mkdir()
    hosts = isa_direct.host_digests(plain, native)
    for label, host in (("plain", plain), ("traced", native)):
        cmd = [host, directory / isa_direct.IMAGE, directory / isa_direct.CASES]
        if label == "traced":
            cmd.append(run / "raw.tsv")
        result = isa.execute(run, label, cmd, isa_direct.environment())
        require(result.returncode == 0 and not result.stderr, label + ".err")
        require(result.stdout.decode("ascii").splitlines() == isa_direct.output(rows), label)
    reject_nonzero(directory, rows[0], plain, native)
    require(isa_direct.host_digests(plain, native) == hosts, "host changed")
    require((run / "plain.out").read_bytes() == (run / "traced.out").read_bytes(), "host disagreement")
    (run / "trace.tsv").write_bytes(isa_direct.check_raw(run, rows))
    files = ["calls.out", "members.csv", "reference.out", "priority/Isa.dll", "run/raw.tsv",
             "run/trace.tsv", "run/plain.out", "run/traced.out", "reject/Isa.dll",
             "reject/plain.err", "reject/traced.err", "reject/raw.tsv"]
    report = {"worklist": WORKLIST, "methods": len(rows), "inputs": len(rows) * len(isa.INPUTS),
              "sdk": isa_direct.SDK, "reference": isa_direct.VERSION, "DOTNET_EnableHWIntrinsic": "0",
              "hosts": hosts, "files": {f: digest(directory / f) for f in files},
              "gather_methods": sum(map(gather, rows))}
    (run / "summary.json").write_bytes(isa_direct.encode(report))
    print(isa_direct.encode(report).decode())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--members", type=Path, required=True)
    parser.add_argument("--directory", type=Path, required=True)
    parser.add_argument("--plain", type=Path)
    parser.add_argument("--native", type=Path)
    parser.add_argument("--write", action="store_true", help="regenerate the C++ pointer catalog")
    args = parser.parse_args()
    if bool(args.plain) != bool(args.native):
        parser.error("provide both --plain and --native")
    rows, keys = inventory(args.members)
    directory = args.directory.resolve()
    reference(directory, rows)
    table = catalog.render(keys).replace(catalog.CONTRACT.encode(), CONTRACT.encode())
    table = table.replace(b"/catalog.py", b"/isa_pointer.py")
    if args.write:
        TABLE.write_bytes(table)
    require(TABLE.read_bytes().replace(b"\r\n", b"\n") == table, "pointer catalog drift")
    if args.plain:
        collect(directory, rows, args.plain.resolve(), args.native.resolve())
    else:
        print("Reference and catalog only. NovaCLR was not executed.")


if __name__ == "__main__":
    main()
