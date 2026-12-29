TASK-031 · Int32 arrays, ranges, search and empty identity

Build ArrayProbe as C# 14 net10.0 Release. A Microsoft .NET 10 process
invokes every public Int32 wrapper on the real DLL, recording the packed
array contents or managed exception and the relevant Array call offset.
A separate C11 host loads the identical bytes through the public ABI and
compares each response, including diagnostic, sentinel and recovery.

The matrix covers Array.Copy(Array,Array,int) and Array.Copy(Array,int,
Array,int,int), with distinct and identical arrays. Compare every element
after overlapping shifts in both directions. Exercise Array.Clear(Array)
and Array.Clear(Array,int,int), empty arrays, null parameters, negative
indices, end positions, integer extremes and multiple invalid arguments.
The native storage unit test checks destination preservation on rejected
ranges directly. Only Int32 arrays with zero lower bound are in scope.

For Reverse, compare whole arrays and subranges through both the inferred
Reverse<int> overloads and explicit casts to System.Array. The reference
checks which overload C# selected, including the Int32 MethodSpec for the
generic calls. Include null receivers, empty arrays and odd and even counts.

For Fill<int>, observe all five array elements after both whole-array
and subrange fills. For IndexOf<int> and LastIndexOf<int>, each of the
three overloads sees repeated matches, misses and Int32 extremes. The
source is [2, Int32.MinValue, 2, Int32.MaxValue, 2]. EmptyIdentity compares
Array.Empty<int>() with another call made in a helper and with new int[0].
Its expected result is 0 for the shared, zero-length instance. The direct
storage unit also checks that caches are local to their storage owner,
survive another plan attachment and never make a foreign reference valid.

Reproduction

Start at the checkout root in x64 MSVC Developer PowerShell with Python
3.11+, Ninja and .NET SDK 10. Record revision and local edits with the log.

  $out = Join-Path $env:TEMP ("array-ref-" + [guid]::NewGuid())
  python -B tests/compat/array_ops/verify.py --reference-only --output $out

The reference prints each wrapper's IL, call offset, resolved signature,
runtime version and file digests. To run the storage and public ABI tests
in a fresh build tree, use the following commands.

  $build = Join-Path $env:TEMP ("array-build-" + [guid]::NewGuid())
  cmake -S . -B $build -G Ninja -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl
  cmake --build $build --target compat_array_ops compat_array_storage typed_storage_test --parallel 1
  ctest --test-dir $build -R '^(compat_array_ops|compat_array_storage|typed_storage_test)$' --no-tests=error --output-on-failure

The differential test creates a new reference and retains inputs on failure.
To replay the first reference directly, use

  & "$build/tests/compat/array_ops/compat_array_ops.exe" "$out/reference/bin/Release/net10.0/ArrayProbe.dll" "$out/expected.txt"

All commands must exit 0. Preserve the original failing output and inputs.

Assertions

Each ASCII row contains method, arity, three Int32 argument slots, OK or
the fully qualified exception type, result and IL offset. Ignore arguments
beyond arity. On failure require status 6, unchanged output 0x5beef00d,
the managed exception type, method and call offset in the diagnostic, and
a successful Prefix(2) returning 12000 on the same context.

The source digits 12345 make each position visible. Overlap(0,1,4) yields
11234, Overlap(1,0,4) yields 23455 and ClearRange(1,3) yields 10005.
An empty range at index 5 succeeds. Null arrays take precedence over range
errors. For Copy, a negative length or source index raises
ArgumentOutOfRangeException. The source range must fit before checking
the destination index. Overlap(5,-1,1) raises ArgumentException, while
Overlap(5,-1,0) raises ArgumentOutOfRangeException. Clear reports
IndexOutOfRangeException for both negative and oversized ranges.
ReverseAll and ReverseArrayAll yield 54321. ReverseRange(1,3) and
ReverseArrayRange(1,3) yield 14325. For Reverse, null arrays raise
ArgumentNullException, negative arguments raise ArgumentOutOfRangeException
and nonnegative out-of-bounds ranges raise ArgumentException.

FillRange(9,1,3) yields 19995. Invalid fill or search ranges raise
ArgumentOutOfRangeException. Forward search permits an empty range at
the end. Reverse search includes the starting index and visits decreasing
indices. On an empty array the allowed reverse starts are -1 and 0, with
count zero or omitted. Forward search on the same input accepts only
start 0. A missing value returns -1. Null arrays raise ArgumentNullException
before any range validation. All ranges are checked before mutation.

Reference self-check on Windows x64, SDK 10.0.403, Microsoft .NET 10.0.14,
C# 14 Release. ArrayProbe.dll SHA-256 was
14de22d4a80c6e66596f907f4cc0d36b00ee0d5df6a6fa5df02559beade22d92.
The 7020 rows include 1026 successes, 846 ArgumentNullException,
3735 ArgumentOutOfRangeException, 1235 ArgumentException and
178 IndexOutOfRangeException. The separate native run must print
NovaCLR array_ops 45 wrappers 7020 rows 5994 exceptions
