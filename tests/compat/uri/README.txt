TASK-045 · HTTP and HTTPS URI component

Design

Accept nullable UTF-16 text and an optional parsed absolute base. Produce
a normalized HTTP or HTTPS value, preserving the previous destination if
parsing or resolution fails. Keep the escaped path, query and fragment
distinct. Do not issue requests, resolve host names or load a platform URI
library in the native code.

1. Capture the actual .NET 10 System.Uri constructor, TryCreate and property
   behavior in a C# 14 process. Include equivalent spellings, escaped text,
   empty components, invalid authorities and relative references.
2. Implement an independent C++17 value adapter. Check scheme, authority,
   host and port, normalize dot segments, then apply component escaping.
3. Compare values and failures in a separate native process. Check that a
   failed parse preserves a previous value and successful resolution can
   replace its own base. Reject unsupported host forms explicitly.

This is a direct BCL component test. Managed method binding, object layout,
DNS, sockets, HTTP transport, WebSocket, TLS, cancellation and platform
network policy remain separate TASK-045 work.

Contract and scope

The adapter is novaclr::bcl::net10::HttpUri in src/bcl/net10/uri/uri.h.
parse models Uri(string, UriKind.Absolute). resolve models Uri(Uri,
string) with an already parsed base. Both return UriStatus and only
replace the destination on Success. ArgumentNull and Format distinguish
the two observed constructor exceptions. Unsupported denotes a component
boundary. try_create returns an empty optional on failure. A null relative
string preserves the complete base in the constructor but fails TryCreate.
An empty string succeeds on both paths.

The adapter recognizes HTTP(S), ASCII DNS names, IPv4 forms, bracketed
hexadecimal IPv6, user info and decimal ports including zero. It normalizes
default ports, dot segments and path separators. It escapes Unicode text as
UTF-8, decodes unreserved escaped ASCII and keeps escaped delimiters as data.
These are URI string operations. Do not use them to authorize requests or
determine DNS validity. Input is bounded at 65519 UTF-16 code units per
argument. Other schemes, Unicode host names, malformed UTF-16, IPv6 zones
and embedded IPv4 display forms are outside the supported subset. No claim
is made for all historical URI syntax, IRI normalization, malformed hosts,
platform file paths, or the full System.Uri API.

Reproduce from the repository root

Use Windows x64 MSVC Developer PowerShell, Ninja, CMake, Python 3.11+, SDK
10.0.403 and the named Microsoft.NETCore.App runtimes. The driver copies
the reference project into a fresh directory and clears NuGet sources.
Each command must exit 0. The CTest run uses the default net10.0 runtime.

  $build = Join-Path $env:TEMP ("uri-build-" + [guid]::NewGuid())
  cmake -S . -B $build -G Ninja -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl
  cmake --build $build --target compat_uri --parallel 2
  ctest --test-dir $build -R '^compat_uri$' --no-tests=error --output-on-failure
  $exe = Join-Path $build 'tests/compat/uri/compat_uri.exe'
  python -B tests/compat/uri/verify.py --native $exe --runtime 10.0.10
  python -B tests/compat/uri/verify.py --native $exe --runtime 10.0.14

For a retained reference, use

  $out = Join-Path $env:TEMP ("uri-ref-" + [guid]::NewGuid())
  python -B tests/compat/uri/verify.py --reference-only --runtime 10.0.14 --output $out
  & $exe "$out/oracle.txt"

On failure keep the reported work directory, original output, one-based
row number, source revision and uncommitted changes. Each tab-separated
row starts with the base and input as four hex digits per UTF-16 code unit.
An exclamation mark represents null. An empty field is an empty string.
The third field contains the exception name, OK, or TRY_FALSE for a valid
constructor result rejected by TryCreate. Successful rows then contain
AbsoluteUri, Scheme, UserInfo, Host, Port, IsDefaultPort, Authority,
AbsolutePath, Query, Fragment and PathAndQuery. The native runner checks
the same values for both creation paths and exercises in-place resolution.

Author self-check

Windows x64, MSVC 19.44.35229, /std:c++17 /O2 /W4 /WX /MP2, SDK 10.0.403,
C# 14 Release. Git base 3b234c8a32865b00aeed15e7933c849a217d358e plus local
changes in src/bcl/net10/uri and tests/compat/uri. Both reference processes
used System.Private.Uri 10.0.0.0. Both generated oracle.txt files had SHA-256
9f4d1e731c621a7b9d4b50d833f80d4296938cf8d6cf29b72fb1ade223158786.

Runtime    System.Private.Uri MVID                  Native differences
10.0.10    a3f56073-05e7-4e74-956d-1115b0a0db7a     0 / 581
10.0.14    aa1d6d94-c765-44d8-881f-2bb2d4b4c5c0     0 / 581

The 581 rows cover 373 standalone inputs and 52 relative or absolute
references against each of four bases. Constructors succeeded on 526
rows and failed on 55. TryCreate also declined four null relative inputs.
Every single escaped byte from %00 through %ff is exercised in path, query
and fragment. Earlier runs incorrectly normalized lone high bytes and
rejected a 64-character host label. The expanded corpus preserves both
cases. This evidence covers only the observed component behavior.
