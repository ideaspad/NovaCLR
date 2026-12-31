using System;
using Reentry;

static class Oracle
{
    static void Case(Func<int, int> call, int x)
    {
        Console.WriteLine($"{call.Method.Name} {x} {call(x)}");
    }

    public static void Main()
    {
        Case(Entry.Forward, 1);
        Case(Entry.Reverse, 2);
        Case(Entry.Forward, 3);
        Case(Entry.Reverse, 4);
        Case(Entry.Ping, 5);
        Case(Entry.Fail, 6);
        Case(Entry.Retry, 7);
        Case(Entry.Recover, 8);
        Case(Entry.Retry, 9);
        Case(Entry.Other, 10);
        Case(Entry.Other, 11);
        Case(Entry.Independent, 12);
        Case(Entry.Recover, 13);
        Case(Entry.Fail, 14);
        Case(Entry.Retry, 15);
        Case(Entry.Ping, 16);
        Case(Entry.Lazy, 0);
        Case(Entry.Ping, 17);
        Case(Entry.Lazy, 1);
        Case(Entry.Separate, 1);
        Case(Entry.Separate, 0);
        Case(Entry.Ping, 18);
        Case(Entry.Retry, 0);
        Case(Entry.Around, 1);
        Case(Entry.Around, 2);
        Case(Entry.Fresh, 3);
        Case(Entry.Inside, 4);
        Case(Entry.Fresh, 5);
        Case(Entry.Succeed, 6);
        Case(Entry.Inside, 7);
        Case(Entry.Fresh, 8);
    }
}

