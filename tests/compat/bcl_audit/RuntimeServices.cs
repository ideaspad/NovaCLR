using System;
using System.Runtime;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

public static class Entry
{
    public static int JitBytesGlobal(int x) => JitInfo.GetCompiledILBytes(false) >= 0 ? x : ~x;

    public static int JitBytesThread(int x) => JitInfo.GetCompiledILBytes(true) >= 0 ? x : ~x;

    public static int JitMethodsGlobal(int x) => JitInfo.GetCompiledMethodCount(false) >= 0 ? x : ~x;

    public static int JitMethodsThread(int x) => JitInfo.GetCompiledMethodCount(true) >= 0 ? x : ~x;

    public static int JitDynamic(int x)
    {
        bool current = (x & 1) != 0;
        long bytes = JitInfo.GetCompiledILBytes(current);
        long methods = JitInfo.GetCompiledMethodCount(current);
        long allBytes = JitInfo.GetCompiledILBytes(false);
        long allMethods = JitInfo.GetCompiledMethodCount(false);
        return bytes >= 0 && methods >= 0 && bytes <= allBytes && methods <= allMethods ? x : ~x;
    }

    public static int JitConsistent(int x)
    {
        bool compiled = RuntimeFeature.IsDynamicCodeCompiled;
        long bytes = JitInfo.GetCompiledILBytes(x != 0);
        long methods = JitInfo.GetCompiledMethodCount(x != 0);
        bool ok = compiled ? (bytes > 0 && methods > 0) : (bytes == 0 && methods == 0);
        return ok ? x : ~x;
    }

    public static int JitRawBytes(int x) => unchecked((int)JitInfo.GetCompiledILBytes(x != 0));

    public static int JitRawMethods(int x) => unchecked((int)JitInfo.GetCompiledMethodCount(x != 0));

    public static int ComCleanup(int x) => Marshal.AreComObjectsAvailableForCleanup() ? ~x : x;

    public static int ComBoolean(int x) => Marshal.AreComObjectsAvailableForCleanup() ? 1 : 0;

    private static int Helper(int x)
    {
        long bytes = JitInfo.GetCompiledILBytes(x != 0);
        long methods = JitInfo.GetCompiledMethodCount(x == 0);
        bool com = Marshal.AreComObjectsAvailableForCleanup();
        return bytes >= 0 && methods >= 0 && !com ? Math.Sign(x) : 99;
    }

    public static int Combined(int x)
    {
        int previous = Environment.ExitCode;
        int sign = Helper(x);
        return Environment.ExitCode == previous ? sign : -99;
    }

    public static int CaughtAround(int x)
    {
        long before = JitInfo.GetCompiledILBytes(false);
        bool comBefore = Marshal.AreComObjectsAvailableForCleanup();
        try
        {
            long methods = JitInfo.GetCompiledMethodCount(true);
            if (before >= 0 && methods >= 0 && !comBefore)
                throw new InvalidOperationException();
            return ~x;
        }
        catch (InvalidOperationException)
        {
            long after = JitInfo.GetCompiledILBytes(true);
            bool comAfter = Marshal.AreComObjectsAvailableForCleanup();
            return after >= 0 && !comAfter ? x : ~x;
        }
    }

    private static int GenericRead<T>(int x)
    {
        long bytes = JitInfo.GetCompiledILBytes(x != 0);
        long methods = JitInfo.GetCompiledMethodCount(x == 0);
        bool com = Marshal.AreComObjectsAvailableForCleanup();
        return bytes >= 0 && methods >= 0 && !com ? x : ~x;
    }

    public static int GenericCaller(int x) => GenericRead<int>(x);

    public static int WithExitCode(int x)
    {
        int old = Environment.ExitCode;
        Environment.ExitCode = x;
        long bytes = JitInfo.GetCompiledILBytes(x != 0);
        long methods = JitInfo.GetCompiledMethodCount(x == 0);
        bool com = Marshal.AreComObjectsAvailableForCleanup();
        int current = Environment.ExitCode;
        Environment.ExitCode = old;
        return bytes >= 0 && methods >= 0 && !com && current == x ? x : ~x;
    }
}

internal static class Program
{
    public static void Main()
    {
        if (!Environment.Is64BitProcess)
            throw new PlatformNotSupportedException();
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Func<int, int>[] calls = [
            Entry.JitBytesGlobal, Entry.JitBytesThread,
            Entry.JitMethodsGlobal, Entry.JitMethodsThread,
            Entry.JitDynamic, Entry.JitConsistent,
            Entry.ComCleanup, Entry.ComBoolean,
            Entry.Combined, Entry.CaughtAround,
            Entry.GenericCaller, Entry.WithExitCode,
        ];
        foreach (var call in calls)
        {
            Console.Write("Entry\t" + call.Method.Name);
            foreach (int x in inputs)
                Console.Write("\t" + call(x));
            Console.WriteLine();
        }
    }
}
