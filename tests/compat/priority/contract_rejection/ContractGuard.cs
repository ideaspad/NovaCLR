#define DEBUG
using System.Diagnostics;
using System.Diagnostics.Contracts;
using System.Runtime.CompilerServices;

// This private test library has no managed entry point. Never run it on a
// framework CLR. The verifier submits the image only to the two NovaCLR hosts.
public static class ContractGuard
{
    private static int deliveries;

    private sealed class ReturningListener : TraceListener
    {
        public override void Write(string message) { }
        public override void WriteLine(string message)
        {
            if (message.Length != 0) ++deliveries;
        }
    }

    public static int Empty(int x)
    {
        Trace.Listeners.Clear();
        ContractHelper.TriggerFailure(ContractFailureKind.Assert, "missing listener", null, null, null);
        return x;
    }

    public static int Returning(int x)
    {
        Trace.Listeners.Clear();
        Trace.Listeners.Add(new ReturningListener());
        ContractHelper.TriggerFailure(ContractFailureKind.Assert, "normal return", null, null, null);
        return x;
    }

    public static int Control(int x)
    {
        var listeners = Trace.Listeners;
        listeners.Clear();
        deliveries = 0;
        if (listeners.Add(new ReturningListener()) != 0) return -1;
        Debug.WriteLine("healthy");
        listeners.Clear();
        return x ^ deliveries;
    }
}
