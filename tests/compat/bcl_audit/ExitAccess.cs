using System;

public static class Entry
{
    public static int Read(int x) => Environment.ExitCode;

    public static int Set(int x)
    {
        Environment.ExitCode = x;
        return Environment.ExitCode;
    }

    public static int Exchange(int x)
    {
        int old = Environment.ExitCode;
        Environment.ExitCode = unchecked(~x);
        return old;
    }

    private static int Combine(int x)
    {
        Environment.ExitCode = unchecked(Environment.ExitCode + x);
        return Environment.ExitCode;
    }

    public static int Nested(int x) => unchecked(Combine(x) + Environment.ExitCode);

    public static int Sign(int x)
    {
        Environment.ExitCode = x;
        return Math.Sign(Environment.ExitCode);
    }

    public static int Caught(int x)
    {
        try
        {
            Environment.ExitCode = unchecked(x + 1);
            throw new InvalidOperationException();
        }
        catch (InvalidOperationException)
        {
            return Environment.ExitCode;
        }
    }

    public static int Fault(int x)
    {
        Environment.ExitCode = x;
        if (x < 0) throw new InvalidOperationException();
        return x;
    }

    public static int Reset(int x)
    {
        int old = Environment.ExitCode;
        Environment.ExitCode = 0;
        return old;
    }
}

internal static class Program
{
    // Run only in a fresh reference process. The terminal mode observes the
    // real process result of returning normally from a void entry point.
    private static void Main(string[] args)
    {
        if (args.Length != 1 || !OperatingSystem.IsWindows() || !Environment.Is64BitProcess)
            throw new InvalidOperationException();
        if (args[0] == "--child-result")
        {
            Entry.Set(23);
            return;
        }
        if (args[0] != "--reference" || Environment.ExitCode != 0)
            throw new InvalidOperationException();
        try
        {
            int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
            Func<int, int>[] calls = [
                Entry.Read, Entry.Set, Entry.Exchange, Entry.Read, Entry.Nested, Entry.Read,
                Entry.Sign, Entry.Caught, Entry.Read, Entry.Reset, Entry.Read
            ];
            foreach (var call in calls)
            {
                Console.Write($"Entry\t{call.Method.Name}");
                foreach (int input in inputs)
                    Console.Write($"\t{call(input)}");
                Console.WriteLine();
            }
            try
            {
                Entry.Fault(-11);
                throw new Exception("expected managed fault");
            }
            catch (InvalidOperationException)
            {
                if (Entry.Read(0) != -11) throw;
            }
        }
        finally
        {
            Environment.ExitCode = 0;
        }
    }
}
