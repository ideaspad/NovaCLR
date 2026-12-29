using System;

static class Oracle
{
    private static void Row(Func<int, int> method, int x = 7)
    {
        try { Console.WriteLine($"{method.Method.Name} {x} {method(x)} 0"); }
        catch (MissingFieldException) { Console.WriteLine($"{method.Method.Name} {x} 0 6"); }
    }

    public static void Main()
    {
        Row(Guest.Inline);
        Row(Guest.Starts);
        Row(Guest.Right);
        Row(Guest.Starts);
        Row(Guest.Left);
        Row(Guest.Starts);
        Row(Guest.Combined);
        Row(Guest.Labels);
        Row(Guest.Narrow);
        Row(Guest.Unsigned);
        Row(Guest.PeerNumber);
        Row(Guest.PeerAttempts);
        Row(Guest.Attempts);
        Row(Guest.Number);
        Row(Guest.Wide);
        Row(Guest.Label);
        Row(Guest.Marker);
        Row(Guest.Address);
        Row(Guest.Null);
        Row(Guest.Put);
        Row(Guest.Catch);
        Row(Guest.Attempts);
        Row(Guest.Next);
        Row(Guest.Attempts);
        Row(Guest.Number, -9);
        Row(Guest.Catch, -9);
        Row(Guest.Next, -9);
        Row(Guest.Right, -9);
        Row(Guest.Starts);
    }
}
