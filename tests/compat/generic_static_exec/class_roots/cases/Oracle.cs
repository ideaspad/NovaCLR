using System;
using Shared;

static class Oracle
{
    static void Row(Func<int, int> action, int value = 0)
    {
        int image = action.Method.DeclaringType == typeof(Guest) ? 1 : 0;
        int result;
        int status = 0;
        try { result = action(value); }
        catch (DivideByZeroException) { status = 6; result = 111111; }
        Console.WriteLine($"{image} {action.Method.Name} {value} {status} {result}");
    }

    static void Main(string[] args)
    {
        if (args.Length != 0)
        {
            Row(Guest.PlainShift, 4);
            Row(Home.Publish, 15);
            Row(Guest.PlainAlias);
            Row(Home.Inspect);
            Row(Guest.PlainShift, 6);
            Row(Home.PlainRead);
            Row(Home.Inspect);
            return;
        }
        Row(Guest.Inspect);
        Row(Home.Inspect);
        Row(Guest.OtherValue, 19);
        Row(Guest.Make, 7);
        Row(Home.Observe);
        Row(Home.Aliases);
        Row(Home.Inspect);
        Row(Guest.Inspect);
        Row(Guest.Shift, 4);
        Row(Home.Inspect);
        Row(Home.Shift, 5);
        Row(Guest.Inspect);
        Row(Guest.Copy, 1);
        Row(Home.Aliases);
        Row(Guest.Fault, 0);
        Row(Home.Inspect);
        Row(Guest.Remove);
        Row(Home.Alive);
        Row(Guest.Alive);
        Row(Guest.Copy);
        Row(Home.Aliases);
        Row(Guest.Drop);
        Row(Home.Alive);
        Row(Guest.Alive);
        Row(Home.Clear);
        Row(Home.Alive);
        Row(Guest.Alive);
        Row(Home.Make, 12);
        Row(Guest.Observe);
        Row(Guest.Aliases);
        Row(Guest.Shift, -3);
        Row(Home.Inspect);
        Row(Home.Alive);
        Row(Guest.Alive);
        Row(Guest.OtherValue, 99);
        Row(Guest.Retain);
        Row(Home.Clear);
        Row(Home.Alive);
        Row(Guest.Alive);
        Row(Guest.Release);
        Row(Guest.Alive);
        Row(Home.Alive);
        Row(Guest.Inspect);
        Row(Guest.ReadFrozen);
    }
}
