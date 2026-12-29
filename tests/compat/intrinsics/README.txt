TASK-016 · .NET 10/C# 14 scalar intrinsic differential

Use an isolated Release build of IntrinsicProbe.dll. Each public wrapper
accepts and returns i32, preserving the unsigned bit patterns at that boundary.
The independent Microsoft .NET reference executable reads MemberRef and
AssemblyRef metadata, checks the wrapper inventory and writes input/expected
rows. A separate native C11 process gets only the DLLs and reference rows.
Each exception must preserve the result sentinel and report its managed
exception type and original IL offset. Also test that an exception in the
second batch row preserves both outputs and that the next scalar call can
succeed. Two copies change just one public-key-token byte each, preserving
the call site and signature. Binding MathAbs through a changed System.Runtime
or ReverseSigned through a changed System.Memory must return 5 at IL_0001.
Use separate contexts with the same System.Runtime and System.Private.CoreLib
for all three copies. Missing CoreLib alone could otherwise make MathAbs fail
with the expected status even when its AssemblyRef is valid.
Never execute the changed assemblies with the Microsoft runtime.

From the checkout in an x64 MSVC Developer PowerShell, with Python 3.11+
and .NET SDK 10 installed, use fresh directories:

  $work = Join-Path $env:TEMP ("intrinsics-" + [guid]::NewGuid())
  python -B tests/compat/intrinsics/verify.py --reference-only --output $work

To compare against NovaCLR, use a separate CMake build tree:

  $build = Join-Path $env:TEMP ("intrinsics-build-" + [guid]::NewGuid())
  cmake -S . -B $build -G Ninja -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl
  cmake --build $build --target compat_intrinsics --parallel 3
  ctest --test-dir $build -R '^compat_intrinsics$' --no-tests=error --output-on-failure

Each command must exit 0. The CTest driver rebuilds in a temporary directory
and retains failed inputs. To replay saved data manually:

  $fx = "$env:ProgramFiles/dotnet/shared/Microsoft.NETCore.App/10.0.14"
  & "$build/tests/compat/intrinsics/compat_intrinsics.exe" "$work/reference/bin/Release/net10.0/IntrinsicProbe.dll" "$work/expected.txt" "$work/wrong-System.Runtime.dll" "$work/wrong-System.Memory.dll" "$fx/System.Runtime.dll" "$fx/System.Private.CoreLib.dll"

Eleven wrappers execute the supplied managed bodies through the System.Runtime
forwarders. Math and Int32 each provide Sign, Max, Min, Abs and Clamp, and
Int32 also provides CopySign. Seventeen wrappers retain their bindings.
This test checks behavior. TASK-054 records the return stream and verifies the
selected method in a separate audit host.

Each wrapper runs on 16 fixed inputs and 48 triples generated with seed
0x4E434C52. The expected.txt columns are name, arity, x, y, z, outcome
(OK or exception type), i32 result (ignored for exceptions), call offset.
Only the first arity input columns are consumed. The wrappers perform no
DivRem or BigMul calls. Both signed and unsigned ReverseEndianness overloads
are represented. The externally visible signatures use only signed i32.

Reference self-check on Windows x64 with SDK 10.0.403 and Microsoft .NET
10.0.14, C# 14 Release, completed with 28 wrappers and 1,792 rows. There
were 8 System.OverflowException, 58 System.ArgumentException and 31
System.ArgumentOutOfRangeException rows. IntrinsicProbe.dll SHA-256 was
3da0def8d700ead355e753b373901d517db98c9882936208013ccdfb51422e88.
The independent reader reported System.Runtime 10.0.0.0 b03f5f7f11d50a3a
for Math, Int32 and BitOperations and System.Memory 10.0.0.0 cc7b13ffcd2ddd51
for BinaryPrimitives. Both have neutral culture and zero flags. The driver
prints signatures and hashes on every run. Reference-only results do not
establish NovaCLR support. The native consumer must separately report all
1,792 rows, 97 exceptions and two rejected scopes.
