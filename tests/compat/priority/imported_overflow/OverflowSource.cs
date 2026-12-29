using System;

public static class OverflowSource
{
    public static int Raise(int mode, ref int phase)
    {
        try
        {
            phase = 1;
            if (mode == 1) throw new OverflowException("counter exhausted");
            if (mode == 2) throw new OverflowException(null);
            throw new OverflowException();
        }
        finally { phase = 10 * phase + 3; }
    }

    public static bool Reject(ref int phase)
    {
        try
        {
            phase = 10 * phase + 2;
            throw new OverflowException();
        }
        finally { phase = 10 * phase + 3; }
    }

    public static int Replace(ref int phase)
    {
        try
        {
            try
            {
                phase = 1;
                throw new ArithmeticException("first failure");
            }
            finally
            {
                phase = 10 * phase + 3;
                throw new OverflowException("last failure");
            }
        }
        finally { phase = 10 * phase + 5; }
    }

    public static int Base(int x) => throw new ArithmeticException();
    public static Exception Empty(int x) => new OverflowException("");
}
