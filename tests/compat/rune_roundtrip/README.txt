TASK-032  Rune UTF-8 component differential

Run from the repository root in an x64 MSVC Developer PowerShell. Use a
configured Release build with NOVACLR_COMPAT_TESTS=ON, .NET 10 SDK,
Microsoft.NETCore.App 10.0.14 and Python 3.11 or later.

    cmake --build build --target compat_rune_roundtrip --parallel 1
    ctest --test-dir build -R "^compat_rune_roundtrip$" --output-on-failure

For a single-configuration Ninja build, retain the generated inputs by
passing an unused output directory.

    python -B tests/compat/rune_roundtrip/verify.py --native build/tests/compat/priority/compat_rune_roundtrip.exe --output build/rune-evidence

The driver builds Oracle.cs with one MSBuild worker, runs it with the
specified Microsoft runtime, and launches the native comparison separately.
The C++ executable checks all four Rune MemberRefs from the generator.
All four must be managed candidates with no native Rune binding. This
component compares codec_decode_utf8 and codec_encode_utf8 directly.
The public ABI exercises the original Rune CIL separately in
tests/compat/priority/Runes.cs and the bcl_audit scripts
rune_utf8_decode.py and rune_utf16_encode.py.

The 200000 input rows begin with all 65536 ordered two-byte sequences.
The others use System.Random(743), call Next(10) for the length, then
NextBytes on a nine-byte span and take that prefix. Forward and backward
decodes independently check OperationStatus, scalar and bytes consumed.
The second section enumerates U+0000 through U+10FFFF excluding surrogates.
Every scalar must match the reference UTF-8 bytes, decode in both directions,
and produce zero bytes with the native codec on a one-byte-short destination.
The independent .NET oracle also checks TryEncodeToUtf8 for each scalar.

reference.bin begins with ASCII NRU1. Each row holds a byte length, the
input, and two triples (byte status, little-endian UInt32 scalar, byte count).
Each scalar record holds a byte length and the encoded bytes. Truncation,
trailing data, missing bindings and mismatches return a nonzero exit code.
The driver retains failed inputs. Reproduce a failure by passing Oracle.dll
and reference.bin from that run to the native executable, in that order.

Historical check before decoder migration, MSVC 19.44 Release x64, .NET 10.0.14
  reference.bin SHA256 f45caed630c8bbd5a21d14ffb5f419cfec90797cf65bc993c599638f5159f7a1
  NovaCLR Rune decodes=400000 scalars=1112064 short=1112064
  Mutating the first status or the final UTF-8 byte, dropping the final byte,
  or appending a byte was rejected individually. This digest documents one
  run. Each verification still regenerates the reference from Microsoft .NET.
