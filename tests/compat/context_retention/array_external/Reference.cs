using System;
using Contracts;

internal static class Reference
{
    static void Main()
    {
        Console.WriteLine(Environment.Version);
        Console.WriteLine(ReferenceEquals(Provider.Values(), Redirect.Values()));
        Console.WriteLine(ReferenceEquals(Direct.Values(), Redirect.Values()));
        Console.WriteLine(Direct.Hold(0));
        Console.WriteLine(Direct.Hold(0));
        Console.WriteLine(Direct.Distinct(0));
        Console.WriteLine(Direct.Bounds(0));
        Console.WriteLine(Direct.Generic(0));
        Console.WriteLine(Redirect.Hold(0));
        Console.WriteLine(Redirect.Hold(0));
        Console.WriteLine(Redirect.Distinct(0));
        Console.WriteLine(Redirect.Bounds(0));
        Console.WriteLine(Redirect.Generic(0));
    }
}
