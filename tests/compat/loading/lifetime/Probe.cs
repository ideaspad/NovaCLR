using System;
using System.IO;
using Linked;

public static class Probe
{
    public static int Read(int value) => MiddleInit.Read(value);
    public static int Fail(int value) => MiddleFailure.Read(value);

    // Only Read and Fail above are entered by NovaCLR. The .NET process
    // independently reports the initializer token, result and cached cause.
    public static void Main(string[] args)
    {
        const int argument = 11;
        int result = Read(argument);
        TypeInitializationException first = Failure();
        TypeInitializationException second = Failure();
        if (first.InnerException is not OverflowException ||
            !ReferenceEquals(first.InnerException, second.InnerException))
        {
            throw new InvalidDataException("inconsistent type initializer failure");
        }
        int token = typeof(MiddleFailure).TypeInitializer.MetadataToken;
        File.WriteAllText(args[0], FormattableString.Invariant(
            $"{argument} {result} {token} {first.InnerException.GetType().Name}\n"));
    }

    private static TypeInitializationException Failure()
    {
        try
        {
            Fail(1);
        }
        catch (TypeInitializationException error)
        {
            return error;
        }
        throw new InvalidDataException("expected a failing initializer");
    }
}
