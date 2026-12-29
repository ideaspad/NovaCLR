TASK-031 · Array-backed Span<int> and ReadOnlySpan<int> slices

Design

1. Build a C# 14 net10.0 Release library containing public Int32 wrappers.
   Only scalar inputs and outputs cross the C ABI. Arrays, span locals and
   element addresses remain in each managed call.
2. Run a separate Microsoft .NET 10 process on this library. Save the actual
   result or exception type of every invocation. Decode the call sites in
   the same DLL to identify the failing instruction for each negative case.
3. Exercise both span types with one- and two-argument Slice, IsEmpty,
   Length, indexers and constructors over arrays. Nested slices must respect
   the parent's length and offset. Mutations through a child must reach the
   original array, and a read-only view must observe subsequent array writes.
   Distinguish empty views over null, zero-sized and ordinary arrays.
4. Load the same bytes with NovaCLR in a C11 process. Compare scalar results,
   exception type, wrapper name, IL offset and unchanged result on failure.
   Exercise recovery after every exception. Any mismatch fails the test.

This subset covers managed Int32 arrays. It does not exercise stackalloc,
unsafe pointers, other element types, span escape analysis or GC relocation.

Reproduction

Use Python 3.11+, .NET SDK 10 and x64 MSVC Developer PowerShell. Start at
the checkout root. Keep the checkout revision and local changes with the
test log. The reference can run before building the runtime.

  $out = Join-Path $env:TEMP ("slice-ref-" + [guid]::NewGuid())
  python -B tests/compat/span_slice/verify.py --reference-only --output $out

To run both processes from CTest, build the dedicated executable.

  $build = Join-Path $env:TEMP ("slice-build-" + [guid]::NewGuid())
  cmake -S . -B $build -G Ninja -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl
  cmake --build $build --target compat_span_slice --parallel 3
  ctest --test-dir $build -R '^compat_span_slice$' --no-tests=error --output-on-failure

Alternatively, replay the first reference directly.

  & "$build/tests/compat/span_slice/compat_span_slice.exe" "$out/reference/bin/Release/net10.0/SliceProbe.dll" "$out/expected.txt"

Every command must exit 0. The driver prints the SDK, runtime, wrapper IL,
member signatures and SHA-256 digests. Failures retain the input directory.
Keep the original output and failing row when reporting a discrepancy.

Assertions

Each ASCII row has method, arity, two Int32 slots, OK or managed exception
type, result and wrapper-relative IL offset. The second argument slot is
unused for arity one. On exception require status 6, unchanged 0x5beef00d,
and matching type, method and offset in the diagnostic. Tail(2) must then
succeed with 4 on the same context.

Each pair of wrappers uses identical inputs for both span types. Tail(6),
Null(0) and Empty(0) produce -1 for empty views. NullRange accepts only
start 0 and length 0. Range selects from six elements with distinct markers
at indices 1, 3 and 5. Window starts with Slice(1, 3), then tests both
arguments of another Slice, including Int32 extremes. Only the second call
can throw. Window(3, 0) is empty and Window(3, 1) exceeds the parent.
Alias writes through a child starting at original index 3. ReadOnlyAlias
reads both child elements after the backing array changes. Index 2 exceeds
the child even though element 5 exists in the array.

Reference self-check on Windows x64, SDK 10.0.403, Microsoft .NET 10.0.14,
C# 14 Release. SliceProbe.dll SHA-256 was
24df7fdbcd3936ffe6de52191c00571e1cac5aa01619134967a2d5c113027072.
The 864 rows include 120 successes, 696 ArgumentOutOfRangeException
and 48 IndexOutOfRangeException. The separate native run must print
NovaCLR span_slice 14 wrappers 864 rows 744 exceptions
