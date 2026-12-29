AsyncResume exercises an actual C# 14 await in finally across several
independent ABI calls. It depends on the adjacent async_deferred fixture
utilities. Use the same .NET 10 SDK and reference runtime as that test.

python -B verify.py --plain <priority_plain.exe> --native <priority_trace.exe> --output <new-directory>

Use --audit <bcl_audit_host.exe> to compare visible IL in both instrumented
hosts. Add --embedded <sessions.exe> for the v1 owner and lifetime checks.
Use --cached <previous-output> for an identical managed image, input table
and IL map. A new output directory is required for each run.

From a developer shell, build the optional sessions host with the headers
and ordinary static library from the same runtime build.

cl /nologo /std:c++17 /EHsc /O2 /MD /W4 /WX /utf-8 /I<root>\docs\contracts sessions.cpp <build>\novaclr.lib /Fe:sessions.exe

The first four cycles use synchronous cleanup with an actual suspended
body. The next nine suspend again inside the cleanup. Two independently
completed sources ensure that a Poll between publication and cleanup can
observe the incomplete outer task and its waiting ValueTask consumer.
The input and cleanup may both fail with InvalidOperationException. The
reference distinguishes a resumed original from a replacement instance.
Receiver callbacks and collections must occur at the recorded IL sites.
The ordered rows finish with a successful round after successive failures.

Wait is inserted only on NovaCLR while cleanup is pending. The four
same-length IL edits are loaded only into NovaCLR. Refusals must preserve
the output sentinel and leave the following reference operations usable.
The separate sessions test destroys a context while the input is pending,
while cleanup is pending, and after a fault. It never owns two contexts
at once. It checks stale handles, wrong-thread use and fresh static state.

The managed fixture uses existing task, GC and exception services. Its
trace shows application IL and does not add Microsoft BCL IL coverage.
It does not exercise timers, external completion threads, arbitrary object
captures, synchronization contexts or general exception serialization.
