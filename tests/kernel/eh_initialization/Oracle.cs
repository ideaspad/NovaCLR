using System;
using Steps;

if (Environment.Version.ToString() != "10.0.14")
    throw new InvalidOperationException();

static void Print(Func<int, int> method, int arg)
{
    Console.WriteLine($"{method.Method.Name},{arg},{method(arg)}");
}

Print(Entry.FailedFilter, 1);
Print(Entry.FailedFilter, 0);
Print(Entry.FailedFilter, 7);
Print(Entry.ReadAttempts, 0);
Print(Entry.CachedRethrow, -1);
Print(Entry.CachedRethrow, 2);
Print(Entry.CachedRethrow, -3);
Print(Entry.ReadAttempts, 1);
Print(Entry.InInitializer, 1);
Print(Entry.InInitializer, 2);
Print(Entry.ReadAttempts, 2);
Print(Entry.Replacement, 1);
Print(Entry.Replacement, -1);
Print(Entry.Replacement, -2);
Print(Entry.Replacement, 2);
Print(Entry.ReadAttempts, 3);
Print(Entry.LocalAlias, 1);
Print(Entry.LocalAlias, -1);
Print(Entry.LocalAlias, 2);
Print(Entry.Nested, 1);
Print(Entry.Nested, 0);
Print(Entry.Nested, -1);
Print(Entry.Nested, 2);
Print(Entry.ReadAttempts, 4);
Print(Entry.InCleanup, -1);
Print(Entry.InCleanup, 2);
Print(Entry.InCleanup, -3);
Print(Entry.InCleanup, 0);
Print(Entry.ReadAttempts, 5);
Print(Entry.DoubleRethrow, 0);
Print(Entry.DoubleRethrow, -1);
foreach (int input in new[] { 1, 2 })
{
    try
    {
        Entry.Escape(input);
        throw new InvalidOperationException();
    }
    catch (NullReferenceException error)
    {
        Console.WriteLine($"{nameof(Entry.Escape)},{input},{error.GetType().Name}");
    }
    Print(Entry.CheckEscaped, input);
}
Print(Entry.ReadAttempts, 6);
Print(Entry.RefOrder, 1);
Print(Entry.RefOrder, -1);
