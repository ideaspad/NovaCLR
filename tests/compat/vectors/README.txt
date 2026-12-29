TASK-031 / TASK-050 · single-dimensional Int32 arrays and managed addresses

The scope is the public i32 invocation path. Array references, addresses of
locals, and ref parameters stay inside the verified managed call graph.
No native pointer, array or byref crosses the public C ABI. This subset
does not test Span, multidimensional arrays, ref returns, GC relocation,
or general C# compatibility.

Plan

1. Compile VectorProbe.cs as an isolated net10.0 C# 14 Release library,
   with no array initializer data or compiler-generated bulk copies.
2. Run a separate Microsoft .NET reference. Inspect the emitted instructions
   and signatures, exercise zeroed arrays, stores, element and local
   addresses, aliased and distinct ref parameters, and array length.
3. Save scalar results and the managed exception types for matching inputs.
   Cover bounds at both ends, empty arrays and null receivers. Use the
   offending instruction in each wrapper as the independent IL offset.
4. In another process load the same bytes with NovaCLR, then free the input.
   Resolve only i32 wrappers and compare every return, failure location,
   untouched output sentinel and recovery call through the public C11 API.
   A missing wrapper, unexpected rejection or differing result fails the run.

Reproduce from the checkout using Python 3.11+, .NET SDK 10 and an x64
MSVC Developer PowerShell. Use new directories outside the source tree.

  $out = Join-Path $env:TEMP ("vector-oracle-" + [guid]::NewGuid())
  python -B tests/compat/vectors/verify.py --reference-only --output $out

For the native differential build the target in a separate tree. The CTest
driver rebuilds the same reference, retaining its directory on failure.

  $build = Join-Path $env:TEMP ("vector-build-" + [guid]::NewGuid())
  cmake -S . -B $build -G Ninja -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl
  cmake --build $build --target compat_vectors --parallel 3
  ctest --test-dir $build -R '^compat_vectors$' --no-tests=error --output-on-failure

To reuse the first input, run the same native test directly:

  & "$build/tests/compat/vectors/compat_vectors.exe" "$out/reference/bin/Release/net10.0/VectorProbe.dll" "$out/expected.txt"

Each command must exit 0. The text rows contain method, arity, three i32
argument slots, OK or a fully qualified exception type, result and original
method-relative IL location. Ignore arguments beyond arity and the result
column on faults. A zero-parameter NullLength receives a null argument
pointer. On a managed exception expect status 6, result 0x5beef00d left
unchanged, and the method, exception type and IL location in the diagnostic.
Length(2) must still succeed after every exception.

The oracle checks decoded IL, including ldloca.s in Local and ldind.i4 and
stind.i4 in the byref helpers. Alias(0,x) passes the same address twice
and observes unchecked(x+1). Alias(1,x) passes distinct addresses and
observes x. Alias takes two addresses, only the second index is variable.
Null array cases use both ordinary and extreme indices to check exception
precedence. Negative lengths are tested with -1 only, no oversized allocation.

Reference self-check on Windows x64, .NET SDK 10.0.403, Microsoft .NET
10.0.14, C# 14 Release. VectorProbe.dll SHA-256 was
902a1196ff5dd6fd6698260f3a2d29104b6858fb0f5ac4c1a5ba4678883bdfc8.
The 420 reference rows have 143 successes, 254 IndexOutOfRangeException,
22 NullReferenceException and 1 OverflowException. The native comparison
is separate. Its expected output is
NovaCLR vectors 10 wrappers 420 rows 277 exceptions
