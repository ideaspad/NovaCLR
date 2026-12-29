"""TEST-054, Windows x64, MSVC Release Ninja, .NET 10.0.14.

Enable BUILD_TESTING, NOVACLR_COMPAT_TESTS and NOVACLR_AOT_TESTS. Build
compat_aot_test first. In an x64 developer shell run
python -B tests/compat/bcl_audit/core_aot.py --build BUILD --runtime FX --out NEW
FX contains the implementation DLLs. Only NEW receives generated artifacts.
"""
import argparse
from collections import Counter
import csv
from itertools import product
from pathlib import Path
import shutil
import subprocess
import sys


ORACLE = r"""
using System;
using System.Globalization;
using System.IO;
using System.Reflection;
using System.Security.Cryptography;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14") throw new Exception();
var core = typeof(object).Module;
var app = Assembly.LoadFrom(Path.GetFullPath(args[0])).ManifestModule;
foreach (var mod in new[] {core, app})
    Console.Error.WriteLine($"{mod.Name}\t{mod.ModuleVersionId}\t" +
        Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(mod.FullyQualifiedName))));
int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
void Emit(MethodBase method, string group, int expectedTarget = 0) {
    int n = method.GetParameters().Length;
    var il = method.GetMethodBody().GetILAsByteArray();
    int operand = 0;
    if (expectedTarget != 0) {
        // These forwarding methods load their arguments once then call at IL_n.
        operand = BitConverter.ToInt32(il, n + 1);
        var callee = method.Module.ResolveMethod(operand);
        if (il[n] != 0x28 || callee.Module != core || callee.MetadataToken != expectedTarget)
            throw new Exception(group);
        Console.Error.WriteLine($"site\t{method.MetadataToken:X8}\tIL_{n:X4}\t{operand:X8}\t" +
            $"{callee.Module.Name}\t{callee.MetadataToken:X8}\t{callee.DeclaringType}::{callee.Name}");
    }
    Console.Error.WriteLine($"{group}\t{method.Module.Name}\t{method.MetadataToken:X8}\t" +
        $"{method.DeclaringType}::{method.Name}\t" +
        $"{Convert.ToHexString(method.Module.ResolveSignature(method.MetadataToken))}\t{Convert.ToHexString(il)}");
    foreach (int x in n > 0 ? inputs : new[] {0})
    foreach (int y in n > 1 ? inputs : new[] {0}) {
        int value = (int)method.Invoke(null, new object[]{x, y}[..n]);
        Console.WriteLine($"{group} {method.MetadataToken:X8} {operand:X8} {expectedTarget:X8} {n} {x} {y} {value}");
    }
}
foreach (var token in new[] {0x060002EC, 0x06000F76, 0x06000667, 0x06000675, 0x0600068C})
    Emit(core.ResolveMethod(token), token.ToString("X8"));
Emit(core.ResolveMethod(0x060016A7), "060016A7", 0x06000667);
Emit(core.ResolveMethod(0x060016A9), "060016A9", 0x06000675);
Emit(core.ResolveMethod(0x060016AB), "060016AB", 0x0600068C);
var probe = app.GetType("IntrinsicProbe");
Emit(probe.GetMethod("IntPopCount"), "IntPopCount", 0x06001683);
Emit(probe.GetMethod("MathSign"), "MathSign", 0x0600068C);
foreach (var (token, pc) in new[] {(0x06000632, 12), (0x06001683, 1)}) {
    var il = core.ResolveMethod(token).GetMethodBody().GetILAsByteArray();
    if (il[pc] != 0x28) throw new Exception("missing call");
    var target = core.ResolveMethod(BitConverter.ToInt32(il, pc + 1));
    Console.Error.WriteLine($"site\t{token:X8}\tIL_{pc:X4}\t{target.MetadataToken:X8}\t{target.DeclaringType}::{target}");
}
foreach (int token in new[] {0x06000665, 0x0600120D, 0x0600A450, 0x0600063A}) {
    var method = core.ResolveMethod(token);
    Console.Error.WriteLine($"entry\t{token:X8}\t{method.DeclaringType}::{method}\t" +
        Convert.ToHexString(core.ResolveSignature(token)));
}
"""


def capture(out, label, command, status=0, diagnostic=None):
    (out / (label + ".cmd.txt")).write_text(subprocess.list2cmdline(list(map(str, command))), encoding="utf-8")
    result = subprocess.run(command, cwd=out, capture_output=True, timeout=180)
    (out / (label + ".stdout")).write_bytes(result.stdout)
    (out / (label + ".stderr")).write_bytes(result.stderr)
    (out / (label + ".exit")).write_text(str(result.returncode))
    if result.returncode != status or diagnostic and result.stderr.decode().strip() != diagnostic:
        raise ValueError(f"{label} exit {result.returncode}, see {out}")
    return result


def checked_rows(package, output, methods):
    """Reconcile the exported frame receipts, even when output and aggregate totals agree."""
    stream = csv.DictReader(output.decode().splitlines(), delimiter="\t")
    columns = ("mode group root x y observed steps frames aot_hits root_aot child_aot "
               "site operand managed_target intrinsic_id").split()
    if stream.fieldnames != columns:
        raise ValueError("wrong execution header")
    zero = "00000000"
    for row in stream:
        group, mode = row["group"], row["mode"]
        token, operand, target, arity = methods[group]
        pop = group == "IntPopCount"
        child = zero if pop else target
        root_aot = token if mode in ("compiled", "child_interpreted") else zero
        child_aot = child if mode in ("compiled", "root_interpreted") else zero
        expected = {
            "root": token, "operand": operand, "managed_target": child,
            "site": f"IL_{arity:04X}" if operand != zero else "IL_0000",
            "intrinsic_id": "9" if pop else "0", "frames": "1" if child == zero else "2",
            "root_aot": root_aot, "child_aot": child_aot,
            "aot_hits": str((root_aot != zero) + (child_aot != zero)),
        }
        origin = "wrapper" if pop or group == "MathSign" else "original"
        if (package != origin or None in row or int(row["steps"]) <= 0 or
                any(row[k] != v for k, v in expected.items())):
            raise ValueError(f"wrong execution receipt: {group} {mode} {row['x']} {row['y']}")
        yield row


def verify(build_dir, runtime, out):
    cache = (build_dir / "CMakeCache.txt").read_text(encoding="utf-8").splitlines()
    source, = [Path(line.split("=", 1)[1]) for line in cache if line.startswith("CMAKE_HOME_DIRECTORY:")]
    sys.path[:0] = [str(source / "tests/compat/bcl_audit"), str(source / "tools/compat/bcl_audit")]
    from decimal_cases import CORE, INPUTS, PROJECT, digest
    from external_cases import build
    from migration import require
    from paths import attribute
    from scalar_cases import framework

    out.mkdir(parents=True)
    facade, core = framework(runtime)
    app = build_dir / "tests/compat/aot/inputs/oracle/bin/Release/net10.0/Compatibility.dll"
    compiler = build_dir / "tools/aot/novaclr_aotc.exe"
    libs = [build_dir / "tools/aot/novaclr_aot_bridge.lib", build_dir / "novaclr.lib"]
    driver = Path(__file__).resolve()
    host = driver.with_suffix(".cpp")
    inputs = [core, facade, app, compiler, *libs, driver, host, source / "src/aot/bridge.h",
              source / "src/interp/execute.h", source / "src/ir/program.h", source / "src/bcl/net10/integer.h"]
    hashes = {path: digest(path) for path in inputs}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p}\n" for p, h in hashes.items()), encoding="utf-8")
    if (source / ".git").exists() and shutil.which("git"):
        capture(out, "revision", ["git", "-C", source, "rev-parse", "HEAD"])
        capture(out, "changes", ["git", "--no-optional-locks", "-C", source, "status", "--short", "--",
                                 "src", "tools/aot", "tests/compat/aot", "tests/compat/bcl_audit"])
    project = "<OutputType>Exe</OutputType><OutputPath>bin/Release/</OutputPath>" + PROJECT
    oracle = build(out / "oracle", "CoreAotOracle", ORACLE, project)
    reference = capture(out, "reference", ["dotnet", "exec", "--fx-version", "10.0.14", oracle, app])
    identities = reference.stderr.decode().splitlines()[:2]
    require([line.split("\t")[-1].lower() for line in identities] == [CORE, hashes[app]], "oracle image drift")
    values, tokens, arities, methods = {}, {}, {}, {}
    for line in reference.stdout.decode().splitlines():
        group, token, operand, target, arity, x, y, value = line.split()
        method = token, operand, target, int(arity)
        require(methods.setdefault(group, method) == method, "inconsistent oracle call")
        require(tokens.setdefault(group, token) == token, "ambiguous MethodDef")
        key = group, x, y
        require(key not in values and arities.setdefault(group, int(arity)) == int(arity) <= 2,
                "duplicate or invalid input")
        values[key] = value
    roots = sorted(set(tokens) - {"IntPopCount", "MathSign"})
    require(len(roots) == 8 and all(tokens[r] == r for r in roots), "CoreLib MethodDefs")
    vectors = {(g, str(x), str(y)) for g, n in arities.items()
               for x, y in product(INPUTS if n else [0], INPUTS if n == 2 else [0])}
    require(len(values) == 126 and set(values) == vectors, "oracle coverage")

    def generate(label, image, *methods, status=0, diagnostic=None):
        cpp = out / (label + ".cpp")
        capture(out, label, [compiler, image, cpp, "native", *methods], status, diagnostic)
        require(cpp.is_file() == (status == 0), label + " generated file")

    generate("original", core, *roots)
    generate("wrapper", app, tokens["IntPopCount"])
    for label, image, token, offset, cause in [
        ("MathSign", app, tokens["MathSign"], 1, "unsupported MemberRef call"),
        ("PopCount", core, "06001683", 1, "unsupported call signature"),
        ("Abs", core, "06000632", 12, "unsupported call signature"),
    ]:
        generate(label, image, token, status=5, diagnostic=f"method {int(token, 16)} IL offset {offset}: {cause}")
    # Math.Max(double), Double.IsNaN, List<T>.Add and Math.BigMul(uint, uint) fail before IL lowering.
    for token in ("06000665", "0600120D", "0600A450", "0600063A"):
        generate(token, core, token, status=1, diagnostic="missing or unsupported AOT entry")

    capture(out, "compile", ["cl", "/nologo", "/c", "/std:c++17", "/MD", "/O2", "/DNDEBUG", "/EHsc",
                            "/utf-8", "/W4", "/WX", "/I" + str(source / "src"),
                            "/I" + str(source / "docs/contracts"), host, "original.cpp", "wrapper.cpp"])
    results = []
    for name in ("original", "wrapper"):
        exe = out / (name + ".exe")
        capture(out, "link-" + name, ["link", "/nologo", "/INCREMENTAL:NO", "/out:" + str(exe),
                                     "core_aot.obj", name + ".obj", *libs])
        run = capture(out, "run-" + name, [exe, core, facade, app, out / "reference.stdout"])
        results.extend(checked_rows(name, run.stdout, methods))

    expected = set()
    for group, x, y in values:
        modes = ["linked"] if group == "MathSign" else ["compiled", "interpreted"]
        if group in {"060016A7", "060016A9", "060016AB"}:
            modes += ["root_interpreted", "child_interpreted"]
        expected.update((group, x, y, mode) for mode in modes)
    steps, totals, examples = {}, Counter(), {}
    for row in results:
        key = row["group"], row["x"], row["y"]
        mode = row["mode"]
        expected.remove((*key, mode))
        require(row["observed"] == values[key] and steps.setdefault(key, row["steps"]) == row["steps"],
                "wrong value or divergent step count")
        group = "core" if row["group"] in roots else row["group"]
        for field in ("frames", "aot_hits"):
            totals[group, mode, field] += int(row[field])
        totals[group, mode, "rows"] += 1
        totals[group, mode, "intrinsics"] += int(row["intrinsic_id"] != "0")
        if row["x"] == "1" and row["y"] == "0" and row["observed"] == "1":
            if row["root"] == "0600068C":
                examples["AOT" if row["root_aot"] == row["root"] else "INTERPRETER"] = row["root"]
            if row["intrinsic_id"] == "9" and row["root_aot"] == tokens["IntPopCount"]:
                examples["BUILTIN"] = row["root"]
    require(not expected and len(results) == 357, "missing execution")
    require(set(examples) == {"AOT", "INTERPRETER", "BUILTIN"}, "incomplete attribution witnesses")
    # INDEX and UNKNOWN are classifier controls, never additional invocations.
    with (out / "classification.tsv").open("w", encoding="utf-8") as stream:
        stream.write("source\tresult\troot\tclass\n")
        for origin, label in [("AOT", "ORIGINAL"), ("INTERPRETER", "ORIGINAL"), ("BUILTIN", "NATIVE"),
                              ("INDEX", "UNKNOWN"), ("UNKNOWN", "UNKNOWN")]:
            require(attribute(origin, "IL") == label, origin)
            stream.write(f"{origin}\t1\t{examples.get(origin, '-')}\t{label}\n")
    require(all(digest(p) == h for p, h in hashes.items()), "inputs changed during test")
    outputs = [oracle] + [out / (name + ext) for name in ("original", "wrapper") for ext in (".cpp", ".exe")]
    outputs.extend(out / name for name in ("reference.stdout", "reference.stderr",
                                           "run-original.stdout", "run-wrapper.stdout"))
    (out / "artifacts.sha256").write_text("".join(f"{digest(p)}  {p.name}\n" for p in outputs), encoding="utf-8")
    with (out / "summary.tsv").open("w", encoding="utf-8") as stream:
        fields = ("rows", "frames", "aot_hits", "intrinsics")
        stream.write("group\tmode\t" + "\t".join(fields) + "\n")
        for group, mode in sorted({(g, m) for g, m, _ in totals}):
            stream.write("\t".join([group, mode] + [str(totals[group, mode, f]) for f in fields]) + "\n")
    print((out / "summary.tsv").read_text(), end="")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("build", "runtime", "out"):
        parser.add_argument("--" + arg, type=Path, required=True)
    args = parser.parse_args()
    verify(args.build.resolve(), args.runtime.resolve(), args.out.resolve())
