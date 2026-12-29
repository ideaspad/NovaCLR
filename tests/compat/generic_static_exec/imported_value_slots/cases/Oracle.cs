using System;
using System.Threading;
using Shared;

public static class Oracle
{
    private static int phase;

    private static void Step(int guest, Func<int, int> method, int input, Type fault = null)
    {
        int output = 111111;
        int status = 0;
        try
        {
            output = method(input);
            if (fault != null) throw new InvalidOperationException(method.Method.Name);
        }
        catch (Exception ex) when (ex.GetType() == fault)
        {
            status = 6;
        }
        Console.WriteLine($"{phase} {guest} {method.Method.Name} {input} {status} {output}");
    }

    public static void Main()
    {
        Step(0, Home.Count, 0);
        Step(1, Guest.Read, 0);
        Step(0, Home.Read, 0);
        Step(1, Guest.Alias, 0);
        Step(1, Guest.Edit, 5);
        Step(1, Guest.Direct, 8);
        Step(0, Home.Backup, 0);
        Step(0, Home.Alias, 0);
        Step(0, Home.Edit, -4);
        Step(1, Guest.Read, 0);
        Step(1, Guest.Label, 0);
        Step(1, Guest.Mutate, 7);
        Step(0, Home.Backup, 0);
        Step(0, Home.Read, 0);
        Step(1, Guest.Clear, 0);
        Step(1, Guest.Read, 0, typeof(NullReferenceException));
        Step(1, Guest.Label, 0);
        Step(1, Guest.Copy, 11);
        Step(1, Guest.Read, 0);
        Step(1, Guest.Frozen, 0);
        Step(1, Guest.Other, 0);
        Step(1, Guest.Pair, 93);
        Step(0, Home.Pair, 0);
        Step(1, Guest.Long, 0);
        Step(0, Home.Count, 0);
        Step(1, Guest.Stage, 27);
        Step(0, Home.Read, 0);
        Step(1, Guest.Read, 0);
        Step(0, Home.Backup, 0);
        Step(1, Guest.Thread, 24);
        Step(0, Home.LocalTag, 0);
        Step(0, Home.Local, 0);
        Step(0, Home.ShelfCount, 0);
        Step(1, Guest.Nested, 0);
        Step(0, Home.Nested, 0);
        Step(0, Home.Second, 0);
        Step(1, Guest.NestedLabel, 0);
        Step(1, Guest.NestedAlias, 11);
        Step(1, Guest.NestedTag, 4);
        Step(0, Home.Saved, 0);
        Step(0, Home.Nested, 0);
        Step(1, Guest.NestedClear, 8);
        Step(1, Guest.Nested, 0, typeof(NullReferenceException));
        Step(0, Home.Second, 0);
        Step(1, Guest.NestedLabel, 0);
        Step(1, Guest.NestedCopy, 9);
        Step(0, Home.Nested, 0);
        Step(1, Guest.NestedRestore, 12);
        Step(0, Home.Nested, 0);
        Step(1, Guest.NestedLong, 0);
        Step(0, Home.ShelfCount, 0);
        Step(1, Guest.NestedFrozen, 0);
        Step(1, Guest.NestedTwin, 0);
        Step(1, Guest.NestedThread, 27);
        Step(0, Home.NestedLocal, 0);
        Step(0, Home.NestedNode, 0);
        phase = 1;
        var worker = new Thread(() =>
        {
            Step(0, Home.LocalTag, 0);
            Step(1, Guest.Thread, 49);
            Step(0, Home.Local, 0);
            Step(1, Guest.Read, 0);
            Step(0, Home.Count, 0);
            Step(0, Home.NestedLocal, 0);
            Step(1, Guest.NestedThread, 45);
            Step(0, Home.NestedNode, 0);
            Step(1, Guest.Nested, 0);
            Step(0, Home.ShelfCount, 0);
        });
        worker.Start();
        worker.Join();
        phase = 2;
        Step(0, Home.LocalTag, 0);
        Step(0, Home.Local, 0);
        Step(0, Home.ClearLocal, 0);
        Step(0, Home.LocalTag, 0);
        Step(1, Guest.Isolate, 8);
        Step(0, Home.Read, 0);
        Step(1, Guest.Hold, 0);
        Step(0, Home.Generic, 0);
        Step(1, Guest.Drop, 13);
        Step(1, Guest.Fault, 0, typeof(DivideByZeroException));
        Step(0, Home.Read, 0);
        Step(1, Guest.Read, 0);
        Step(0, Home.Count, 0);
        Step(0, Home.NestedLocal, 0);
        Step(0, Home.NestedNode, 0);
        Step(0, Home.ResetLocal, 0);
        Step(0, Home.NestedLocal, 0);
        Step(1, Guest.NestedMove, 0);
        Step(0, Home.GenericNested, 0);
        Step(1, Guest.NestedReleaseFirst, 0);
        Step(0, Home.GenericNested, 0);
        Step(1, Guest.NestedDrop, 0);
        Step(1, Guest.NestedFault, 0, typeof(DivideByZeroException));
        Step(0, Home.Nested, 0);
        Step(1, Guest.Nested, 0);
        Step(0, Home.ShelfCount, 0);
    }
}
