using System;
using System.Diagnostics;
using System.Runtime;
using System.Runtime.InteropServices;
using System.Text.Json;

if (args.Length != 5) return 2;
Func<int, int, int> kernel = args[0] switch
{
    "BM-001" => Kernels.Branch,
    "BM-002" => Kernels.Arithmetic,
    "BM-003" => Kernels.Delegate,
    "BM-004" => Kernels.Allocate,
    "BM-005" => Kernels.Tick,
    _ => throw new ArgumentException("Unknown case")
};
int count = int.Parse(args[1]);
int seed = int.Parse(args[2]);
int warmup = int.Parse(args[3]);
int batches = int.Parse(args[4]);
var samples = new Sample[warmup + batches];
_ = Stopwatch.GetTimestamp();
_ = GC.GetAllocatedBytesForCurrentThread();
for (int i = 0; i < samples.Length; i++)
{
    long before = GC.GetAllocatedBytesForCurrentThread();
    long start = Stopwatch.GetTimestamp();
    int checksum = kernel(count, seed);
    long end = Stopwatch.GetTimestamp();
    long bytes = GC.GetAllocatedBytesForCurrentThread() - before;
    samples[i] = new Sample(end - start, bytes, checksum);
}
Console.WriteLine(JsonSerializer.Serialize(new {
    framework = RuntimeInformation.FrameworkDescription,
    rid = RuntimeInformation.RuntimeIdentifier,
    arch = RuntimeInformation.ProcessArchitecture.ToString(),
    server_gc = GCSettings.IsServerGC,
    frequency = Stopwatch.Frequency,
    samples
}));
return 0;

readonly record struct Sample(long ticks, long bytes, int checksum);
