"""Replay the 20 resumed suites and their default regressions on Windows x64.

Use Python 3.11+ in an x64 MSVC developer shell with SDK 10.0.403,
the 10.0.14 reference pack and runtime, and a Ninja Release build of
novaclr, priority_plain, bcl_audit_host and compat_priority. Keep the audit
host object files for the memory reload probe. Run from the checkout root

python -B tests/compat/verify_runtime_resumed.py --build BUILD --runtime FX --out NEW

FX points to DOTNET/shared/Microsoft.NETCore.App/10.0.14. Use --group to
select one task. Optional --baseline adds the historical RuntimeInformation
comparison. A failed group leaves its logs and does not skip later groups.
"""
import argparse
from collections import Counter
import json
from pathlib import Path
import sys
import traceback

from verify_runtime_extensions import AUDIT, COMPAT, PATCH, ROOT, Replay


GROUPS = {
    "z809": "wide_integer_ops",
    "z812": "semaphore_slim_linked",
    "z815": "big_integer_linked",
    "z818": "interlocked",
    "z823": "memory_ops_core",
    "z826": "variance_dynamic_check",
    "z827": "sorted_set_linked",
    "z828": "buffered_stream_linked",
    "z829": "linq_setops_linked",
    "z830": "string_casing",
    "z832": "enum_parse",
    "z833": "string_format_linked",
    "z835": "ctor_invoke",
    "z836": "stream_text",
    "z837": "runtime_info",
    "z838": "csharp14_next",
    "z839": "object_model",
    "z840": "math_helpers_linked",
    "z841": "linq_extra",
    "z842": "encoding_utf32",
}

REGRESSIONS = {
    "memory_ops_core": ("memory_segment", "char_span_transfers", "string_span_transfer", "builder_views"),
    "buffered_stream_linked": ("sync_factory", "sync_buffer", "sync_stream", "sync_flush", "stream_read_loop",
                               "memory_copy_async", "memory_async_array", "memory_async_memory"),
    "linq_setops_linked": ("sequence_any_all", "last_projected", "single_deferred"),
    "enum_parse": ("enum_format",),
    "string_format_linked": ("string_slices", "string_chars", "string_order_cases", "builder_append"),
    "stream_text": ("string_reader_linked", "string_writer_linked"),
    "linq_extra": ("single_predicate",),
    "encoding_utf32": ("encoding_wide", "encoding_utf8_ascii"),
}


class Resumed(Replay):
    def __init__(self, args):
        super().__init__(args)
        self.baseline = args.baseline.resolve() if args.baseline else None
        self.three_hosts = ("--plain", self.plain, "--native", self.trace, "--audit", self.audit)

    def run(self, label, *args, markers=()):
        if args[0] == "cl.exe":
            args = (args[0], "/bigobj", *args[1:])
        super().run(label, *args, markers=markers)

    def memory(self):
        # Keep the trace configuration from the matching bcl_audit_host.
        consumer = self.out / "memory_view_consumer.obj"
        reload_host = self.hosts / "memory_view_reload.exe"
        objects = self.build / "tests/compat/priority/CMakeFiles/bcl_audit_host.dir/__/__/__/src"
        flags = ("cl.exe", "/nologo", "/std:c11", "/MD", "/O2", "/W4", "/WX", "/utf-8",
                 f"/I{ROOT / 'docs/contracts'}")
        self.run("compile-memory_view_consumer", *flags, "/DNOVACLR_PRIORITY_TRACE", "/DNOVACLR_BCL_AUDIT",
                 "/Dmain=memory_view_consumer", "/c", f"/Fo{consumer}", COMPAT / "priority/consumer.c")
        self.run("compile-memory_view_reload", *flags, f"/Fe{reload_host}", AUDIT / "memory_view_reload.c",
                 consumer, objects / "vm/typed/execute.cpp.obj", objects / "interp/execute.cpp.obj",
                 objects / "vm/typed/linked_conversion.cpp.obj", self.lib, "bcrypt.lib", "/link", "/WX")
        self.bcl("memory_ops_core", "--context-host", self.probe("memory_ops_context.c"),
                 markers=("C ABI same-context recovery PASS",))
        self.bcl("memory_views", "--reload-host", reload_host, markers=("5 successive contexts",))

    def variance(self):
        def verify(folder, *options):
            name = Path(folder).name
            self.script(name, COMPAT / folder / "verify.py", *options, "--output", self.out / name)

        verify("variance_dynamic_check", *self.three_hosts, "--checks", self.probe("variance_dynamic_check/checks.cpp"))
        verify("variance_images", *self.three_hosts)
        verify("priority/inherited_variance", *self.three_hosts)
        for folder, source in (("type_spec/matrix_cast", "matrix_cast_test.cpp"),
                               ("type_spec/instance_of", "instance_of_test.cpp"), ("array_ops", "consumer.c")):
            verify(folder, "--native", self.probe(f"{folder}/{source}"))

    def suite(self, name):
        out = self.out / name
        priority = COMPAT / "priority" / name / "verify.py"
        if name == "semaphore_slim_linked":
            self.script(name, AUDIT / (name + ".py"), "--stage-root", ROOT, "--hosts-dir", self.hosts,
                        "--runtime", self.fx, "--recovery-exe", self.probe("semaphore_slim_recovery.c"),
                        "--out", out, markers=("PASS semaphore_slim_recovery",))
        elif name == "big_integer_linked":
            self.bcl(name, "--lib", self.lib)
        elif name == "interlocked":
            self.script(name, AUDIT / (name + ".py"), "--plain", self.plain, "--audit", self.audit,
                        "--context", self.probe("interlocked_context.cpp"), "--sdk", self.dotnet, "--work", out)
        elif name == "memory_ops_core":
            self.memory()
        elif name == "variance_dynamic_check":
            self.variance()
        elif name == "sorted_set_linked":
            self.bcl(name, "--stage", ROOT, runtime=False)
        elif name in ("string_casing", "encoding_utf32"):
            self.run(name + "_binding", self.probe(name + "_binding.cpp"), self.core)
            self.bcl(name, runtime=False)
        elif name == "ctor_invoke":
            self.script(name, priority, "--hosts", self.hosts, "--work", out)
        elif name == "stream_text":
            self.script(name, priority, *self.three_hosts, "--runtime", self.fx,
                        markers=("VERIFY_STREAM_TEXT PASS", "recovery=5/5"))
        elif name == "runtime_info":
            self.probe("rtinfo_context.c")
            options = ("--baseline", self.baseline) if self.baseline else ()
            self.bcl(name, *options, markers=("ALL z837 RUNTIME INFO CHECKS PASSED",))
        elif name == "csharp14_next":
            self.script(name, COMPAT / name / "verify.py", "--hosts", self.hosts, "--library", self.lib,
                        "--runtime", self.fx, "--out", out)
        elif name == "object_model":
            self.script(name, AUDIT / (name + ".py"), self.hosts, self.fx, out)
        elif name == "math_helpers_linked":
            self.bcl(name, "--recovery", self.probe("math_helpers_recovery.c"))
        else:
            self.bcl(name)
        for extra in REGRESSIONS.get(name, ()):
            self.bcl(extra, runtime=extra not in {"string_slices", "string_order_cases", "encoding_wide",
                                                  "encoding_utf8_ascii"})


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter,
                                     epilog="\n".join(f"{k}  {v}" for k, v in GROUPS.items()))
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--runtime", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True, help="Fresh evidence directory")
    parser.add_argument("--group", choices=["all", *GROUPS], default="all")
    parser.add_argument("--baseline", type=Path, help="Optional historical plain and audit hosts for z837")
    parser.add_argument("--dry-run", action="store_true", help="Print commands without creating files or running tests")
    parser.set_defaults(dotnet32=None)
    args = parser.parse_args(argv)
    groups = list(GROUPS) if args.group == "all" else [args.group]
    if args.baseline and "z837" not in groups:
        parser.error("--baseline applies only to z837")
    if args.runtime.resolve().parts[-3:] != ("shared", "Microsoft.NETCore.App", PATCH):
        parser.error("Expected --runtime DOTNET/shared/Microsoft.NETCore.App/" + PATCH)
    if args.out.exists() or args.out.is_symlink():
        parser.error("--out must not already exist")
    runner = Resumed(args)
    if not args.dry_run:
        runner.out.mkdir(parents=True)
        try:
            runner.prepare(groups)
        except Exception:
            (runner.out / "setup-error.log").write_text(traceback.format_exc(), encoding="utf-8")
            raise
    results = {}
    for group in groups:
        try:
            runner.suite(GROUPS[group])
            results[group] = "planned" if args.dry_run else "passed"
        except Exception:
            if args.dry_run:
                raise
            results[group] = "failed"
            details = traceback.format_exc()
            (runner.out / (group + "-error.log")).write_text(details, encoding="utf-8")
            print(details, file=sys.stderr, flush=True)
    if not args.dry_run:
        (runner.out / "results.json").write_text(json.dumps(results, indent=2), encoding="utf-8")
    print(dict(Counter(results.values())))
    return int("failed" in results.values())


if __name__ == "__main__":
    sys.exit(main())
