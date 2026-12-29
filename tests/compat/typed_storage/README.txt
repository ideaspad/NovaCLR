TASK-027 / TASK-031 · Internal typed storage regression

Build the unit from x64 MSVC Developer PowerShell. The direct run only
needs the GC heap, storage implementation and an isolated output directory.

  $root = (Get-Location).Path
  $out = Join-Path $env:TEMP ("storage-test-" + [guid]::NewGuid())
  New-Item -ItemType Directory -Path $out
  Push-Location $out
  cl /nologo /utf-8 /MD /EHsc /std:c++17 /W4 /WX /O2 /MP1 /I "$root/src" "$root/src/gc/heap.cpp" "$root/src/vm/typed/storage.cpp" "$root/tests/compat/typed_storage/storage_test.cpp" /Fe:storage_test.exe
  .\storage_test.exe
  Pop-Location

The unit also runs as typed_storage_test in a BUILD_TESTING and
NOVACLR_COMPAT_TESTS build. Expect exit code 0 and the message
TASK-027/031 typed storage OK. Preserve failure output with source revision
and build flags. This is a C++17 component test using hand-built plans.
Managed field binding, IL verification and public execution require separate
tests.

The ordinary class layout keeps inherited fields and separates scalar words
from traced object and array references. I64 and F64 occupy two consecutive
32-bit words, low word first. F32 stores the low 32 bits and returns them
zero extended. read_bits and write_bits accept only these three kinds.
The existing read and write methods reject all three. This representation
is private to NovaCLR. It does not describe a native struct or CLR layout.

The test uses raw patterns for the highest bit of I64, negative zero,
infinities and NaN payloads. It checks neighbouring F32 values and references
after writes, conflicts on plan attachment, inheritance through an abstract
base, wrong accessors, invalid receivers, and budget exhaustion with 256 I64
fields per object. Existing tests also cover narrow scalars, boxes, repeated
plan attachment, array mutation, stale references and rejected layouts.

System.Object uses token 0 and owns no fields. Two allocations must have
different, nonzero identities. Int32 arrays also have no TypeDef, so the
array test must check the heap's array kind, including for a zero-length
array. An object field can hold either. An array field rejects a bare object.

MemberwiseClone allocates a fresh object of the receiver's actual type,
including inherited and readonly fields. Scalars and wide payloads are
copied by value, reference slots keep their original targets, even for
a reference to the source itself. Check that replacing one copied field
leaves the original unchanged and that writes through shared references
remain visible on both sides. The operation uses the object allocation
budget. The unit checks null (6), stale (3), unsupported array or box (5)
and exhausted storage (7). The managed cases in ../priority/Objects.cs
exercise constructors, identity, equality and protected cloning separately.

Independent managed reference, SDK 10.0.403, Microsoft .NET 10.0.14,
C# 14, Release, net10.0. Invoke each public static method of ObjectCases
with 0, 1, -1, Int32.MinValue, Int32.MaxValue in that order.

  NewIdentity       4   4    2            2            4
  Equality         20  27   16           16           27
  CloneFields      30  29   -9  -2147483618   2147483639
  CloneReferences  37  36  -38  -2147483611   2147483610
  CloneInherited  -54 -53   53   2147483594  -2147483595

These are reference results only. The compiler simplified ReferenceEquals
to IL comparisons and branches. This fixture exercises their semantics,
but cannot establish binding of a ReferenceEquals MemberRef. The emitted
System.Object members include .ctor(), both Equals methods and MemberwiseClone().

TASK-027 and TASK-035, stale IDs and finalization

Build typed_storage_stale with NOVACLR_COMPAT_TESTS enabled. Run
  ctest --test-dir <build> -R "^typed_storage_stale$" --output-on-failure

stale.cpp is an internal storage test. It performs 128 batches with a live root,
ordinary objects, arrays, boxed values, suppressed and pending finalizers.
Retain queued and running objects, then reject all operations on dead IDs.
This phase covers 641 distinct IDs, 1923 invalid-ID rejections and two
null-target exceptions. This test does not establish managed member coverage.

TASK-027, TASK-033 and TASK-035, object arrays and generations

The same stale.cpp executable first exercises 256 batches of Object[] stores
as the sole root. A promoted array points to an object with a finalizer,
a boxed Int32 and an Int32[]. Minor collections advance only the selected
generations. Check both promotion and per-generation collection count deltas.
Each batch replaces one of two aliases with a synthetic StringPool ID having
the same bits as the object's ID. Clearing the second alias queues that
object exactly once. A stale store must leave the string slot unchanged.
Drop the last array root and check that its string index is gone.

The GC traces actual references through allocate_ref_array and write_ref.
Strings keep their image-owned IDs in a parallel table charged to the same
allocation budget. Reclaiming an Object[] discards its table. It does not
collect the image's StringPool. Only Object, ordinary boxed primitives,
Int32[], String and null are accepted here. Nested Object[] and specialized
invocation handles cannot be stored. The local array path does not establish
support for general reference-array covariance or Object[] fields.

Direct component run from the repository root in x64 Developer PowerShell

  $out = Join-Path $env:TEMP ("array-roots-" + [guid]::NewGuid())
  New-Item -ItemType Directory -Path $out
  cl /nologo /utf-8 /MD /EHsc /std:c++17 /W4 /WX /O2 /MP1 /Isrc src/gc/heap.cpp src/vm/typed/storage.cpp src/vm/typed/finalization.cpp tests/compat/typed_storage/stale.cpp "/Fo$out/" "/Fe$out/stale.exe"
  & "$out/stale.exe"

For the managed comparison use ../priority/verify.py with the two priority
hosts. ObjectArrays.cs adds twelve public entries including null receivers,
range and allocation exceptions, mixed arrays, boxing identity, loss of the
last finalizable edge, and explicit collection. GC.GetGeneration is limited
to values represented by this heap. Generation counts come from explicit
collections in the current store. There is no automatic collection policy.

2026-12-18 author run on Windows x64 with MSVC 19.44, SDK 10.0.403 and
Microsoft.NETCore.App 10.0.14. Both independent component executables passed.
For a focused replay copy Priority.csproj, ObjectArrays.cs and the oracle
directory from ../priority into an empty directory. Copy verify.py as well
and run it against priority_plain and compat_priority from the same build.
The focused b11 hosts matched all 12 entries and 60 reference rows. The
instrumented run yielded 270 raw events. Resolving the original MemberRef
tokens against this exact DLL gave 30 calls to GC.Collect(Int32), 25 to
GC.GetGeneration(Object), 40 to GC.CollectionCount(Int32) and 5 to the
MaxGeneration getter, including the intentionally caught invalid inputs.
The SHA-256 of the focused Priority.dll was
f387351dc6c72e138d2452a1e5dcb7ec35374518bfeecc018b0a9fdd458fe43c.
The SHA-256 of cases.tsv matched on five replays and was
3a31875173d1f34a6a8741b4a892cdca9ca3911b7ef85ead1e3abf728d59250b.
These hashes apply only to this single-source build.
