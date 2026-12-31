using System;
using Evidence;

if (Environment.Version.ToString() != "10.0.14") throw new InvalidOperationException();

void Check(Func<int, int> method, int n, int expected)
{
    int actual = method(n);
    if (actual != expected || method(n) != actual)
        throw new InvalidOperationException(method.Method.Name);
    Console.WriteLine($"{method.Method.Name},{n},{actual}");
}

if (args.Length != 1 || args[0] is not ("ref" or "impl")) throw new ArgumentException();
Console.WriteLine("method,input,result");
foreach (int n in new[] { -8, 0, 11 })
{
    Check(Consumer.Handles, n, n < 0 ? 8 * n - 11 : n == 0 ? 73 : 8 * n + 10);
    Check(Consumer.Filtered, n, n + (n < 0 ? -3 : 1));
    Check(Consumer.Protected, n, n + n + (n < 0 ? -2 : 5));
    Check(Consumer.Cleanup, n, n + 2 - n * 3);
    Check(Consumer.Joined, n, n < 0 ? n * 2 : n * 2 + 7);
    Check(Consumer.Reverse, n, n + 1 + n + 3);
    Check(Consumer.NestedFields, n, n + n + 4 + n + 1);
    Check(Consumer.MissingPart, n, n);
    Check(Consumer.SamePart, n, args[0] == "ref" ? n : n + 1);
    Check(Consumer.Named, n, n + 1);
    Check(Consumer.Grade, n, unchecked((byte)n));
    Check(Consumer.Adjust, n, 3 * n + 3);
    Check(Consumer.Rebind, n, 3 * (n + 2) - (n + 4));
}
