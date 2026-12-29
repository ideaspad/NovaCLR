#define DEBUG
#define TRACE
#nullable disable
using System;
using System.Diagnostics;

public static class PlatformTraceCases
{
    private static int writes, lines, flushes, closes, score;

    private sealed class Capture : TraceListener
    {
        public override void Write(string value)
        {
            ++writes;
            if (value == null) score += 32;
            if (value == "part") score += 1;
            if (value == "category: part") score += 2;
        }

        public override void WriteLine(string value)
        {
            ++lines;
            if (value == null) score += 64;
            if (value == "") score += 128;
            if (value == "line") score += 4;
            if (value == "category: line") score += 8;
            if (value == ": ") score += 16;
        }

        public override void Flush() { ++flushes; }
        public override void Close() { ++closes; }
    }

    private sealed class Reject : TraceListener
    {
        public override void Write(string value) => throw new InvalidOperationException("partial");
        public override void WriteLine(string value) => throw new InvalidOperationException("line");
    }

    public static int Dispatch(int x)
    {
        var listeners = Trace.Listeners;
        listeners.Clear();
        writes = lines = score = 0;
        listeners.Add(new Capture());
        Trace.Write("part");
        Debug.Write("part", "category");
        Trace.WriteLine("line");
        Debug.WriteLine("line", "category");
        Trace.WriteIf(false, "skip");
        Debug.WriteLineIf(false, "skip", "category");
        Trace.WriteIf(true, "part", "category");
        Debug.WriteIf(true, "part");
        Trace.WriteLineIf(true, "line", "category");
        Debug.WriteLineIf(true, "line");
        Trace.WriteLine((string)null, "");
        listeners.Clear();
        if (writes != 4 || lines != 5 || score != 46) return -1;
        return x ^ score;
    }

    public static int ObjectMessages(int x)
    {
        var listeners = Trace.Listeners;
        listeners.Clear();
        writes = lines = score = 0;
        listeners.Add(new Capture());
        Trace.Write((object)"part");
        Trace.Write((object)"part", "category");
        Trace.WriteIf(true, (object)"part");
        Trace.WriteIf(true, (object)"part", "category");
        Trace.WriteLine((object)"line");
        Trace.WriteLine((object)"line", "category");
        Trace.WriteLineIf(true, (object)"line");
        Trace.WriteLineIf(true, (object)"line", "category");
        Debug.Write((object)"part");
        Debug.Write((object)"part", "category");
        Debug.WriteIf(true, (object)"part");
        Debug.WriteIf(true, (object)"part", "category");
        Debug.WriteLine((object)"line");
        Debug.WriteLine((object)"line", "category");
        Debug.WriteLineIf(true, (object)"line");
        Debug.WriteLineIf(true, (object)"line", "category");
        listeners.Clear();
        if (writes != 8 || lines != 8 || score != 60) return -1;
        return x ^ score;
    }

    public static int NullMessages(int x)
    {
        var listeners = Trace.Listeners;
        listeners.Clear();
        writes = lines = score = flushes = 0;
        listeners.Add(new Capture());
        bool previous = Trace.AutoFlush;
        Trace.AutoFlush = true;
        Trace.Write((object)null);
        Trace.WriteLine((object)null);
        Debug.Write((object)null);
        Debug.WriteLine((object)null);
        Trace.WriteLineIf(true, (object)null, "");
        Debug.WriteIf(false, (object)null, "category");
        Trace.AutoFlush = previous;
        listeners.Clear();
        if (writes != 1 || lines != 3 || score != 240 || flushes != 5) return -1;
        return x ^ score;
    }

    public static int Collection(int x)
    {
        var listeners = Trace.Listeners;
        listeners.Clear();
        var first = new Capture();
        var next = new Capture();
        if (listeners.Add(first) != 0 || listeners.Add(first) != 1) return -1;
        listeners.Insert(1, next);
        if (listeners.Count != 3 || !listeners.Contains(next) || listeners.IndexOf(next) != 1) return -2;
        listeners.Remove(first);
        if (listeners.IndexOf(first) != 1) return -3;
        listeners.RemoveAt(0);
        if (listeners.Contains(next) || listeners.IndexOf(next) != -1 || listeners.Count != 1) return -4;
        listeners.Remove(next);
        try { listeners.RemoveAt(-1); return -5; }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName != "index") return -6; }
        try { listeners.Insert(2, next); return -7; }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName != "index") return -8; }
        listeners.Clear();
        return listeners.Count == 0 ? x ^ 77 : -9;
    }

    public static int Lifetime(int x)
    {
        var listeners = Trace.Listeners;
        listeners.Clear();
        writes = lines = flushes = closes = 0;
        listeners.Add(new Capture());
        listeners.Add(new Capture());
        bool previous = Trace.AutoFlush;
        bool useLock = Trace.UseGlobalLock;
        Trace.UseGlobalLock = false;
        Trace.AutoFlush = true;
        Trace.Write("part", "category");
        Debug.WriteLine("line");
        Trace.WriteLineIf(false, "skip");
        Trace.Flush();
        Trace.Close();
        bool options = !Trace.UseGlobalLock && Trace.AutoFlush;
        Trace.AutoFlush = previous;
        Trace.UseGlobalLock = useLock;
        if (!options || writes != 2 || lines != 2 || flushes != 6 || closes != 2 || listeners.Count != 2) return -1;
        listeners.Clear();
        return x ^ 65;
    }

    public static int Indentation(int x)
    {
        Trace.Listeners.Clear();
        int level = Trace.IndentLevel, size = Trace.IndentSize;
        Trace.IndentLevel = int.MaxValue;
        Trace.Indent();
        if (Trace.IndentLevel != 0) return -4;
        Trace.IndentLevel = -2;
        Trace.IndentSize = -3;
        if (Debug.IndentLevel != 0 || Debug.IndentSize != 0) return -1;
        Debug.IndentLevel = 2;
        Debug.IndentSize = 7;
        Trace.Indent();
        Debug.Indent();
        if (Trace.IndentLevel != 4 || Trace.IndentSize != 7) return -2;
        Trace.Unindent();
        Debug.Unindent();
        int result = Debug.IndentLevel;
        Trace.IndentLevel = level;
        Trace.IndentSize = size;
        return result == 2 ? x ^ result : -3;
    }

    public static int ListenerThrows(int x)
    {
        var listeners = Trace.Listeners;
        listeners.Clear();
        var reject = new Reject();
        listeners.Add(reject);
        listeners.Add(new Capture());
        writes = lines = 0;
        try { Debug.WriteIf(true, "part", "category"); return -1; }
        catch (InvalidOperationException e) { if (e.Message != "partial") return -2; }
        listeners.Remove(reject);
        Trace.WriteLineIf(true, "line");
        listeners.Clear();
        return writes == 0 && lines == 1 ? x ^ 93 : -3;
    }
}
