using System;
using Edi = System.Runtime.ExceptionServices.ExceptionDispatchInfo;

public static class Blind
{
    public static int Restore(int x)
    {
        var callback = new Func<Exception, int>(Relay.Wrap);
        var inner = new Exception("entry");
        try { return Relay.Compose(callback, inner); }
        catch (West.Base) { return -201; }
        catch (Exception e) when (e.GetBaseException() == inner)
        {
            var saved = Edi.Capture(e);
            try { saved.Throw(); }
            catch (Exception copy) when (copy == e)
            {
                return copy.Source == "LayerRelay" && copy.TargetSite.Name == "Compose" &&
                    copy.Message == "relay" && copy.InnerException.Message == "west" &&
                    copy.InnerException.TargetSite == callback.Method && inner.Message == "entry" ? x ^ 59 : -202;
            }
            return -203;
        }
    }

    public static int Transit(int x)
    {
        try { return Relay.Transit(x); }
        catch (West.Base) { return -205; }
        catch (Exception e)
        {
            return e.Message == "transit" && e.InnerException.Message == "bridge" &&
                e.GetBaseException() == e.InnerException && e.Source == "LayerRelay" &&
                e.TargetSite.Name == "Transit" ? x ^ 61 : -206;
        }
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14") throw new Exception();
        foreach (var reference in typeof(Blind).Assembly.GetReferencedAssemblies())
        {
            if (reference.Name == "LayerOrigin") throw new Exception();
            Console.Error.WriteLine(reference.Name);
        }
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.Write("Blind\tRestore");
        foreach (var x in inputs) Console.Write("\t" + Restore(x));
        Console.WriteLine();
        Console.Write("Blind\tTransit");
        foreach (var x in inputs) Console.Write("\t" + Transit(x));
        Console.WriteLine();
    }
}
