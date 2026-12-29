using System;

public static class PlainCases
{
    public static int Default(int x)
    {
        try
        {
            return FailureLibrary.Default(x);
        }
        catch (InvalidOperationException error)
        {
            return unchecked(error.HResult + x + error.Message.Length);
        }
    }

    public static int Text(int x)
    {
        try
        {
            return FailureLibrary.Text(x);
        }
        catch (InvalidOperationException error)
        {
            if (error.Message != "library state") return 0;
            return unchecked(error.HResult + 7 * x);
        }
    }

    public static int NullMessage(int x)
    {
        try
        {
            return FailureLibrary.NullMessage(x);
        }
        catch (InvalidOperationException error)
        {
            return unchecked(error.HResult + error.Message.Length * 37 + x);
        }
    }

    public static int Recover(int x) => FailureLibrary.Recover(x);

    public static int Unwind(int x)
    {
        int state = 0;
        try
        {
            try
            {
                return FailureLibrary.Default(x);
            }
            finally
            {
                state = FailureLibrary.Next(x);
            }
        }
        catch (InvalidOperationException)
        {
            return unchecked(state + FailureLibrary.Next(state));
        }
    }

    public static int Local(int x) => unchecked(x * 17 + 3);
}
