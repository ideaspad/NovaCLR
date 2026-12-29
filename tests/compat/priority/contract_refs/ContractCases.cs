using System;
using System.Diagnostics;
using System.Diagnostics.Contracts;
using System.Runtime.CompilerServices;

public static class ContractCases
{
    private sealed class StopListener : TraceListener
    {
        public override void Write(string message) => throw new InvalidOperationException("unexpected write");

        public override void WriteLine(string message)
        {
            if (message == "probe") throw new InvalidOperationException("probe");
            if (message.Contains("Precondition failed: balance  low"))
                throw new InvalidOperationException("condition");
            if (message.Contains("custom diagnostic"))
                throw new InvalidOperationException("explicit");
            throw new InvalidOperationException("unexpected line");
        }
    }

    private static bool Ready()
    {
        try { Debug.WriteLine("probe"); }
        catch (InvalidOperationException error) { return error.Message == "probe"; }
        return false;
    }

    // Only the isolated, runtime-checked reference process may call this
    // routine on .NET. Do not move this case into the shared priority oracle.
    public static int ListenerFailure(int x)
    {
        var listeners = Trace.Listeners;
        listeners.Clear();
        var sink = new StopListener();
        if (listeners.Add(sink) != 0 || !Ready()) return -1;
        try
        {
            ContractHelper.TriggerFailure(ContractFailureKind.Precondition,
                x <= 0 ? "custom diagnostic" : null, "low", "balance", null);
        }
        catch (InvalidOperationException error)
        {
            if (error.Message == "explicit") return x ^ 17;
            if (error.Message == "condition") return x ^ 31;
            return -2;
        }
        finally { listeners.Clear(); }
        return -3;
    }
}
