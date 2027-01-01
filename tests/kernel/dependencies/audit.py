"""Inspect compiler, archive and link inputs from the Windows x64 kernel build."""
import json
import os
from pathlib import Path
import re
import subprocess

from . import rules


class DependencyError(RuntimeError):
    """A completed build crossed a module boundary or lacks evidence."""


def run(cwd, *args, expected_failure=False, timeout=180):
    command = [str(arg) for arg in args]
    result = subprocess.run(command, cwd=cwd, timeout=timeout, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, check=False)
    output = result.stdout.decode("utf-8", "replace")
    if bool(result.returncode) != expected_failure:
        raise RuntimeError(f"{subprocess.list2cmdline(command)}: {result.returncode}\n{output}")
    return output


def require(condition, message):
    if not condition:
        raise DependencyError(message)


def project_files(files):
    # Accept only toolchain headers outside the individual unit's allowlist.
    system = [Path(os.environ[var]).resolve() / "include"
              for var in ("VCToolsInstallDir", "WindowsSdkDir")]
    paths = {Path(name).resolve(strict=True) for name in files}
    return {p for p in paths if not any(p.is_relative_to(root) for root in system)}


def audit_headers(source, build, aot_tool=False):
    units = rules.UNITS | rules.AOT_UNITS if aot_tool else rules.UNITS
    for unit, allowed in units.items():
        target = "ncr_aot" if unit in rules.AOT_UNITS else "novaclr"
        obj = f"CMakeFiles/{target}.dir/{unit}.obj"
        lines = run(build, "ninja", "-t", "deps", obj).splitlines()
        require(lines and lines[0].endswith("(VALID)"), f"missing dependency record: {obj}")
        actual = project_files(line.strip() for line in lines[1:] if line.strip())
        wanted = {source / name for name in [unit, *allowed]}
        require(actual == wanted, f"header graph {unit}: extra {sorted(actual - wanted)}, "
                f"missing {sorted(wanted - actual)}")
    print(f"Headers OK: {len(units)} production units, exact transitive dependencies")


def audit_targets(build, prefix, config, tests, aot_tool=False):
    graph = run(build, "ninja", "-t", "targets", "all")
    targets = re.findall(r"^(.+?\.(?:lib|dll|exe)): ", graph, re.M | re.I)
    expected = ["novaclr.lib", *(f"kernel_{test}.exe" for test in tests)]
    package = "lib/cmake/NovaCLR/"
    allowed = {"lib/novaclr.lib", "include/novaclr/api.h", package + "NovaCLRConfig.cmake",
               package + "NovaCLRTargets.cmake", package + f"NovaCLRTargets-{config.lower()}.cmake"}
    if aot_tool:
        expected.append("ncr_aot.exe")
        allowed.update({"bin/ncr_aot.exe", "share/novaclr/aot/mixed.h",
                        "share/novaclr/aot/static_package.h"})
        query = run(build, "ninja", "-t", "query", "ncr_aot.exe")
        inputs = [line.strip().lstrip("| ") for line in query.split("  outputs:", 1)[0].splitlines()[2:]
                  if not line.strip().startswith("||")]
        wanted = ["novaclr.lib", *(f"CMakeFiles/ncr_aot.dir/{unit}.obj" for unit in rules.AOT_UNITS)]
        require(sorted(inputs) == sorted(wanted), f"generator link inputs: {inputs}")
    require(sorted(targets) == sorted(expected), f"build graph: {targets}")
    files = {p.relative_to(prefix).as_posix() for p in prefix.rglob("*") if p.is_file()}
    require(files == allowed, f"package files: {sorted(files ^ allowed)}")
    print(f"Build and installation OK: one library, {len(tests)} test executables, "
          f"{len(allowed)} package files")


def audit_archive(prefix):
    archive = prefix / "lib/novaclr.lib"
    members = run(prefix, "lib", "/nologo", "/list", archive).splitlines()
    expected = sorted(f"CMakeFiles/novaclr.dir/{unit}.obj" for unit in rules.UNITS)
    actual = sorted(item.strip().replace("\\", "/") for item in members if item.strip())
    require(actual == expected, f"archive members: {actual}")
    headers = run(prefix, "dumpbin", "/nologo", "/headers", archive)
    require(len(re.findall(r"^\s*8664\s+machine\s+\(x64\)", headers, re.M)) == len(expected),
            "missing x64 COFF machine records")
    symbols = run(prefix, "dumpbin", "/nologo", "/archivemembers", "/symbols", archive)
    records = re.split(r"^Archive member name at [A-Fa-f0-9]+: ", symbols, flags=re.M)[1:]
    public = []
    checked = []
    for record in records:
        first, _, table = record.partition("\n")
        member = re.sub(r"^/\d+\s+", "", first.strip()).rstrip("/").replace("\\", "/")
        checked.append(member)
        for section, kind, name in re.findall(
                r"^\S+\s+\S+\s+(SECT\S+)([^\n]*?)\bExternal\s+\|\s+(\w+)\s*$",
                table, re.M | re.ASCII):
            # The MSVC CRT emits a weak data flag for vectorized memory routines.
            if name == "_Avx2WmemEnabledWeakValue" and "()" not in kind:
                continue
            # MSVC <atomic> and the Windows thread pool API emit extern C inline
            # helpers. Permit only the reviewed member's pick-any COMDAT.
            if "()" in kind and name in INLINE_HELPERS.get(member, ()):
                inline = (rf"^\S+\s+\S+\s+{re.escape(section)}\s+[^\n]*?\bStatic\s+\|\s+"
                          r"\.text[^\n]*\n[^\n]*\bselection\s+2 \(pick any\)")
                require(re.search(inline, table, re.M), f"unexpected {name} definition: {member}")
                continue
            public.append((member, name))
    require(sorted(checked) == expected, f"symbol table members: {checked}")
    require(public == [("CMakeFiles/novaclr.dir/src/host/api.cpp.obj", "ncr_query")],
            f"C entry points: {public}")
    print(f"Archive OK: {len(expected)} x64 production objects, only ncr_query in the C API")


INLINE_HELPERS = {
    "CMakeFiles/novaclr.dir/src/vm/atomic_access.cpp.obj": {
        "_Atomic_thread_fence", "atomic_thread_fence",
    },
    "CMakeFiles/novaclr.dir/src/runtime/call_driver.cpp.obj": {
        "_Atomic_thread_fence", "atomic_thread_fence",
    },
    "CMakeFiles/novaclr.dir/src/vm/managed_heap.cpp.obj": {"_Check_memory_order"},
    "CMakeFiles/novaclr.dir/src/vm/static_state.cpp.obj": {"_Check_memory_order"},
    "CMakeFiles/novaclr.dir/src/gc/precise_heap.cpp.obj": {"_Check_memory_order"},
    "CMakeFiles/novaclr.dir/src/vm/monitor_state.cpp.obj": {"_Check_memory_order"},
    "CMakeFiles/novaclr.dir/src/pal/windows_timer.cpp.obj": {
        "TpInitializeCallbackEnviron", "TpSetCallbackThreadpool", "TpDestroyCallbackEnviron",
        "InitializeThreadpoolEnvironment", "SetThreadpoolCallbackPool", "DestroyThreadpoolEnvironment",
    },
}


def audit_interface(prefix):
    package = prefix / "lib/cmake/NovaCLR"
    targets = (package / "NovaCLRTargets.cmake").read_text(encoding="utf-8")
    exports = re.findall(r"^add_library\((\S+)", targets, re.M)
    links = re.findall(r'^\s*INTERFACE_LINK_LIBRARIES "(.+)"', targets, re.M)
    require(exports == ["NovaCLR::novaclr"] and
            links == [r"\$<LINK_ONLY:Threads::Threads>;\$<LINK_ONLY:bcrypt>"],
            f"exported link interface: {exports}, {links}")
    headers = [p.relative_to(prefix).as_posix() for p in (prefix / "include").rglob("*")
               if p.is_file()]
    require(headers == ["include/novaclr/api.h"], f"installed headers: {headers}")


def audit_consumer(source, build, prefix):
    report = json.loads((build / "consumer-deps.json").read_bytes())["Data"]
    require(Path(report["Source"]).samefile(source / "main.c"), "wrong consumer report")
    actual = project_files(report["Includes"])
    wanted = {prefix / "include/novaclr/api.h"}
    require(actual == wanted, f"consumer headers: {sorted(actual ^ wanted)}")

    # Check both Ninja's input graph and the final link command. A PRIVATE
    # dependency of a static archive can first surface at the consumer link.
    query = run(build, "ninja", "-t", "query", "novaclr_consumer.exe")
    inputs = query.split("  outputs:", 1)[0].splitlines()
    libraries = [Path(line.strip().lstrip("| ")) for line in inputs
                 if line.lower().endswith(".lib")]
    archive = prefix / "lib/novaclr.lib"
    require(libraries == [archive], f"consumer link inputs: {libraries}")
    commands = run(build, "ninja", "-t", "commands", "novaclr_consumer.exe").splitlines()
    compiler = commands[0]
    flags = re.findall(r'(?:^|\s)[/-](?:external:)?I\s*("[^"]+"|[^\s"]+)', compiler, re.I)
    visible = [Path(flag.strip('"')).resolve() for flag in flags]
    require(visible == [prefix / "include"], f"consumer search paths: {visible}")
    require("-std:c11" in compiler.lower() or "/std:c11" in compiler.lower(),
            "missing C11 compilation")
    link = commands[-1].replace("\\", "/").lower()
    require(archive.as_posix().lower() in link, "installed archive absent from link command")
    library_args = re.findall(r'(?:^|\s)("[^"]+\.lib"|[^"\s]+\.lib)(?=\s|$)', link)
    system = {"kernel32.lib", "user32.lib", "gdi32.lib", "winspool.lib", "shell32.lib",
              "ole32.lib", "oleaut32.lib", "uuid.lib", "comdlg32.lib", "advapi32.lib"}
    inputs = [lib.strip('"') for lib in library_args if not lib.startswith("/implib:")]
    require(inputs.count("bcrypt.lib") == 1, "missing or duplicate bcrypt.lib")
    extra = set(inputs) - system - {"bcrypt.lib", archive.as_posix().lower()}
    require(not extra, f"extra consumer link arguments: {sorted(extra)}")
    print("Consumer OK: installed header and archive only, plus toolchain and system libraries")
