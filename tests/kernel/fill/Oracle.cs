using System;
using K09;

if (Environment.Version.ToString() != "10.0.14") throw new InvalidOperationException();
Console.WriteLine("method,input,result");

static void Verify(Func<int, int> test, int input, int expected)
{
    int actual = test(input);
    if (actual != expected || test(input) != actual)
        throw new InvalidOperationException(test.Method.Name);
    Console.WriteLine($"{test.Method.Name},{input},{actual}");
}

foreach (int x in new[] { 41, -9, int.MaxValue })
{
    Verify(Inputs.Nested, x, unchecked(x + 15));
    Verify(Inputs.AtEnd, x, x);
    Verify(Inputs.Empty, x, x);
    Verify(Inputs.Zero, x, x);
    Verify(Inputs.Covariant, x, unchecked(x + 3));
    Verify(Inputs.Exact, x, unchecked(x + 4));
    Verify(Inputs.Mismatch, x, unchecked(x + 5));
    Verify(Inputs.Shadow, x, unchecked(x - 3));
}
foreach (int x in new[] { -1, 3, int.MaxValue })
    Verify(Inputs.BadStart, x, 14);
foreach (int x in new[] { -1, 2, int.MaxValue })
    Verify(Inputs.BadCount, x, 25);
