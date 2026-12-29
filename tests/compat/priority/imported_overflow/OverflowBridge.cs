using System;

public static class OverflowBridge
{
    public static int Forward(int mode, ref int phase)
    {
        try { return OverflowSource.Raise(mode, ref phase); }
        catch (ArithmeticException e) when (e is OverflowException && (phase = 10 * phase + 2) == 12)
        {
            phase = 10 * phase + 4;
            throw;
        }
        finally { phase = 10 * phase + 6; }
    }

    public static int Filter(Exception original, ref int phase)
    {
        try
        {
            try
            {
                phase = 1;
                throw original;
            }
            finally { phase = 10 * phase + 5; }
        }
        catch (InvalidOperationException e) when (e == original && OverflowSource.Reject(ref phase))
        {
            return -1;
        }
        catch (InvalidOperationException e) when (e == original && (phase = 10 * phase + 4) == 1234)
        {
            phase = 10 * phase + 6;
            throw;
        }
        finally { phase = 10 * phase + 8; }
    }
}
