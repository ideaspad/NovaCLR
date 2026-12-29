using System;
using System.Runtime.CompilerServices;
using Shared;

static class Oracle
{
    private static void Row(int image, Func<int, int> call, int input = 0)
    {
        int status = 0;
        int result;
        try { result = call(input); }
        catch (TypeInitializationException e) when (e.InnerException is DivideByZeroException)
        {
            status = 6;
            result = 111111;
        }
        Console.WriteLine($"{image} {call.Method.Name} {input} {status} {result}");
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Normal(string mode)
    {
        if (mode == "generic") Row(1, Guest.Next);
        else if (mode == "store") Row(1, Guest.Set, 31);
        else if (mode == "local") Row(0, Home.Inspect);
        else if (mode == "address") Row(1, Guest.Increment, 19);
        else if (mode == "graph") Row(1, Guest.View, 3);
        else Row(1, Guest.Read);
        Row(1, Guest.Early);
        Row(1, Guest.Read);
        Row(0, Home.Snapshot);
        Row(0, Home.Inspect);
        Row(1, Guest.Next);
        Row(1, Guest.Read);
        Row(1, Guest.Increment, 4);
        Row(1, Guest.View, 5);
        Row(0, Home.Inspect);
        Row(0, Home.Add, -3);
        Row(1, Guest.View, 2);
        Row(1, Guest.Next);
        Row(1, Guest.Read);
        Row(0, Home.Snapshot);
    }

    private static void Main(string[] args)
    {
        if (args[0] != "fault")
        {
            Normal(args[0]);
            return;
        }
        Row(1, Guest.Read);
        Row(1, Guest.Next);
        Row(1, Guest.Set, 34);
        Row(1, Guest.Increment, 4);
        Row(1, Guest.View);
        Row(1, Guest.Early);
        Row(1, Guest.Read);
    }
}
