using System;
using System.Threading;
using Shared;

public static class Oracle
{
    private static int phase;

    private static void Step(int image, Func<int, int> method, int input = 0, Type expected = null)
    {
        int value = 111111, status = 0;
        try
        {
            value = method(input);
            if (expected != null) throw new InvalidOperationException(method.Method.Name);
        }
        catch (Exception ex) when (ex.GetType() == expected)
        {
            status = 6;
        }
        Console.WriteLine($"{phase} {image} {method.Method.Name} {input} {status} {value}");
    }

    public static void Main()
    {
        Step(1, Home.Count);
        Step(2, Guest.Set, 3);
        Step(2, Guest.Read);
        Step(1, Home.Read);
        Step(1, Home.Count);
        Step(2, Guest.Move, -2);
        Step(2, Guest.Edit, 9);
        Step(1, Home.Saved);
        Step(2, Guest.Read);
        Step(2, Guest.SetLocal, 7);
        Step(1, Home.ReadLocal);
        Step(1, Home.ReadOther);
        Step(1, Home.Alias);
        Step(2, Guest.MoveLocal, 5);
        Step(1, Home.Label);
        Step(1, Home.Alias);
        Step(1, Home.Edit, -2);
        Step(2, Guest.Read);
        Step(2, Guest.ReadLocal);
        Step(2, Guest.Interior, 11);
        Step(1, Home.ReadLocal);
        Step(1, Home.Read);
        Step(2, Guest.Assign, 19);
        Step(1, Home.ReadLocal);
        Step(2, Guest.Frozen);
        Step(2, Guest.Twin);
        Step(2, Guest.Long, 42);
        Step(1, Home.Long);
        Step(1, Home.ReadLocal);
        Step(1, Home.Count);
        Step(1, Home.Put, -4);
        Step(2, Guest.ReadLocal);
        Step(2, Guest.Fault, 0, typeof(DivideByZeroException));
        Step(1, Home.ReadLocal);
        Step(2, Guest.Thread, 27);
        Step(2, Guest.LocalThread, 17);
        Step(1, Home.Current);
        Step(1, Home.Private);
        Step(1, Home.PrivateNode);

        phase = 1;
        var worker = new Thread(() =>
        {
            Step(1, Home.Current);
            Step(1, Home.Private);
            Step(2, Guest.Thread, 13);
            Step(2, Guest.LocalThread, 24);
            Step(1, Home.Current);
            Step(1, Home.Private);
            Step(1, Home.PrivateNode);
            Step(2, Guest.ReadLocal);
            Step(2, Guest.Read);
            Step(1, Home.Count);
        });
        worker.Start();
        worker.Join();

        phase = 2;
        Step(1, Home.Current);
        Step(1, Home.Private);
        Step(1, Home.PrivateNode);
        Step(2, Guest.ReadLocal);
        Step(2, Guest.Transfer);
        Step(0, Parts.Home.Read);
        Step(2, Guest.Read, 0, typeof(NullReferenceException));
        Step(2, Guest.Edit, 2);
        Step(0, Parts.Home.Read);
        Step(2, Guest.Release);
        Step(0, Parts.Home.Read, 0, typeof(NullReferenceException));
        Step(1, Home.Saved);
        Step(2, Guest.ReleaseFirst);
        Step(2, Guest.ReadLocal, 0, typeof(NullReferenceException));
        Step(1, Home.ReadOther);
        Step(2, Guest.Drop);
        Step(2, Guest.DropLocal);
        Step(1, Home.Count);
    }
}
