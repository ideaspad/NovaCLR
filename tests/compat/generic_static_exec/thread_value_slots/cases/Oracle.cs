using System;
using System.Threading;

if (Environment.Version.ToString() != "10.0.14")
    throw new InvalidOperationException($"Unexpected runtime {Environment.Version}");

static void Check(int phase, Func<int, int> action, int x, int? expected)
{
    int? actual;
    try { actual = action(x); }
    catch (DivideByZeroException) when (expected == null) { actual = null; }
    if (actual != expected)
        throw new InvalidOperationException($"{phase} {action.Method.Name} expected {expected} got {actual}");
    Console.WriteLine($"{phase} {action.Method.Name} {x} {actual ?? 0} {(actual.HasValue ? 0 : 6)}");
}

static void Worker(ThreadStart body)
{
    var thread = new Thread(body);
    thread.Start();
    thread.Join();
}

Check(0, Probe.Count, 0, 0);
Check(0, Probe.ReadTally, 0, 0);
Check(0, Probe.StoreTally, 3, 306);
Check(0, Probe.ReadTally, 0, 306);
Check(0, Probe.Read, 0, -1);
Check(0, Probe.CopyValue, 0, -1);
Check(0, Probe.ReadTag, 0, -1);
Check(0, Probe.Direct, 0, 15112);
Check(0, Probe.First, 0, 11112);
Check(0, Probe.Count, 0, 1);
Check(0, Probe.Install, 3, 33452);
Check(0, Probe.Copy, 2, 35652);
Check(0, Probe.Read, 0, 33652);
Check(0, Probe.Alias, 4, 49442);
Check(0, Probe.CopyValue, 0, 35652);
Check(0, Probe.InstallTag, 8, 42);
Check(0, Probe.Published, 0, -1);

Worker(() =>
{
    Check(1, Probe.Count, 0, 1);
    Check(1, Probe.ReadTally, 0, 0);
    Check(1, Probe.StoreTally, -2, -204);
    Check(1, Probe.Direct, 0, -1);
    Check(1, Probe.First, 0, 11112);
    Check(1, Probe.Other, 0, 26222);
    Check(1, Probe.Second, 0, 22222);
    Check(1, Probe.Count, 0, 2);
    Check(1, Probe.Read, 0, -1);
    Check(1, Probe.CopyValue, 0, -1);
    Check(1, Probe.ReadTag, 0, -1);
    Check(1, Probe.Install, 5, 55672);
    Check(1, Probe.Copy, 3, 58872);
    Check(1, Probe.Publish, 0, 55872);
    Check(1, Probe.Read, 0, -1);
    Check(1, Probe.InstallTag, 7, 37);

    Worker(() =>
    {
        Check(2, Probe.ReadTally, 0, 0);
        Check(2, Probe.Direct, 0, -1);
        Check(2, Probe.Other, 0, -1);
        Check(2, Probe.Read, 0, -1);
        Check(2, Probe.ReadTag, 0, -1);
        Check(2, Probe.Published, 0, 55872);
        Check(2, Probe.Change, -2, 53972);
        Check(2, Probe.Install, 6, 66782);
        Check(2, Probe.InstallTag, 4, 22);
        Check(2, Probe.Copy, 1, 67982);
        Check(2, Probe.Fault, 9, null);
        Check(2, Probe.Read, 0, 99992);
    });

    Check(3, Probe.ReadTally, 0, -204);
    Check(3, Probe.CopyValue, 0, 58972);
    Check(3, Probe.Read, 0, -1);
    Check(3, Probe.Published, 0, 53972);
    Check(3, Probe.ReadTag, 0, 37);
    Check(3, Probe.Other, 0, 26222);
    Check(3, Probe.Count, 0, 2);
});

Check(4, Probe.ReadTally, 0, 306);
Check(4, Probe.Direct, 0, 15112);
Check(4, Probe.Other, 0, -1);
Check(4, Probe.First, 0, 11112);
Check(4, Probe.Second, 0, 22222);
Check(4, Probe.Published, 0, 53972);
Check(4, Probe.Read, 0, 49442);
Check(4, Probe.CopyValue, 0, 35652);
Check(4, Probe.ReadTag, 0, 42);
Check(4, Probe.Count, 0, 2);

Check(5, Probe.Import, 0, 53972);
Check(5, Probe.Published, 0, -1);
Check(5, Probe.Read, 0, 53972);
Check(5, Probe.CopyValue, 0, 35652);
Check(5, Probe.Clear, 0, -1);
Check(5, Probe.Read, 0, -1);

Check(6, Probe.ReadTally, 0, 306);
Check(6, Probe.StoreTally, 0, 0);
Check(6, Probe.Reset, 0, 2);
Check(6, Probe.Direct, 0, -1);
Check(6, Probe.Other, 0, -1);
Check(6, Probe.CopyValue, 0, -1);
Check(6, Probe.ReadTag, 0, -1);

Worker(() =>
{
    Check(7, Probe.ReadTally, 0, 0);
    Check(7, Probe.Install, 2, 22342);
    Check(7, Probe.RefAlias, 7, 78072);
    Check(7, Probe.InstallTag, 4, 22);
    Check(7, Probe.Copy, 1, 79272);
    Check(7, Probe.Read, 0, 78272);
    Check(7, Probe.ClearPart, 0, 7);
    Check(7, Probe.Read, 0, -9);
    Check(7, Probe.CopyValue, 0, 79272);
});
Check(8, Probe.ReadTally, 0, 0);
Check(8, Probe.Count, 0, 2);
Check(8, Probe.Read, 0, -1);
Check(8, Probe.ReadTag, 0, -1);
