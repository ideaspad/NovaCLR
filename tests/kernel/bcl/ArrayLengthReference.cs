using System;
using Independent;

if (Environment.Version.ToString() != "10.0.14") throw new InvalidOperationException();

static void Row(Func<int, int> method, int x, int expected)
{
    if (method(x) != expected || method(x) != expected)
        throw new InvalidOperationException(method.Method.Name);
    Console.WriteLine($"Independent.Probe::{method.Method.Name}\t{x}\t{expected}");
}

foreach (int x in new[] { 0, 41, -123, int.MaxValue })
{
    Row(Probe.ReadCount, x, x & 7);
    Row(Probe.ReadLength, x, x & 7);
    Row(Probe.NativeConversion, x, x & 7);
    Row(Probe.NullReceiver, x, x < 0 ? -1 : x & 7);
    Row(Probe.Shadow, x, unchecked(x + 100));
    Row(Probe.Conditional, x, x);
    Row(Probe.NullWrite, x, (x & 1) == 0 ? 112 : 212);
    Row(Probe.NullRead, x, unchecked(x + 3));
    Row(Probe.NullCount, x, unchecked(x + 4));
    Row(Probe.NullReferenceWrite, x, unchecked(x + 56));
    Row(Probe.NullWide, x, unchecked(x + 78));
    Row(Probe.NullReferenceRead, x, unchecked(x + 9));
    Row(Probe.NullNarrow, x, unchecked(x + 2));
    Row(Probe.NullNative, x, unchecked(x + 67));
}
