"""Replay 25 runtime extension suites from a Windows x64 Ninja Release build.

Use an x64 MSVC developer shell, Python 3.11+, SDK 10.0.403 and the matching
10.0.14 runtime/reference pack. For AOT also install Node, the Wasm toolchain
and a .NET x86 10.0.14 host. Example from the checkout root:

python -B tests/compat/verify_runtime_extensions.py --build BUILD --runtime FX --out NEW --dotnet32 X86_EXE

FX is the shared/Microsoft.NETCore.App/10.0.14 directory under dotnet.exe.
Each group tests this build against fresh references. Historical build
comparisons and neighboring regression suites are separate.
"""
import argparse
from collections import Counter
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import traceback


ROOT = Path(__file__).resolve().parents[2]
COMPAT = ROOT / "tests/compat"
AUDIT = COMPAT / "bcl_audit"
PATCH = "10.0.14"
SDK = "10.0.403"
CORE_DIGEST = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28"
GROUPS = {
    "v01": ("enum_format", "sequence", "time_only_format"),
    "v02": ("field_reflection", "string_ops_route", "version"),
    "v03": ("binary_io", "csharp14_matrix", "lazy_linked"),
    "v04": ("priority_queue_linked", "operating_system", "bit_array_linked"),
    "v05": ("hash_code", "delegate_variance", "cross_assembly_eh"),
    "v06": ("date_time_offset_format", "sorted_list_migration", "convert_base64"),
    "v07": ("md_struct_arrays", "encoding_wide", "time_span_text"),
    "v08": ("sha_hash_il", "hmac_hash_il"),
    "aot": ("static_graph", "byref_graph"),
}
HOSTS = ("priority_plain.exe", "bcl_audit_host.exe", "compat_priority.exe")


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


class Replay:
    def __init__(self, args):
        self.fx = args.runtime.resolve()
        self.dotnet = self.fx.parents[2]
        self.build = args.build.resolve()
        self.lib = self.build / "novaclr.lib"
        self.x86 = args.dotnet32.resolve() if args.dotnet32 else None
        self.out = args.out.resolve()
        self.dry = args.dry_run
        self.hosts = self.out / "hosts"
        self.plain, self.audit, self.trace = (self.hosts / name for name in HOSTS)
        self.env = os.environ.copy()
        self.env.pop("PYTHONOPTIMIZE", None)
        self.env.update(PATH=str(self.dotnet) + os.pathsep + self.env["PATH"],
                        PYTHONPATH=os.pathsep.join(map(str, (AUDIT, ROOT / "tools/compat/bcl_audit",
                                                             ROOT / "tools/compat/coverage"))),
                        PYTHONUTF8="1", PYTHONDONTWRITEBYTECODE="1", TEMP=str(self.out), TMP=str(self.out),
                        TMPDIR=str(self.out), DOTNET_CLI_HOME=str(self.out), DOTNET_NOLOGO="1",
                        DOTNET_CLI_TELEMETRY_OPTOUT="1", DOTNET_CLI_USE_MSBUILD_SERVER="0",
                        MSBUILDDISABLENODEREUSE="1", EMCC_CORES="1", BINARYEN_CORES="1")
        self.core = self.fx / "System.Private.CoreLib.dll"
        self.facade = self.fx / "System.Runtime.dll"

    def prepare(self, groups):
        if digest(self.core) != CORE_DIGEST:
            raise ValueError("Expected the Windows x64 .NET 10.0.14 CoreLib")
        inputs = [self.core, self.facade, self.lib, ROOT / "docs/contracts/novaclr.h", self.dotnet / "dotnet.exe",
                  self.dotnet / "sdk" / SDK / "Roslyn/bincore/csc.dll",
                  self.dotnet / "packs/Microsoft.NETCore.App.Ref" / PATCH / "ref/net10.0/System.Runtime.dll"]
        if "aot" in groups:
            inputs.extend([self.x86, self.build / "tools/aot/novaclr_aotc.exe",
                           self.build / "tools/aot/novaclr_aot_bridge.lib"])
            if not shutil.which("node.exe"):
                raise FileNotFoundError("Node.js is required for Wasm32")
        if any(group != "aot" for group in groups):
            self.hosts.mkdir()
            for name in HOSTS:
                src = self.build / "tests/compat/priority" / name
                shutil.copyfile(src, self.hosts / name)
                inputs.append(src)
        if not shutil.which("cl.exe") or os.getenv("VSCMD_ARG_TGT_ARCH", "x64").lower() != "x64":
            raise RuntimeError("Use an x64 MSVC developer shell")
        (self.out / "global.json").write_text(json.dumps({"sdk": {"version": SDK, "rollForward": "disable"}}),
                                               encoding="ascii")
        (self.out / "inputs.json").write_text(json.dumps({str(p): digest(p) for p in inputs}, indent=2),
                                               encoding="utf-8")

    def run(self, label, *args, markers=()):
        command = subprocess.list2cmdline(args)
        print(command if self.dry else f"Running {label}", flush=True)
        if self.dry:
            return
        path = self.out / (label + ".log")
        with path.open("xb") as stream:
            stream.write((command + "\n").encode("utf-8"))
            stream.flush()
            subprocess.run(args, cwd=self.out, env=self.env, timeout=1800, stdout=stream,
                           stderr=subprocess.STDOUT, check=True)
        if markers:
            text = path.read_text(encoding="utf-8", errors="replace")
            for marker in markers:
                if marker not in text:
                    raise RuntimeError(f"Missing {marker!r} in {path}")

    def script(self, label, path, *args, markers=()):
        self.run(label, sys.executable, "-B", "-u", path, *args, markers=markers)

    def probe(self, source):
        src = COMPAT / source if "/" in source else AUDIT / source
        flags = ["/std:c++17", "/EHsc"] if src.suffix == ".cpp" else ["/std:c11"]
        if self.dry or "_CRT_SECURE_NO_WARNINGS" not in src.read_text(encoding="utf-8"):
            flags.append("/D_CRT_SECURE_NO_WARNINGS")
        exe = self.hosts / (src.stem + ".exe")
        self.run("compile-" + src.stem, "cl.exe", "/nologo", "/W4", "/WX", "/utf-8", "/MD", "/O2",
                 "/DNDEBUG", *flags, f"/I{ROOT / 'docs/contracts'}", f"/I{ROOT / 'src'}",
                 f"/Fe{exe}", src, "/link", self.lib, "bcrypt.lib", "/WX", "/INCREMENTAL:NO")
        return exe

    def bcl(self, name, *options, runtime=True, markers=()):
        out = self.out / name
        fx = ["--runtime", self.fx] if runtime else []
        self.script(name, AUDIT / (name + ".py"), "--hosts", self.hosts, "--out", out,
                    *fx, *options, markers=markers)
        return out

    def aot(self, name):
        out = self.out / name
        self.script(name, ROOT / "tests/aot/resolver" / (name + ".py"), ROOT, self.build / "tools/aot",
                    self.lib, out, "--wasm", "--dotnet32", self.x86, "--packs", self.dotnet / "packs")
        if not self.dry:
            for mode in ("all", "mixed", "none"):
                for ext in ("exe", "wasm", "wat"):
                    artifact = out / f"{name.removesuffix('_graph')}-{mode}.{ext}"
                    if not artifact.stat().st_size:
                        raise ValueError(f"Empty AOT artifact {artifact}")

    def suite(self, name):
        priority = COMPAT / "priority" / name / "verify.py"
        out = self.out / name
        if name in GROUPS["aot"]:
            self.aot(name)
        elif name == "sequence":
            contains = self.bcl("sequence_contains")
            skip_take = self.bcl("sequence_skip_take")
            dll = Path("main/caller/bin/Release/net10.0")
            self.run(name, self.probe("sequence_recovery.c"), self.fx, contains / dll / "SequenceContains.dll",
                     skip_take / dll / "SequenceSkipTake.dll", contains / "tampered_linq/System.Linq.dll")
        elif name == "field_reflection":
            self.script(name, priority, "--native", self.plain, "--audit", self.audit)
        elif name == "string_ops_route":
            self.bcl(name, runtime=False)
            methods = ("SplitCharNone", "JoinStringOverloads", "ConcatCharSpans", "SplitExceptions", "JoinExceptions")
            values = [f"<{method}>" for method in methods]
            if not self.dry:
                lines = (out / "StringOpsRoute.oracle.tsv").read_text(encoding="utf-8").splitlines()
                oracle = {row[1]: str(int(row[2])) for row in (line.split("\t") for line in lines)}
                values = [oracle[method] for method in methods]
            self.run("string_ops_recovery", self.probe("string_ops_recovery.c"), out / "StringOpsRoute.dll",
                     self.facade, self.core, out / "tampered_split/System.Private.CoreLib.dll", *values)
        elif name == "version":
            self.bcl("version_linked")
            self.bcl("version_objects")
        elif name == "binary_io":
            self.script(name, priority, "--plain", self.plain, "--audit", self.audit, "--runtime", self.fx,
                        "--keep", out, markers=("VERIFY_BINARY_IO PASS", "migrated_tokens=51/51",
                                               "refusals=5/5 recovery=5/5"))
        elif name == "csharp14_matrix":
            self.probe("csharp14_matrix/cs14_z802_recovery.c")
            self.script(name, COMPAT / name / "verify.py", "--bin", self.hosts, "--work", out,
                        markers=("CS14_Z802_RECOVERY_PASS", "ALL Z802 MATRIX VERIFICATIONS PASSED"))
        elif name == "lazy_linked":
            self.bcl(name, "--recovery", self.probe("lazy_recovery.c"),
                     markers=("PASS lazy_recovery", "ALL Z807 LINKED LAZY<T> CHECKS PASSED"))
        elif name == "priority_queue_linked":
            self.bcl(name)
            self.run("priority_queue_recovery", self.probe("priority_queue_recovery.c"),
                     out / "cases_release/bin/Release/net10.0/PriorityQueueCases.dll", out / "oracle.tsv",
                     self.facade, self.core, self.fx / "System.Collections.dll", out / "System.Collections.badop.dll")
        elif name == "operating_system":
            self.probe("os_context.c")
            self.bcl(name, "--source", AUDIT / "OperatingSystemCases.cs")
        elif name == "bit_array_linked":
            self.bcl(name, "--source", AUDIT / "BitArrayCases.cs.in",
                     "--recovery-exe", self.probe("bit_array_recovery.c"))
            self.bcl("copy_to_cases")
        elif name == "hash_code":
            self.bcl(name)
            self.run("hash_code_recovery", self.probe("hash_code_recovery.c"),
                     out / "build/bin/Release/net10.0/HashCodeCases.dll", self.core, self.facade)
        elif name in ("delegate_variance", "md_struct_arrays"):
            self.script(name, priority, "--plain", self.plain, "--native", self.trace, "--audit", self.audit,
                        "--output", out)
        elif name == "date_time_offset_format":
            self.bcl(name, "--recovery", self.probe("dto_format_recovery.c"))
        elif name == "sorted_list_migration":
            self.bcl(name, "--recovery", self.probe("sorted_list_recovery_probe.cpp"))
        elif name == "convert_base64":
            self.bcl(name, runtime=False)
            self.run("base64_recovery", self.probe("convert_base64_recovery.c"),
                     out / "ConvertBase64.dll", self.facade, self.core, out / "oracle.tsv")
        elif name == "encoding_wide":
            self.bcl(name, runtime=False)
            values = ["UnicodeSmallAndPreamble", *(f"<input{i}>" for i in range(5))]
            if not self.dry:
                row = (out / "small.tsv").read_text(encoding="ascii").strip().split("\t")
                if len(row) != 7 or row[:2] != ["Entry", "UnicodeSmallAndPreamble"]:
                    raise ValueError("Unexpected EncodingWide oracle")
                values = row[1:]
            self.run("encoding_wide_recovery", self.probe("encoding_wide_recovery.c"),
                     out / "EncodingWide.dll", self.facade, self.core, out / "tampered_caller.dll", *values)
        elif name in GROUPS["v08"]:
            self.bcl(name, runtime=False)
            probe = "ShaHashProbe.dll" if name == "sha_hash_il" else "HmacHashProbe.dll"
            recovery = name.removesuffix("_il") + "_recovery"
            self.run(recovery, self.probe(recovery + ".c"), out / probe, self.core, self.facade,
                     self.fx / "System.Security.Cryptography.dll", out / "tamper_primary_op01.dll", out / "oracle.tsv")
        else:
            self.bcl(name)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter,
                                     epilog="\n".join(f"{k}  {', '.join(v)}" for k, v in GROUPS.items()))
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--runtime", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True, help="Fresh evidence directory")
    parser.add_argument("--group", choices=["all", *GROUPS], default="all")
    parser.add_argument("--dotnet32", type=Path, help="x86 dotnet.exe for AOT and Wasm32")
    parser.add_argument("--dry-run", action="store_true", help="Print commands only, without validating files")
    args = parser.parse_args()
    groups = list(GROUPS) if args.group == "all" else [args.group]
    if "aot" in groups and not args.dotnet32:
        parser.error("--dotnet32 is required for all and aot")
    if args.runtime.resolve().parts[-3:] != ("shared", "Microsoft.NETCore.App", PATCH):
        parser.error("Expected --runtime DOTNET/shared/Microsoft.NETCore.App/" + PATCH)
    if args.out.exists() or args.out.is_symlink():
        parser.error("--out must not already exist")
    runner = Replay(args)
    if not args.dry_run:
        runner.out.mkdir(parents=True)
        try:
            runner.prepare(groups)
        except Exception:
            (runner.out / "setup-error.log").write_text(traceback.format_exc(), encoding="utf-8")
            raise
    results = {}
    for group in groups:
        for name in GROUPS[group]:
            try:
                runner.suite(name)
                results[name] = "planned" if args.dry_run else "passed"
            except Exception:
                if args.dry_run:
                    raise
                results[name] = "failed"
                details = traceback.format_exc()
                (runner.out / (name + "-error.log")).write_text(details, encoding="utf-8")
                print(details, file=sys.stderr, flush=True)
    if not args.dry_run:
        (runner.out / "results.json").write_text(json.dumps(results, indent=2), encoding="utf-8")
    print(dict(Counter(results.values())))
    return int("failed" in results.values())


if __name__ == "__main__":
    sys.exit(main())
