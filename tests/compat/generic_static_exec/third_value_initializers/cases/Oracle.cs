using System;
using System.Threading;
using Shared;

public static class Oracle
{
    private static int phase;

    private static void Step(int image, Func<int, int> method, int input = 0, Type expected = null)
    {
        int result = 111111;
        int status = 0;
        try
        {
            result = method(input);
            if (expected != null) throw new InvalidOperationException(method.Method.Name);
        }
        catch (Exception error) when (error.GetType() == expected)
        {
            if (error is TypeInitializationException && error.InnerException is not DivideByZeroException)
                throw;
            status = 6;
        }
        Console.WriteLine($"{phase} {image} {method.Method.Name} {input} {status} {result}");
    }

    public static void Main()
    {
        Step(1, Home.Count);
        Step(2, Guest.Read);
        Step(1, Home.Count);
        Step(2, Guest.Start);
        Step(2, Guest.Copy);
        Step(1, Home.Read);
        Step(1, Home.Copy);
        Step(1, Home.Label);
        Step(1, Home.Alias);
        Step(2, Guest.Alias);
        Step(1, Home.Current);
        Step(1, Home.LocalRoot);
        Step(1, Home.Changes);
        Step(2, Guest.Trigger, 3);
        Step(1, Home.Cached);
        Step(1, Home.Read);
        Step(1, Home.Copy);
        Step(1, Home.Changes);
        Step(2, Guest.Trigger, -2);
        Step(2, Guest.Wide, 4);
        Step(2, Guest.Wide, -2);
        Step(2, Guest.Edit, 5);
        Step(2, Guest.Alias);
        Step(1, Home.LocalRoot);
        Step(2, Guest.Other);
        Step(2, Guest.Long);
        Step(1, Home.Count);

        phase = 1;
        var worker = new Thread(() =>
        {
            Step(2, Guest.Local);
            Step(1, Home.Current);
            Step(2, Guest.Work, 7);
            Step(1, Home.Current);
            Step(1, Home.LocalRoot);
            Step(2, Guest.Read);
            Step(2, Guest.Alias);
            Step(1, Home.Count);
        });
        worker.Start();
        worker.Join();

        phase = 2;
        Step(2, Guest.Local);
        Step(1, Home.Current);
        Step(1, Home.LocalRoot);
        Step(2, Guest.Read);
        Step(2, Guest.Fail, 0, typeof(TypeInitializationException));
        Step(1, Home.Fails);
        Step(1, Home.Saved);
        Step(2, Guest.Saved);
        Step(2, Guest.Fail, 0, typeof(TypeInitializationException));
        Step(1, Home.Fail, 0, typeof(TypeInitializationException));
        Step(1, Home.Fails);
        Step(2, Guest.FailLong);
        Step(1, Home.Fails);
        Step(2, Guest.Fail, 0, typeof(TypeInitializationException));
        Step(2, Guest.Saved);
        Step(1, Home.Fails);
        Step(2, Guest.Drop, 17);
        Step(1, Home.Cached);
        Step(2, Guest.Read, 0, typeof(NullReferenceException));
        Step(2, Guest.ClearCached, 23);
        Step(1, Home.Changes);
        Step(1, Home.Count);
    }
}
