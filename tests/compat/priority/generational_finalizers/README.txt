Generation-specific finalization and weak references

From the workspace root, use an empty output path and matching Windows x64 hosts.

    python -B tests/compat/priority/generational_finalizers/verify.py `
        --plain <priority_plain.exe> --native <bcl_audit_host.exe> --output <new-dir>

Omit --output for a temporary directory. Use --reference-only in place of both host paths
to check the .NET observations alone. SDK 10.0.403 compiles both C# files using C# 14 and
the 10.0.14 reference pack. The reference program requires Microsoft.NETCore.App 10.0.14.
Both hosts consume the same DLL and input order. StaticResume depends on that order.

Each owner carries two resurrection-tracking weak references to itself. Age one or both
wrappers under a frame, a static, a boxed struct or an array before storing them in the
owner. Two external weak references observe the owner before and after finalization.
The first finalizer saves the owner. Release tests the back references and drops the
saved root. Rearm moves re-registration to Release. Cancel suppresses that registration.
A younger collection must leave older objects alone. No order is required between
unrelated finalizable objects.

For each input, XOR the input with the result to decode its observations.
The low byte covers the first finalizer and the next byte covers the second.
Each contains the owner generation, 4 for a cleared short external target, 8 for the
long external target, 16 and 32 for the two back targets and 64 for TrackResurrection.
Bits 16 through 20 report the saved owner's stamp and long target, both back targets
and success of the two retargets in Release. Negative early exits -2000 through -2009
signal a wrong call count, generation boundary or target lifetime.

The audit host checks the order of both finalizers and the intervening Release by
tracking static field writes. The two rejection cases check unsupported operands,
the unchanged output sentinel and absence of dispatch. They describe the current
interpreter boundary. The reference runtime permits these operations.

generation_store_test.cpp links against the corresponding NovaCLR library with private
headers from src. It checks promotion and field publication, nested collection while
a finalizer is running, descriptor reuse, interrupted root walks and delayed reclamation.
