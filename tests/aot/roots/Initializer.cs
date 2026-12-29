using System;

// First two MethodDefs are selected for the scalar generator. The native
// test checks the identities and bindings against this exact assembly.
public static class Arithmetic
{
    public static int Route(int x, int divisor) => unchecked(Divide(x, divisor) + 1);
    public static int Divide(int x, int divisor) => x / divisor;
}

public static class Ready
{
    public static readonly int[] Values;

    static Ready()
    {
        Values = new[] { Arithmetic.Route(84, 3) };
    }
}

public static class Broken
{
    public static readonly int[] Values;

    static Broken()
    {
        Values = new[] { Arithmetic.Route(91, 0) };
    }
}

public static class Access
{
    public static int Read() => Ready.Values[0];
    public static int Fail() => Broken.Values[0];

    // Only the Microsoft reference run calls Main.
    public static int Main()
    {
        for (int i = 0; i < 2; i++)
        {
            if (Read() != 29)
                return 1;
            try
            {
                Fail();
                return 2;
            }
            catch (TypeInitializationException error) when (error.InnerException is DivideByZeroException)
            {
                Console.WriteLine("Read=29 TypeInitializationException/DivideByZeroException");
            }
        }
        return 0;
    }
}
