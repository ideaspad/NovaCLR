using System;
using Shared;

static class Oracle
{
    private static void Row(Func<int, int> action, int value = 0)
    {
        int image = action.Method.DeclaringType == typeof(Guest) ? 1 : 0;
        int status = 0;
        int result;
        try { result = action(value); }
        catch (DivideByZeroException) { status = 6; result = 111111; }
        Console.WriteLine($"{image} {action.Method.Name} {value} {status} {result}");
    }

    private static void Main()
    {
        Row(Guest.Inspect);
        Row(Home.Make, 5);
        Row(Guest.Watch);
        Row(Guest.Inspect);
        Row(Home.Adjust, 7);
        Row(Guest.Chains);
        Row(Guest.Replace, 9);
        Row(Home.Chains);
        Row(Guest.Fault);
        Row(Home.Chains);
        Row(Home.Hide);
        Row(Guest.Alive);
        Row(Home.Reveal);
        Row(Guest.Same);
        Row(Home.HideTyped);
        Row(Guest.Alive);
        Row(Home.RevealTyped);
        Row(Guest.Same);
        Row(Guest.Hide);
        Row(Home.Clear);
        Row(Home.Alive);
        Row(Guest.Alive);
        Row(Guest.Release);
        Row(Home.Alive);
        Row(Guest.Alive);
        Row(Guest.Make, 13);
        Row(Home.Inspect);
        Row(Guest.Inspect);
        Row(Guest.Replace, 3);
        Row(Home.Chains);
        Row(Home.Clear);
        Row(Guest.Alive);
        Row(Guest.ReadFrozen, 4);
        Row(Home.ReadFrozen);
        Row(Guest.ReadFrozen, 3);
        Row(Home.ReadFrozen);
    }
}
