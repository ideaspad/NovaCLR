TASK-010 Windows x64 local development packages

Build from one snapshot with MSVC x64, CMake, Ninja, Python 3.11+, Git and
.NET SDK 10. Install Microsoft.NETCore.App 10.0.10 win-x64 and the matching
reference pack. Supply the trusted implementation explicitly. Never include
CoreLib in a package. No product release or third-party license is granted.

Use fresh directories outside the checkout. In Developer PowerShell:

  $core = Join-Path (Split-Path (Get-Command dotnet).Source) 'shared/Microsoft.NETCore.App/10.0.10/System.Private.CoreLib.dll'
  $out = Join-Path $env:TEMP ("NovaCLR-full-" + [guid]::NewGuid())
  python -B tests/sdk/full/verify_full.py --output $out --corelib $core

The regression builds bcl and bcl-aot with the same format 3 base SDK,
relinks both outside the checkout, rejects invalid inputs and returns to
the original bcl package. Keep both tools and both externally trusted pins
separately from the packages. Use only trusted local builds with no writers
during verification. A digest alone cannot authenticate the publisher.

To separate assembly from testing, capture the two digests printed by
the first command as BCL_PIN and AOT_PIN. These must come from the trusted
builder. Do not derive them by hashing a package offered for verification.

  python -B tools/sdk/full_sdk.py build-pair $out --version dev.1 --debug-symbols --corelib $core
  python -B tests/sdk/full/verify_full.py --existing $out --pins BCL_PIN AOT_PIN --corelib $core

Use a different new output directory for each build. The builder stages
both profiles in a temporary directory and renames only after both pass.
The --debug-symbols option embeds /Z7 records including local paths for
private symbol analysis. Do not distribute those archives. The default
omits that option. This command does not create a signed product release.

To build a single package use tools/sdk/full_sdk.py build DEST --version
NAME --profile bcl (or bcl-aot) --corelib FILE [--debug-symbols]. To verify
use tools/sdk/full_sdk.py verify DEST --sha256 TRUSTED_PIN --corelib FILE.
The matching local_sdk.py must be next to full_sdk.py. Launch a fresh host
for every verification. No live updates or business-state migration.

External C11 and C++17 consumers

For current packages, add --cpp to the verify command to compile the same
base and extension samples in both languages. Both sets of outputs and
direct imports must match their manifests. Keep the default C11 check for
older packages that include C-only examples. Use a trusted pin recorded by
the builder and the same external CoreLib as above.

  python -B tools/sdk/full_sdk.py verify "$out/bcl-aot" --sha256 AOT_PIN --corelib $core --cpp
  python -B tests/sdk/full/verify_full.py --existing $out --pins BCL_PIN AOT_PIN --corelib $core --cpp
  python -B tests/sdk/verify_export.py "$out/bcl" --sha256 BCL_PIN --corelib $core --cpp

For an existing CMake installation built with NOVACLR_SDK_EXTENSIONS=ON,
set $prefix to the installation, $probe to the original Probe.dll and
$scalar to the exact Scalar.dll used to generate that build's AOT archive.
Run from the checkout in an x64 Developer PowerShell.

  python -B tests/host/verify_install.py --toolchain msvc --install $prefix --config Release --probe $probe --corelib $core --scalar $scalar

The installation check builds only the external hosts. A separate project
can enable LANGUAGES C CXX, use find_package(NovaCLR CONFIG REQUIRED) and
link exactly one of NovaCLR::novaclr_bcl or NovaCLR::novaclr_bcl_aot.
Each target supplies the base library and public headers. The AOT target
also supplies NOVACLR_WITH_AOT=1. Linking both profiles into one executable
is rejected during CMake generation.

Format 1 of the enclosing development manifest binds the format 3 base
manifest, the exact extension inventory, ABI and target, the normalized
public headers and symbol selection, the pinned external CoreLib, imports
and expected output. signature_sha256 is an ABI fingerprint, not a digital
signature. Old formats must use the matching old tools. An incompatible
change requires a new format, a clean rebuild and rejection tests.

The public C11 extension consumer checks truncated and duplicate CoreLib
activation, C03 field access, wrong signature and a new lifetime without
activation. The AOT build additionally rejects a mismatched module, keeps
both outputs on division by zero and verifies a return of 16 with three
compiled entries. Every invocation uses a new process. The consumer tests a
limited .NET 10 object path and an offline scalar AOT fixture only. No
browser, DHE, managed parallel entry or general BCL compatibility is implied.
