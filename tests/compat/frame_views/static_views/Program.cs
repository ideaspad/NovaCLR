using System;
using System.Globalization;
using System.Linq;
using System.Threading;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (Environment.Version.ToString() != "10.0.14") throw new InvalidOperationException();
int[] inputs = { 0, 1, -1, int.MinValue, int.MaxValue };
foreach (var run in new Func<int, int>[] { ViewStatics.SuspendedStore, ViewStatics.SuspendedFilter })
{
    Console.WriteLine($"ViewStatics\t{run.Method.Name}\t" + string.Join("\t", inputs.Select(run)));
}

foreach (int x in inputs)
{
    int prime = StaticProbe.Prime(x);
    int stored = StaticProbe.Store(x);
    if (stored != StaticProbe.Read(x) || StaticProbe.Prime(x) != prime)
        throw new InvalidOperationException();
    int filtered = StaticProbe.Filter(x);
    int replaced = StaticProbe.Read(x);
    int worker = 0, fresh = 0;
    var thread = new Thread(() =>
    {
        fresh = StaticProbe.Read(x);
        StaticProbe.Prime(x);
        worker = StaticProbe.Store(x);
    });
    thread.Start();
    thread.Join();
    if (worker != stored || StaticProbe.Read(x) != replaced || StaticProbe.Clear(x) != fresh
        || StaticProbe.Starts != 2)
        throw new InvalidOperationException();
    Console.WriteLine($"probe\t{x}\t{prime}\t{stored}\t{filtered}\t{replaced}\t{fresh}");
}
