using System;

public static class FailureLibrary
{
    public static int Default(int x) => throw new InvalidOperationException();

    public static int Text(int x) => throw new InvalidOperationException("library state");

    public static int NullMessage(int x) => throw new InvalidOperationException(null);

    public static int Recover(int x)
    {
        try
        {
            throw new InvalidOperationException();
        }
        catch (InvalidOperationException)
        {
            return unchecked(x + 257);
        }
    }

    public static int Next(int x) => unchecked(3 * x - 11);
}
