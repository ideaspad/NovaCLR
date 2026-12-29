Closed generic calls with explicit enum slots

Build and run the CMake test typed_enum_slots on a machine with a .NET 10 SDK and
the Microsoft.NETCore.App 10 runtime. The C consumer uses ABI v1. The C++ probe
inspects private graph and frame data. The test runner compiles C# 14 with
Roslyn and the installed reference pack. It compares public results against an
independent invocation of the same DLLs under .NET 10.

    python -B verify.py --reference-only --out NEW_DIRECTORY
    python -B verify.py --native PATH_TO_CONSUMER --frames PATH_TO_PROBE --out NEW_DIRECTORY

The output directory must be new. Omit --out to use temporary files. For a
complete native check supply both executables. The reference run records its
runtime version and actual CoreLib path. Microsoft DLLs provide type definitions
for this test. The exercised method bodies belong to the user assemblies.

Codes.dll and Mirror.dll both define Shared.Code at the same TypeDef RID with
an Int32 backing field. Shared.Peer has a different RID in the same assembly.
Leaf.dll contains overloaded generic methods using these explicit enums and the
other seven integer backing types. One method has only a named local. Another
uses an enum TypeDef from its own module. Relay.dll introduces a second frame,
a closed generic owner and method variables. Caller.dll invokes both paths.

Calendar<T>.PickDay<U> closes T and U with the two Shared.Code declarations and
uses explicit System.DayOfWeek or System.DateTimeKind slots. The probe checks
that these names resolve through System.Runtime into two separate TypeDefs in
the registered System.Private.CoreLib. Loading the facade alone must fail.
The consumer retries unchanged handles after each registration.

Two replacement controls alter only Leaf.dll. STRICT tightens a generic constraint
and WRONG changes a parameter to the identically named enum from Mirror.dll.
The reference observes VerificationException and MissingMethodException. Public
native calls must fail with status 5 and preserve the output buffer. The probe
also checks individual binding reasons, frame ownership on reload, same-width
substitutions, malformed value__ storage, and swapped nested targets. The native
consumer retries the unaffected Shared.Code overload before and after a rejection
of the malformed Mirror.dll copy. Guard uses a non-enum struct. It is valid
under .NET and outside the scope of this projection.
