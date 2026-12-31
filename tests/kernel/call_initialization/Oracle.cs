using System;
using Pending;

if (Environment.Version.ToString() != "10.0.14") throw new InvalidOperationException();

static void Test(Func<int, int> method, int input, int expected)
{
    int actual = method(input);
    if (actual != expected) throw new Exception($"{method.Method.Name} {actual} expected {expected}");
    Console.WriteLine($"{method.Method.Name},{input},{actual}");
}

Test(Entry.Override, 5, 5);
Test(Entry.Direct, 7, 3107);
Test(Entry.Direct, -3, 5097);
Test(Entry.Boxed, 9, 7209);
Test(Entry.Constrained, 2, 9302);
Test(Entry.DefaultBody, 11, 11411);
Test(Entry.Override, 4, 404);
Test(Entry.Failure, 1, 13101);
Test(Entry.Failure, -5, 14095);

Test(Entry.Alias, 17, 1017);
Test(Entry.Alias, -11, 189);
Test(Entry.VirtualFailure, 13, 2413);
Test(Entry.VirtualFailure, -7, 2393);
