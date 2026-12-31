using System;
using Initializers;

static class Oracle
{
    static void Case(Func<int, int> call, int x)
    {
        Console.WriteLine($"{call.Method.Name} {x} {call(x)}");
    }

    public static void Main()
    {
        Case(Entry.NullCall, 7);
        Case(Entry.BoxOnly, 2);
        Case(Entry.Override, 5);
        Case(Entry.Relax, 6);
        Case(Entry.NewChild, 0);
        Case(Entry.NewChild, 1);
        Case(Entry.Direct, 3);
        Case(Entry.Boxed, 4);
        Case(Entry.Constrained, 5);
        Case(Entry.DefaultInt, 6);
        Case(Entry.DefaultUInt, 7);
        Case(Entry.Override, 8);
        Case(Entry.Read, 9);
        Case(Entry.Relax, 10);
        Case(Entry.BoxOnly, 1);
        Case(Entry.Int, 10);
        Case(Entry.UInt, -4);
        Case(Entry.Text, 15);
        Case(Entry.Object, 16);
        Case(Entry.Count, 0);
        Case(Entry.Int, -2);
        Case(Entry.UInt, 5);
        Case(Entry.Text, -3);
        Case(Entry.Object, -1);
        Case(Entry.DefaultInt, 8);
        Case(Entry.DefaultUInt, 9);
        Case(Entry.Count, 0);
    }
}
