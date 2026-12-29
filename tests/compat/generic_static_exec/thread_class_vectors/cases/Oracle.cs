using System;
using System.Threading;

if (Environment.Version.ToString() != "10.0.14")
    throw new InvalidOperationException($"Unexpected runtime {Environment.Version}");

static void Step(int phase, Func<int, int> action, int x, int? expected)
{
    int? actual;
    try { actual = action(x); }
    catch (TypeInitializationException error) when (expected == null && error.InnerException is DivideByZeroException)
    {
        actual = null;
    }
    if (actual != expected)
        throw new InvalidOperationException($"{phase} {action.Method.Name} expected {expected} got {actual}");
    Console.WriteLine($"{phase} {action.Method.Name} {x} {actual ?? 0} {(actual.HasValue ? 0 : 6)}");
}

static void Worker(ThreadStart body)
{
    var worker = new Thread(body);
    worker.Start();
    worker.Join();
}

Step(0, Probe.StartsAndVisits, 0, 0);
Step(0, Probe.Read, 0, 1111);
Step(0, Probe.First, 0, 102);
Step(0, Probe.StartsAndVisits, 0, 11);
Step(0, Probe.Indirect, 1, -1);
Step(0, Probe.Ref, 7, 707);
Step(0, Probe.Published, 0, -1);
Step(0, Probe.Local, 6, 12);

Worker(() =>
{
    Step(1, Probe.Read, 0, -1);
    Step(1, Probe.First, 0, 102);
    Step(1, Probe.Other, 0, 1212);
    Step(1, Probe.Second, 0, 204);
    Step(1, Probe.StartsAndVisits, 0, 22);
    Step(1, Probe.Local, 0, -1);
    Step(1, Probe.Indirect, 1, -1);
    Step(1, Probe.Ref, 19, 1919);
    Step(1, Probe.Publish, 0, 19);
    Step(1, Probe.Ref, 20, 2020);
    Step(1, Probe.Local, 17, 34);
    Worker(() =>
    {
        Step(2, Probe.Read, 0, -1);
        Step(2, Probe.Other, 0, -1);
        Step(2, Probe.Second, 0, 204);
        Step(2, Probe.First, 0, 102);
        Step(2, Probe.Local, 0, -1);
        Step(2, Probe.Published, 3, 22);
        Step(2, Probe.Ref, 33, 3333);
        Step(2, Probe.Local, 10, 20);
    });
    Step(3, Probe.Read, 0, 2020);
    Step(3, Probe.Other, 0, 1212);
    Step(3, Probe.Indirect, 1, 2222);
    Step(3, Probe.Local, 0, 34);
});

Step(4, Probe.Read, 0, 1111);
Step(4, Probe.Other, 0, -1);
Step(4, Probe.First, 0, 102);
Step(4, Probe.Second, 0, 204);
Step(4, Probe.StartsAndVisits, 0, 22);
Step(4, Probe.Indirect, 1, 707);
Step(4, Probe.Local, 0, 12);
Step(4, Probe.Published, 0, 22);
Step(4, Probe.Import, 0, 22);
Step(4, Probe.Published, 0, -1);
Step(4, Probe.Imported, 0, 22);

Step(5, Probe.Clear, 0, 22);
Step(5, Probe.Read, 0, -1);
Step(5, Probe.Other, 0, -1);
Step(5, Probe.Local, 0, -1);
Step(5, Probe.Imported, 0, -1);
Step(5, Probe.Indirect, 1, -1);
Step(5, Probe.StartsAndVisits, 0, 22);

Worker(() =>
{
    Step(6, Probe.Fail, 0, null);
    Step(6, Probe.Tries, 0, 1);
    Step(6, Probe.Fail, 7, null);
    Step(6, Probe.Recover, 7, 12);
    Step(6, Probe.Tries, 0, 2);
});
Step(7, Probe.Fail, 3, null);
Step(7, Probe.Recover, 3, 12);
Step(7, Probe.Tries, 0, 2);

Worker(() =>
{
    Step(8, Probe.Nested, 0, 1313);
    Step(8, Probe.StartsAndVisits, 0, 33);
    Step(8, Probe.MoveNested, 5, 18);
    Step(8, Probe.Nested, 0, -1);
    Step(8, Probe.MoveNested, 0, 18);
});
Step(9, Probe.Nested, 0, -1);
Step(9, Probe.MoveNested, 0, -1);
Step(9, Probe.StartsAndVisits, 0, 33);
