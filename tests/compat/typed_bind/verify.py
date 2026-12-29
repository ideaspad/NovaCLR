"""Run from x64 Developer PowerShell: python -B tests/compat/typed_bind/verify.py.

Requires .NET 10 SDK and MSVC. The protected delegate fixture runs its own
reference checks before the C++ binding checks. A failure exits nonzero.
"""

import hashlib
from pathlib import Path
import shutil
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
SOURCES = [
    "base/sha256.cpp", "bcl/net10/class_layout.cpp", "bcl/net10/corelib.cpp", "bcl/net10/uri/uri.cpp",
    "bcl/net10/encoding/utf8.cpp", "bcl/net10/encoding/utf16.cpp",
    "metadata/pe.cpp", "metadata/tables.cpp", "metadata/image.cpp", "metadata/assembly_refs.cpp",
    "metadata/signature.cpp", "metadata/type_spec.cpp", "metadata/generic_constraints.cpp",
    "gc/heap.cpp", "vm/semantics/exceptions.cpp",
    "vm/typed/module.cpp", "vm/typed/signatures.cpp", "vm/typed/bind.cpp", "vm/typed/handlers.cpp",
    "vm/typed/array_bind.cpp", "vm/typed/attribute_bind.cpp", "vm/typed/char_bind.cpp",
    "vm/typed/delegate_bind.cpp", "vm/typed/delegates.cpp", "vm/typed/native_integer.cpp", "vm/typed/span_bind.cpp",
    "vm/typed/string_bind.cpp", "vm/typed/throw_bind.cpp", "vm/typed/tuple_bind.cpp",
    "vm/typed/composite.cpp", "vm/typed/split_span.cpp", "vm/typed/path_value.cpp",
    "vm/typed/strong_box.cpp", "vm/typed/value_base.cpp",
    "vm/typed/convert_value.cpp", "vm/typed/xml_value.cpp", "vm/typed/list_value.cpp", "vm/typed/runtime_helper.cpp",
    "vm/typed/math_scalar.cpp",
    "vm/typed/guid_value.cpp", "vm/typed/color_value.cpp", "vm/typed/geometry.cpp",
    "vm/typed/value_layout.cpp", "vm/linq/query.cpp", "vm/collections/runtime/containers.cpp",
    "vm/typed/task_value.cpp", "vm/typed/uri_value.cpp",
    "vm/typed/async_bind.cpp", "vm/typed/async_machine.cpp",
    "vm/typed/date_value.cpp", "vm/typed/task_span.cpp",
    "vm/typed/memory_manager.cpp", "vm/typed/observer.cpp", "vm/typed/decimal_value.cpp",
    "vm/typed/time_value.cpp", "vm/typed/dependency_resolver.cpp", "vm/typed/literal_catalog.cpp",
    "vm/typed/late_binding.cpp", "vm/typed/varargs.cpp",
    "vm/typed/string_join.cpp", "vm/typed/reference_span.cpp",
    "vm/typed/appdomain.cpp", "vm/typed/binary.cpp", "vm/typed/bit_converter.cpp",
    "vm/typed/builder.cpp", "vm/typed/field_ref.cpp",
    "vm/typed/rune.cpp", "vm/typed/segment.cpp", "vm/typed/value_tuple.cpp",
    "vm/typed/array_callback.cpp", "vm/typed/assembly_context.cpp", "vm/typed/char_span.cpp",
    "vm/typed/dynamic_bind.cpp", "vm/typed/enum_bind.cpp", "vm/typed/interpolated.cpp",
    "vm/typed/memory_view.cpp", "vm/typed/nullable.cpp",
    "vm/typed/storage.cpp", "vm/typed/blocks.cpp", "vm/typed/finalization.cpp",
    "vm/typed/strings.cpp", "vm/typed/numbers.cpp", "vm/numerics/wide.cpp",
]


def main():
    work = Path(tempfile.mkdtemp(prefix="novaclr-typed-bind-"))

    def run(*args):
        subprocess.run(args, cwd=work, check=True, timeout=240)

    try:
        run("dotnet", "--version")
        for case in ("original", "extended", "extensions", "async"):
            src = work / case
            suite = HERE.parent / "csharp14/suite"
            if case in ("extensions", "async"):
                src.mkdir()
                shutil.copyfile(suite / "CSharp14.csproj", src / "CSharp14.csproj")
                name = "Extensions.cs" if case == "extensions" else "Async.cs"
                shutil.copyfile(HERE / name, src / name)
            else:
                shutil.copytree(suite, src, ignore=shutil.ignore_patterns("obj", "bin"))
            if case == "extended":
                shutil.copyfile(HERE / "Extra.cs", src / "Extra.cs")
                shutil.copyfile(HERE.parent / "priority/ThrowHelpers.cs", src / "ThrowHelpers.cs")
            options = ["-p:AllowUnsafeBlocks=true"] if case == "extended" else []
            run("dotnet", "build", src / "CSharp14.csproj", "--nologo", "-m:1", "-c", "Release",
                "-o", src / "bin", *options)
            digest = hashlib.sha256((src / "bin/CSharp14.dll").read_bytes()).hexdigest()
            print(case, digest, flush=True)
        probe = HERE.parent / "priority/delegate_protected"
        src = work / "delegate"
        src.mkdir()
        for name in ("Program.cs", "Probe.csproj"):
            shutil.copyfile(probe / name, src / name)
        run("dotnet", "build", src / "Probe.csproj", "--nologo", "-m:1", "-c", "Release",
            "-o", src / "bin")
        run("dotnet", src / "bin/Probe.dll")
        print("delegates", hashlib.sha256((work / "DelegateAccess.dll").read_bytes()).hexdigest(), flush=True)
        run("cl", "/std:c++17", "/W4", "/WX", "/EHsc", "/utf-8", "/O2", "/DNDEBUG", "/MP1", "/Gy",
            f"/I{ROOT / 'src'}", f"/I{ROOT / 'docs/contracts'}", HERE / "bind_test.cpp",
            *(ROOT / "src" / filename for filename in SOURCES), "/Fe:typed_bind.exe", "/link", "/OPT:REF")
        run(work / "typed_bind.exe", "original/bin/CSharp14.dll", "extended/bin/CSharp14.dll",
            "extensions/bin/CSharp14.dll", "DelegateAccess.dll", "async/bin/CSharp14.dll")
    except BaseException:
        print("Retained failed build in", work, flush=True)
        raise
    shutil.rmtree(work)


if __name__ == "__main__":
    main()
