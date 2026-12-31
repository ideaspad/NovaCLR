using System;
using Nova.Tests;

static class ExceptionWritesReference
{
    private static void Check(Func<int, int> method, int input, int expected)
    {
        int result = method(input);
        if (result != expected)
            throw new InvalidOperationException($"{method.Method.Name}({input}) = {result}, expected {expected}");
        Console.WriteLine($"{method.Method.Name},{input},{result}");
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14")
            throw new InvalidOperationException($"Unexpected Microsoft runtime {Environment.Version}");
        Check(ExceptionWrites.Partial, 1, 123456);
        Check(ExceptionWrites.Partial, 0, 123457);
        Check(ExceptionWrites.Partial, -1, 123457);
        Check(ExceptionWrites.Same, 1, 1);
        try
        {
            ExceptionWrites.Rethrow(1);
            throw new InvalidOperationException("Expected range error");
        }
        catch (IndexOutOfRangeException)
        {
            Console.WriteLine("Rethrow,1,IndexOutOfRangeException");
        }
        Check(ExceptionWrites.Rethrow, 0, 0);
        Check(ExceptionWrites.Cascade, 96, 96);
        Check(ExceptionWrites.Nested, 1, 345);
        Check(ExceptionWrites.Nested, 0, 4);
        Check(ExceptionWrites.Iterate, 0, 124);
        Check(ExceptionWrites.Iterate, 1, 1345);
        Check(ExceptionWrites.Iterate, 2, 12345);
        Check(ExceptionWrites.Suspended, 0, 12458);
        Check(ExceptionWrites.Suspended, 1, 12458);
        Check(ExceptionWrites.Suspended, 2, 123457);
        Check(ExceptionWrites.Suspended, 3, 1234567);
        Check(ExceptionWrites.Suspended, 4, 123459);
        Check(ExceptionWrites.Range, 0, 72);
        Check(ExceptionWrites.Range, -1, -12);
        Check(ExceptionWrites.Range, 2, -12);
        Check(ExceptionWrites.Range, 3, -12);
    }
}
