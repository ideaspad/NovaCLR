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
        catch (ArrayTypeMismatchException) { status = 6; result = 111111; }
        Console.WriteLine($"{image} {action.Method.Name} {value} {status} {result}");
    }

    private static void Main()
    {
        Row(Guest.FrozenValue, 3);
        Row(Home.FrozenValue);
        Row(Guest.FrozenValue, 2);
        Row(Home.FrozenValue);
        Row(Guest.ReadGroup);
        Row(Home.MakeGroup, 17);
        Row(Guest.ReadGroup);
        Row(Guest.ModifyGroup, 5);
        Row(Home.ReadGroup);
        Row(Guest.MakeGroup, 28);
        Row(Home.ReadGroup);
        Row(Home.ModifyGroup, 4);
        Row(Guest.ReadGroup);
        Row(Guest.Inspect);
        Row(Home.Make, 9);
        Row(Guest.Inspect);
        Row(Guest.Watch);
        Row(Home.Alive);
        Row(Guest.WrongType, 84);
        Row(Guest.Read);
        Row(Home.Read);
        Row(Guest.Hold);
        Row(Guest.Replace, 4);
        Row(Home.Inspect);
        Row(Home.Read);
        Row(Home.Shift, 3);
        Row(Guest.Read);
        Row(Guest.Fault);
        Row(Home.Read);
        Row(Guest.Read);
        Row(Home.Clear);
        Row(Home.Alive);
        Row(Guest.Alive);
        Row(Guest.Release);
        Row(Guest.Alive);
        Row(Home.Alive);
        Row(Guest.Inspect);
        Row(Guest.Make, 15);
        Row(Home.Inspect);
        Row(Guest.Inspect);
        Row(Guest.Watch);
        Row(Guest.Replace, 6);
        Row(Home.Read);
        Row(Home.Clear);
        Row(Guest.Alive);
    }
}
