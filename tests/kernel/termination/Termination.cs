using System;

namespace Nova.Tests;

// Compile to a library only. The sole execution target is NovaCLR's
// explicit refusal of the authenticated termination service.
public static class Termination
{
    private static int trace;

    public static int Probe(int value)
    {
        if (value == 0)
            return trace + 17;

        try
        {
            if (value > 0)
            {
                trace = 1;
                Environment.FailFast("NovaCLR terminal-service refusal");
            }

            trace = checked(value - 1);
        }
        catch (Exception)
        {
            trace = 3;
        }
        finally
        {
            trace += 4;
        }

        return trace;
    }
}
