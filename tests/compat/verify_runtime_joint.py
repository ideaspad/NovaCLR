"""Run the NY21 Release verification groups from an x64 MSVC Developer shell.

Example (PowerShell):
  python -B tests/compat/verify_runtime_joint.py --build $build --runtime $runtime --out $fresh --group bcl1

Use the Ninja Release build of this source tree, .NET SDK 10.0.403 and runtime
10.0.14. For all groups add --prior <linked smoke input> --dotnet32 <x86 dotnet.exe>.
AOT requires the Emscripten packs and Node. CTest owns the selected build's
Testing directory and fixture outputs. Do not run it alongside another build or
CTest in that directory. Use a fresh --out for each invocation, including plans.
Exit 0 means every selected command succeeded (or only a plan was generated
with --dry-run), 1 indicates a failed group and 2 invalid arguments or inputs.
"""

import argparse
from contextlib import redirect_stdout
import json
import re
import os
from pathlib import Path
import shutil
import subprocess
import sys
import traceback

ROOT = Path(__file__).resolve().parents[2]
COMPAT = ROOT / "tests/compat"
GROUPS = ("smoke", "bcl1", "bcl2", "bcl3", "typed_multicast", "ctest", "aot")
RUNTIME = "10.0.14"
SDK = "10.0.403"
CTESTS = (
    "typed_csharp14_fixture",
    "typed_shapes_fixture",
    "load_context_private_generics",
    "load_context_private_chain",
    "load_context_private_types",
    "compat_dynamic_strings",
    "compat_readonly_literals",
    "compat_readonly_strings",
    "compat_nested_readonly",
    "compat_generic_virtual_dispatch",
    "typed_closed_struct_defaults",
    "typed_nested_default_calls",
    "csharp_language_history",
    "csharp_history_checks",
    "csharp_early_history",
    "csharp_member_history",
    "csharp_managed_pointers",
    "csharp14_host",
    "csharp14_matrix_checks",
    "csharp14_variants",
    "csharp14_variant_checks",
    "typed_linked_byref",
    "monitor_taken_differential",
    "compat_priority_index",
    "compat_priority_nested_object_fields",
    "compat_priority_linked_float_arrays",
    "compat_priority_generic_static_properties",
    "compat_priority_range_offsets",
    "compat_priority_indexer_overloads",
    "compat_priority_nullable_object_slots",
    "compat_priority_nullable_array_frames",
    "compat_priority_nullable_enum_arrays",
    "compat_priority_nullable_enum_boxes",
    "compat_priority_closed_receiver_delegate",
    "compat_priority_parameter_domains",
    "compat_typed_verify",
    "compat_typed_decode",
    "compat_typed_shapes",
    "compat_typed_routes",
    "compat_module_chain",
    "compat_third_value_initializers",
    "compat_thread_class_roots",
)


def arguments():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--build", type=Path, required=True, help="Ninja Release build directory")
    parser.add_argument("--runtime", type=Path, required=True, help="shared/Microsoft.NETCore.App/10.0.14 directory")
    parser.add_argument("--prior", type=Path, help="existing input directory for linked_smoke.py")
    parser.add_argument("--dotnet32", type=Path, help="x86 dotnet.exe for the mandatory Wasm32 reference")
    parser.add_argument("--out", type=Path, required=True, help="new directory for all logs and retained artifacts")
    parser.add_argument("--group", choices=("all", *GROUPS), default="all")
    parser.add_argument("--dry-run", action="store_true", help="record the plan only, without running commands")
    args = parser.parse_args()
    args.groups = GROUPS if args.group == "all" else (args.group,)
    for key in ("build", "runtime", "out", "prior", "dotnet32"):
        value = getattr(args, key)
        if value is not None:
            setattr(args, key, value.resolve())
    if "smoke" in args.groups and (not args.prior or not args.prior.is_dir()):
        parser.error("smoke requires --prior pointing to an input directory")
    if "smoke" in args.groups and not all((args.prior / f).is_file() for f in ("Priority.dll", "cases.tsv")):
        parser.error("--prior requires Priority.dll and cases.tsv")
    if "aot" in args.groups and (not args.dotnet32 or not args.dotnet32.is_file()):
        parser.error("aot requires --dotnet32 pointing to the x86 dotnet executable")
    if not args.build.is_dir():
        parser.error("--build must point to an existing build directory")
    if args.runtime.name != RUNTIME or not (args.runtime / "System.Private.CoreLib.dll").is_file():
        parser.error(f"--runtime must point to the Microsoft.NETCore.App/{RUNTIME} implementation directory")
    args.hosts = args.build / "tests/compat/priority"
    args.dotnet = args.runtime.parent.parent.parent
    args.packs = args.dotnet / "packs"
    args.refs = args.packs / f"Microsoft.NETCore.App.Ref/{RUNTIME}/ref/net10.0"
    args.csc = args.dotnet / f"sdk/{SDK}/Roslyn/bincore/csc.dll"
    try:
        args.out.mkdir(parents=True, exist_ok=False)
    except OSError as exc:
        parser.error(f"cannot create fresh --out directory: {exc}")
    return args


class Group:
    def __init__(self, args, name):
        self.args = args
        self.out = args.out / name
        self.out.mkdir()
        self.probes = self.out / "probes"
        self.probes.mkdir()
        self.failures = []
        self.env = os.environ.copy()
        self.env.update(PYTHONUTF8="1", PYTHONDONTWRITEBYTECODE="1", DOTNET_CLI_TELEMETRY_OPTOUT="1")
        self.env["PATH"] = str(args.dotnet) + os.pathsep + self.env.get("PATH", "")

    def run(self, label, command, cwd=ROOT, timeout=600, required=False):
        cmd = list(map(str, command))
        with (self.out / "commands.jsonl").open("a", encoding="utf-8") as plan:
            print(json.dumps({"name": label, "cwd": str(cwd), "argv": cmd, "timeout": timeout}), file=plan)
        if self.args.dry_run:
            print("PLAN", label)
            return
        print("RUN", label, flush=True)
        with (self.out / f"{label}.log").open("xb") as log:
            try:
                result = subprocess.run(cmd, cwd=cwd, env=self.env, stdout=log, stderr=subprocess.STDOUT,
                                        timeout=timeout, check=False)
                code = result.returncode
            except (OSError, subprocess.TimeoutExpired) as exc:
                log.write(f"\n{exc}\n".encode("utf-8"))
                code = 1
        (self.out / f"{label}.exit").write_text(f"{code}\n", encoding="utf-8")
        print(label, "exit", code, flush=True)
        if code:
            self.failures.append(label)
            if required:
                raise RuntimeError(f"required command failed: {label}")

    def probe(self, name, source):
        src = COMPAT / source
        exe = self.probes / f"{name}.exe"
        flags = ["/nologo", "/W4", "/WX", "/utf-8", "/O2", "/DNDEBUG", "/MD"]
        if "_CRT_SECURE_NO_WARNINGS" not in src.read_text(encoding="utf-8"):
            flags.append("/D_CRT_SECURE_NO_WARNINGS")
        if src.suffix == ".cpp":
            flags += ["/std:c++17", "/EHsc"]
        self.run(f"compile-{name}", [
            "cl.exe", *flags, f"/I{ROOT / 'docs/contracts'}", f"/I{ROOT / 'src'}",
            f"/Fo{exe.with_suffix('.obj')}", f"/Fd{exe.with_suffix('.pdb')}", f"/Fe{exe}",
            src, self.args.build / "novaclr.lib", "bcrypt.lib", "/link", "/OPT:REF", "/OPT:ICF", "/WX",
        ], cwd=self.probes, timeout=300, required=True)
        return exe

    def queue_fixture(self, dll):
        dll.parent.mkdir()
        refs = [f"-r:{p}" for p in sorted(self.args.refs.glob("*.dll"))]
        if not refs or not self.args.csc.is_file():
            raise FileNotFoundError(f"missing SDK {SDK} or reference pack {RUNTIME} under {self.args.dotnet}")
        self.run("csc-QueueMigration", [
            self.args.dotnet / "dotnet.exe", self.args.csc, "-nologo", "-nostdlib+", "-noconfig",
            "-optimize+", "-langversion:14", "-target:exe", f"-out:{dll}", *refs,
            COMPAT / "bcl_audit/QueueMigration.cs",
        ], cwd=dll.parent, timeout=180, required=True)
        if not self.args.dry_run:
            config = {"runtimeOptions": {
                "tfm": "net10.0", "rollForward": "Disable",
                "framework": {"name": "Microsoft.NETCore.App", "version": RUNTIME},
            }}
            dll.with_suffix(".runtimeconfig.json").write_text(json.dumps(config), encoding="utf-8")


    def check(self, label, script, *args):
        self.run(label, [sys.executable, "-B", COMPAT / script, *args])

    def smoke(self):
        hosts, runtime, out = self.args.hosts, self.args.runtime, self.out
        self.check("dual-host-smoke", "bcl_audit/linked_smoke.py",
                   "--input", self.args.prior, "--hosts", hosts, "--runtime", runtime, "--out", out / "smoke")
        self.check("z750-test_linked_events", "bcl_audit/test_linked_events.py")
        self.check("ny20-list_add_expanded", "bcl_audit/list_add_expanded.py",
                   "--hosts", hosts, "--runtime", runtime, "--out", out / "list_add_exp")
        self.check("ny20-list_add_linked-writes", "bcl_audit/list_add_linked.py",
                   "--hosts", hosts, "--runtime", runtime, "--out", out / "list_add_lnk", "--writes")

    def bcl1(self):
        hosts, runtime, out = self.args.hosts, self.args.runtime, self.out
        cs14_rec = self.probe("cs14_recovery", "csharp14/expanded/cs14_recovery.c")
        stack_rec = self.probe("stack_recovery", "bcl_audit/stack_recovery.c")
        date_rec = self.probe("date_format_recovery", "bcl_audit/date_format_recovery.c")
        cancel_ctx = self.probe("cancellation_context", "bcl_audit/cancellation_context.cpp")
        cs14_bin = out / "cs14_bin"
        if not self.args.dry_run:
            cs14_bin.mkdir()
            for name in ("priority_plain.exe", "bcl_audit_host.exe"):
                shutil.copy2(hosts / name, cs14_bin / name)
            shutil.copy2(cs14_rec, cs14_bin / "cs14_recovery.exe")
        self.check("z750-sync_buffer", "bcl_audit/sync_buffer.py",
                   "--hosts", hosts, "--runtime", runtime, "--out", out / "z750")
        self.check("z763-cs14_expanded", "csharp14/expanded/verify_cs14.py",
                   "--bin", cs14_bin, "--work", out / "z763")
        self.check("z768-rune_equality", "bcl_audit/rune_equality.py",
                   "--host", hosts / "bcl_audit_host.exe", "--plain", hosts / "priority_plain.exe",
                   "--runtime", runtime, "--out", out / "z768")
        self.check("z769-guid_core", "bcl_audit/guid_core.py",
                   "--hosts", hosts, "--runtime", runtime, "--out", out / "z769")
        self.check("z770-stack_linked", "bcl_audit/stack_linked.py",
                   "--hosts", hosts, "--runtime", runtime, "--recovery", stack_rec, "--out", out / "z770")
        self.check("z772-encoding_utf8_ascii", "bcl_audit/encoding_utf8_ascii.py",
                   "--hosts", hosts, "--out", out / "z772")
        self.check("z774-date_only_format", "bcl_audit/date_only_format.py",
                   "--hosts", hosts, "--runtime", runtime, "--recovery", date_rec, "--out", out / "z774")
        self.check("z775-cancellation", "bcl_audit/cancellation.py",
                   "--hosts", hosts, "--context", cancel_ctx, "--runtime", runtime, "--out", out / "z775")
        self.check("z775-sync_flush", "bcl_audit/sync_flush.py",
                   "--hosts", hosts, "--runtime", runtime, "--out", out / "z775b")
        self.check("z776-uri_linked", "bcl_audit/uri_linked.py",
                   "--hosts", hosts, "--runtime", runtime, "--out", out / "z776")
        self.check("z777-binary_primitives", "priority/binary_primitives/verify.py",
                   "--native", hosts / "priority_plain.exe", "--audit", hosts / "bcl_audit_host.exe",
                   "--output", out / "z777")

    def bcl2(self):
        hosts, runtime, out = self.args.hosts, self.args.runtime, self.out
        sw_ctx = self.probe("stopwatch_context", "bcl_audit/stopwatch_context.c")
        wr_rec = self.probe("weak_ref_recovery", "bcl_audit/weak_ref_recovery.c")
        self.check("z778-stopwatch", "bcl_audit/stopwatch.py",
                   "--hosts", hosts, "--runtime", runtime, "--source", COMPAT / "bcl_audit/StopwatchCases.cs",
                   "--context", sw_ctx, "--out", out / "z778")
        self.check("z779-decimal_calc", "bcl_audit/decimal_calc.py",
                   "--hosts", hosts, "--runtime", runtime, "--out", out / "z779")
        self.check("z780-explicit_structs", "priority/explicit_structs/verify.py",
                   "--plain", hosts / "priority_plain.exe", "--native", hosts / "compat_priority.exe",
                   "--audit", hosts / "bcl_audit_host.exe", "--output", out / "z780")
        self.check("z781-convert_hex", "bcl_audit/convert_hex.py",
                   "--hosts", hosts, "--out", out / "z781")
        self.check("z783-dictionary_mutation", "bcl_audit/dictionary_mutation_linked.py",
                   "--hosts", hosts, "--runtime", runtime,
                   "--cases", COMPAT / "bcl_audit/DictionaryMutationCases.cs", "--out", out / "z783")
        self.check("z785-crypto_ops", "bcl_audit/crypto_ops.py",
                   "--hosts", hosts, "--out", out / "z785")
        self.check("z786-array_segment", "bcl_audit/array_segment.py",
                   "--hosts", hosts, "--runtime", runtime, "--out", out / "z786")
        self.check("z787-aggregate_exception", "bcl_audit/aggregate_exception.py",
                   "--hosts", hosts, "--runtime", runtime, "--out", out / "z787")
        self.check("z788-weak_reference", "bcl_audit/weak_reference_linked.py",
                   "--hosts", hosts, "--runtime", runtime, "--recovery", wr_rec, "--out", out / "z788")
        self.check("z789-string_reader", "bcl_audit/string_reader_linked.py",
                   "--hosts", hosts, "--runtime", runtime, "--out", out / "z789")

    def bcl3(self):
        hosts, runtime, out = self.args.hosts, self.args.runtime, self.out
        se_bind = self.probe("string_edit_binding", "bcl_audit/string_edit_binding.cpp")
        env_ctx = self.probe("environment_context", "bcl_audit/environment_context.c")
        ll_rec = self.probe("linked_list_recovery", "bcl_audit/linked_list_recovery.c")
        q_dll = out / "q_build/QueueMigration.dll"
        self.queue_fixture(q_dll)
        self.check("z790-hash_set_linked", "bcl_audit/hash_set_linked.py",
                   "--hosts", hosts, "--runtime", runtime, "--out", out / "z790")
        self.check("z791-queue_migration", "bcl_audit/queue_migration.py",
                   "--hosts", hosts, "--runtime", runtime, "--dll", q_dll, "--out", out / "z791")
        self.check("z797-string_edit", "bcl_audit/string_edit.py",
                   "--hosts", hosts, "--out", out / "z797")
        self.run("z797-string_edit_binding", [se_bind, runtime / "System.Private.CoreLib.dll"])
        self.check("z799-random_seeded", "bcl_audit/random_seeded.py",
                   "--hosts", hosts, "--runtime", runtime, "--out", out / "z799")
        self.check("z801-bit_converter_core", "bcl_audit/bit_converter_core.py",
                   "--hosts", hosts, "--runtime", runtime, "--out", out / "z801")
        self.check("z804-environment_readonly", "bcl_audit/environment_readonly.py",
                   "--hosts", hosts, "--runtime", runtime,
                   "--source", COMPAT / "bcl_audit/EnvironmentReadonlyCases.cs", "--context", env_ctx,
                   "--out", out / "z804")
        self.check("z805-json_writer_il", "bcl_audit/json_writer_il.py",
                   "--hosts", hosts, "--out", out / "z805")
        self.check("z806-linked_list_linked", "bcl_audit/linked_list_linked.py",
                   "--hosts", hosts, "--runtime", runtime, "--recovery", ll_rec, "--out", out / "z806")
        self.check("z811-string_writer_linked", "bcl_audit/string_writer_linked.py",
                   "--hosts", hosts, "--runtime", runtime, "--out", out / "z811")

    def typed_multicast(self):
        self.run("z725-typed_multicast", [
            sys.executable, "-B", COMPAT / "priority/typed_multicast/verify.py",
            "--plain", self.args.hosts / "priority_plain.exe",
            "--audit", self.args.hosts / "bcl_audit_host.exe",
        ])

    def ctest(self):
        # Select the original 40 tests plus both setup fixtures explicitly.
        regex = "^(" + "|".join(CTESTS) + ")$"
        self.run("ctest", [
            "ctest", "--test-dir", self.args.build, "-C", "Release", "--parallel", "5",
            "-R", regex, "--no-tests=error", "--output-on-failure", "--output-log", self.out / "ctest_full.log",
        ], timeout=2400, required=True)
        if not self.args.dry_run:
            log = (self.out / "ctest.log").read_text(encoding="utf-8", errors="replace")
            completed = set(re.findall(r"Test\s+#\d+:\s+(\w+)\s+\.+\s+Passed\b", log))
            missing = set(CTESTS) - completed
            if missing:
                raise RuntimeError(f"required CTests missing or not passed: {sorted(missing)}")

    def aot(self):
        build = self.args.build
        for name in ("unsigned_graph", "short_char_graph", "float_graph"):
            self.run(f"aot-{name}", [
                sys.executable, "-B", ROOT / f"tests/aot/resolver/{name}.py",
                ROOT, build / "tools/aot", build / "novaclr.lib", self.out / name,
                "--packs", self.args.packs, "--wasm", "--dotnet32", self.args.dotnet32,
            ], timeout=2400)


def main():
    args = arguments()
    results = {}
    for name in args.groups:
        group = Group(args, name)
        print("Group", name, group.out, flush=True)
        with (group.out / "group.log").open("x", encoding="utf-8") as log, redirect_stdout(log):
            try:
                getattr(group, name)()
            except Exception:
                traceback.print_exc(file=log)
                if not group.failures:
                    group.failures.append(name)
            print("Failed commands", group.failures)
        status = "failed" if group.failures else "planned" if args.dry_run else "passed"
        results[name] = {"status": status, "failures": group.failures}
        print(name, status, flush=True)
        (args.out / "summary.json").write_text(json.dumps(results, indent=2) + "\n", encoding="utf-8")
    return int(any(item["failures"] for item in results.values()))


if __name__ == "__main__":
    sys.exit(main())

