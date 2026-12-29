using System;

static class Oracle
{
    static void Row(Func<int, int> method, int x = 7)
    {
        int image = method.Method.DeclaringType == typeof(Guest) ? 3 : 1;
        Console.WriteLine($"{image} {method.Method.Name} {x} {method(x)}");
    }

    public static void Main()
    {
        Row(Guest.Runs);
        Row(Guest.FirstRead);
        Row(Guest.Runs);
        Row(Guest.Aliases);
        Row(Guest.Observe);
        Row(Guest.Collect);
        Row(Guest.Same);
        Row(Guest.Collect);
        Row(Guest.Aliases);
        Row(Guest.Temporary);
        Row(Guest.Collect);
        Row(Guest.Same);
        Row(Guest.Drop);
        Row(Guest.Collect);
        Row(Guest.Snapshot);
        Row(First.Vault.Initial);
        Row(Guest.Temporary);
        Row(First.Vault.Park);
        Row(First.Vault.CollectStore);
        Row(Guest.Collect);
        Row(First.Vault.Reveal);
        Row(Guest.SameCurrent);
        Row(Guest.Drop);
        Row(Guest.Collect);
        Row(First.Vault.Release);
        Row(Guest.Collect);
        Row(Guest.Temporary);
        Row(First.Vault.ParkArray);
        Row(Guest.Collect);
        Row(First.Vault.ClearArray);
        Row(Guest.Collect);
        Row(Guest.Temporary);
        Row(First.Vault.ParkArray);
        Row(Guest.Collect);
        Row(First.Vault.ReleaseArray);
        Row(Guest.Collect);
        Row(Guest.Observe);
        Row(Guest.Collect);
        Row(Guest.Same);
        Row(Guest.Runs);
    }
}
