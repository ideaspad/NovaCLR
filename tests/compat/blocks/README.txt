TASK-031 / TASK-051 · Frame-owned local byte blocks

Design

A single FrameBlocks object belongs to one typed execution. Nonzero frame
IDs identify the owning frame. localloc uses a monotonic, execution-local
UInt32 block ID and a UInt64 byte count. No native address enters a Value.
A zero allocation returns ID 0. Each nonempty allocation starts zeroed.
Charge payload plus 192 logical bytes per live allocation for bookkeeping,
including both indices. The shared limit is 16 MiB. Frame cleanup refunds
the charge and invalidates every block in the frame, including on unwind.
The executor must call release for each frame exit.

Validate both complete ranges before copying or forming an offset address.
Read and write 1, 2, 4 or 8 little-endian bytes without alignment assumptions.
A narrow write keeps low bits. A read returns unsigned bits. copy accepts
overlap and fill repeats a byte. ID 0 only describes an empty range at
offset zero. A stale nonzero ID is invalid even for an empty operation.
Throw StorageError with status 3 for invalid accesses and 7 for exhaustion.
Test the component independently of IL decoding and managed execution.

offset validates a live starting address, accepts a signed delta as a
64-bit two's-complement bit pattern and checks its magnitude before adding
or subtracting. Callers sign extend narrow operands. A pointer one byte
past the last valid byte may represent an empty range. Moving beyond that
position or before byte zero fails with status 3, including deltas whose
low 32 bits would otherwise look valid. validate_i32_span checks four
bytes per element without truncating the product. Negative element counts
raise status 6 with System.ArgumentOutOfRangeException. Insufficient storage
is a rejected address range with status 3.

Reproduction

Start at the checkout root in x64 MSVC Developer PowerShell with CMake,
Ninja and Python 3.11+. Configure a new build directory outside the tree.

  $build = Join-Path $env:TEMP ("blocks-build-" + [guid]::NewGuid())
  cmake -S . -B $build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl
  cmake --build $build --target compat_blocks --parallel 1
  ctest --test-dir $build -R '^compat_blocks$' --no-tests=error --output-on-failure

All commands must exit 0. The test prints TASK-031/051 frame blocks OK.
Preserve the source revision, local changes, configuration and failing
assertion with its original line number for any discrepancy.

The unit checks independently specified byte patterns, narrow writes,
unaligned access, exact budget boundaries, a nested frame's release,
stale and unknown IDs, offset and length overflow and destination integrity
on error. It tries every legal source, destination and length combination
on two eight-byte ranges, both aliased and disjoint. The 570 copies use a
fixed snapshot of bytes 0 through 7 as the expected source.

This is an execution-internal byte store. It does not provide native pointer
access, lifetime verification or references to managed objects. The executor
owns address arithmetic, rejection of escaping addresses and frame cleanup.
End-to-end IL execution needs separate evidence.

Author self-check on Windows x64 with MSVC 19.44.35229 at Git base
3b234c8a32865b00aeed15e7933c849a217d358e plus local changes. Compiled
src/vm/typed/blocks.cpp and tests/compat/blocks/blocks_test.cpp directly
with /I src /std:c++17 /EHsc /utf-8 /W4 /WX /MP2. Both /MD /O2 and
/MDd /Od /RTC1 produced the expected line and exited 0.

After adding checked pointer offsets and Int32 span ranges, the extended
unit passed in a separate MSVC Release build with --parallel 1 and CTest.
See ../block_exec/README.txt for the Roslyn stackalloc input and separate
public ABI differential.
