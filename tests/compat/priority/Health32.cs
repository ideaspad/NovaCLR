#define TRACE
#define DEBUG
#nullable disable
using System;
using System.Diagnostics;
using System.Diagnostics.Contracts;
using System.Linq;

public static class Health32Cases
{
    private static int writes, lines, flushes, closes, disposals, score;

    private sealed class Sink : TraceListener
    {
        public override void Write(string message)
        {
            ++writes;
            if (message == null) score += 1;
            if (message == "a: text") score += 2;
            if (message == "a: ") score += 4;
            if (message == "    ") score += 8;
            if (message == " ") score += 16;
            if (message == "src Warning: -17 : ") score += 32;
            if (message == " Information: 0 : ") score += 64;
            if (message == "src Error: 2 : ") score += 128;
        }

        public override void WriteLine(string message)
        {
            ++lines;
            if (message == null) score += 256;
            if (message == "") score += 512;
            if (message == ": text") score += 1024;
            if (message == "a: ") score += 2048;
            if (message == "Fail: short long") score += 4096;
            if (message == "Fail: false") score += 41;
            if (message == "Fail: ") score += 43;
            if (message == "a: 42") score += 17;
            if (message == "Fail: short") score += 8192;
            if (message == "text") score += 16384;
            if (message == "text, , 42") score += 5;
            if (message == "text, relatedActivityId=00000000-0000-0000-0000-000000000000") score += 7;
            if (message == "bad") throw new InvalidOperationException("bad");
        }

        public override void Flush() { ++flushes; }
        public override void Close() { ++closes; }

        protected override void Dispose(bool disposing) { disposals += disposing ? 1 : 10; }

        public bool Indent()
        {
            NeedIndent = true;
            WriteIndent();
            return NeedIndent;
        }
    }

    public static int Options(int x)
    {
        TraceListener sink = new Sink();
        int result = (int)sink.TraceOutputOptions;
        sink.TraceOutputOptions = (TraceOptions)(x & 63);
        var other = new Sink();
        return result + 100 * (int)other.TraceOutputOptions + (int)sink.TraceOutputOptions;
    }

    public static int BadOptions(int x)
    {
        var sink = new Sink();
        sink.TraceOutputOptions = TraceOptions.Callstack | TraceOptions.ThreadId;
        try { sink.TraceOutputOptions = (TraceOptions)(x < 0 ? -1 : 64); }
        catch (ArgumentOutOfRangeException error)
        {
            return (error.ParamName == "value" && error.ActualValue == null ? x : -1234) + (int)sink.TraceOutputOptions;
        }
        return -99;
    }

    public static int DirectString(int x)
    {
        writes = lines = score = 0;
        TraceListener sink = new Sink();
        sink.Write((string)null);
        sink.WriteLine((string)null);
        sink.Write("text", "a");
        sink.WriteLine("text", "");
        sink.Write((string)null, "a");
        sink.WriteLine((string)null, "a");
        return score + writes * 10000 + lines * 100000 + x;
    }

    public static int DirectObject(int x)
    {
        writes = lines = score = 0;
        TraceListener sink = new Sink();
        sink.Write((object)null);
        sink.WriteLine((object)null);
        sink.Write((object)"text", "a");
        sink.WriteLine((object)"text", "");
        sink.Write((object)null, "a");
        sink.WriteLine((object)null, "a");
        return score + writes * 10000 + lines * 100000 + x;
    }

    public static int DirectFailure(int x)
    {
        writes = lines = score = 0;
        TraceListener sink = new Sink();
        sink.Fail("short");
        sink.Fail("short", "long");
        return score + writes * 10000 + lines * 100000 + x;
    }

    public static int DirectLifecycle(int x)
    {
        writes = lines = flushes = closes = disposals = score = 0;
        TraceListener sink = new Sink();
        sink.Flush();
        sink.Close();
        sink.Dispose();
        sink.WriteLine("text");
        return score + disposals * 1000 + flushes * 100 + closes * 10 + lines + x;
    }

    public static int Indentation(int x)
    {
        writes = lines = score = 0;
        var sink = new Sink();
        if (sink.Indent()) return -1;
        sink.IndentLevel = (x & 3) + 1;
        if (sink.Indent()) return -2;
        sink.IndentSize = 3;
        if (sink.Indent()) return -3;
        return writes * 1000 + score;
    }

    public static int Event(int x)
    {
        writes = lines = score = 0;
        TraceListener sink = new Sink();
        sink.TraceEvent(null, "src", TraceEventType.Warning, -17, "text");
        sink.TraceEvent(null, null, TraceEventType.Information, 0);
        sink.TraceData(null, "src", TraceEventType.Error, 2, (object)"text");
        return score + writes * 10000 + lines * 100000 + x;
    }

    public static int Transfer(int x)
    {
        writes = lines = score = 0;
        TraceListener sink = new Sink();
        sink.TraceData(null, "src", TraceEventType.Error, 2, new object[] { "text", null, 42 });
        sink.TraceEvent(null, "src", TraceEventType.Warning, -17, "{0}", new object[] { "text" });
        sink.TraceTransfer(null, null, 0, "text", Guid.Empty);
        return score + writes * 10000 + lines * 100000 + x;
    }

    public static int ExceptionFlow(int x)
    {
        writes = lines = score = 0;
        TraceListener sink = new Sink();
        try { sink.WriteLine("bad"); }
        catch (InvalidOperationException e)
        {
            if (e.Message == "bad") sink.WriteLine("text");
        }
        return score + lines + x;
    }

    private static int visits;

    private static bool Positive(int i)
    {
        ++visits;
        if (i == 99) throw new InvalidOperationException("predicate");
        return i > 0;
    }

    public static int ContractRange(int x)
    {
        visits = 0;
        bool any = Contract.Exists(-3, (x & 3) + 1, new Predicate<int>(Positive));
        bool all = Contract.ForAll(1, (x & 3) + 1, new Predicate<int>(Positive));
        return visits * 100 + (any ? 10 : 0) + (all ? 1 : 0);
    }

    public static int ContractSequence(int x)
    {
        visits = 0;
        bool any = Contract.Exists(new[] { x, 1, 99 }, new Predicate<int>(Positive));
        bool all = Contract.ForAll(new[] { x, 0, 99 }, new Predicate<int>(Positive));
        return visits * 100 + (any ? 10 : 0) + (all ? 1 : 0);
    }

    public static int ContractQuery(int x)
    {
        visits = 0;
        bool all = Contract.ForAll(Enumerable.Range(2, x & 3), new Predicate<int>(Positive));
        bool any = Contract.Exists(Enumerable.Range(0, x & 3), new Predicate<int>(Positive));
        return visits * 100 + (any ? 10 : 0) + (all ? 1 : 0);
    }

    public static int ContractLimits(int x)
    {
        visits = 0;
        bool all = Contract.ForAll(int.MinValue, int.MaxValue, new Predicate<int>(Positive));
        bool any = Contract.Exists(int.MaxValue - 1, int.MaxValue, new Predicate<int>(Positive));
        return visits * 100 + (any ? 10 : 0) + (all ? 1 : 0) + x;
    }

    public static int ContractNulls(int x)
    {
        int flags = 0;
        try { Contract.Exists<int>(null, null); }
        catch (ArgumentNullException e) { if (e.ParamName == "collection") flags |= 1; }
        try { Contract.ForAll(new int[0], null); }
        catch (ArgumentNullException e) { if (e.ParamName == "predicate") flags |= 2; }
        try { Contract.Exists(1, 1, null); }
        catch (ArgumentNullException e) { if (e.ParamName == "predicate") flags |= 4; }
        try { Contract.ForAll(1, 0, null); }
        catch (ArgumentException e) { if (e.ParamName == null) flags |= 8; }
        return flags + x;
    }

    public static int ContractException(int x)
    {
        visits = 0;
        try { Contract.ForAll(new[] { 1, 99, 0 }, new Predicate<int>(Positive)); }
        catch (InvalidOperationException e) { if (e.Message == "predicate") return visits * 100 + x; }
        return -1;
    }

    public static int ContractMarkers(int x)
    {
        int result = Contract.Result<int>();
        int previous = Contract.OldValue(x);
        int value = Contract.ValueAtReturn(out x);
        return result + previous + value + x;
    }

    public static int AssertDispatch(int x)
    {
        writes = lines = flushes = score = 0;
        var listeners = Trace.Listeners;
        listeners.Clear();
        listeners.Add(new Sink());
        bool previous = Trace.AutoFlush;
        Trace.AutoFlush = true;
        Trace.Assert(x >= 0);
        Trace.Assert(x < 0, "short");
        Trace.Assert(false, "short", "long");
        Trace.Fail("short");
        Trace.Fail(null, null);
        Trace.AutoFlush = previous;
        listeners.Clear();
        return lines * 1000000 + flushes * 100000 + score;
    }

    public static int FormattedDebug(int x)
    {
        writes = lines = flushes = score = 0;
        var listeners = Trace.Listeners;
        listeners.Clear();
        listeners.Add(new Sink());
        bool previous = Trace.AutoFlush;
        Trace.AutoFlush = true;
        Debug.Print("a: {0}", new object[] { 42 });
        Debug.WriteLine("{0}", new object[] { "text" });
        Trace.AutoFlush = previous;
        listeners.Clear();
        return lines * 1000000 + flushes * 100000 + score + x;
    }

    public static int EventFormatError(int x)
    {
        writes = lines = score = 0;
        TraceListener sink = new Sink();
        try { sink.TraceEvent(null, "src", TraceEventType.Warning, -17, "{1}", new object[] { "text" }); }
        catch (FormatException) { score += 100; }
        sink.TraceData(null, "src", TraceEventType.Error, 2, (object[])null);
        sink.TraceData(null, "src", TraceEventType.Error, 2, (object)null);
        sink.TraceEvent(null, "src", TraceEventType.Warning, -17, (string)null);
        return score + writes * 10000 + lines * 100000 + x;
    }

    public static int DebugFormatError(int x)
    {
        writes = lines = flushes = score = 0;
        var listeners = Trace.Listeners;
        listeners.Clear();
        listeners.Add(new Sink());
        try { Debug.Print("{1}", new object[] { 42 }); }
        catch (FormatException) { score += 10; }
        Debug.WriteLine("{0}", new object[] { "text" });
        listeners.Clear();
        return lines * 100000 + score + x;
    }

    public static int ZeroIndent(int x)
    {
        writes = lines = score = 0;
        var sink = new Sink();
        sink.IndentSize = 0;
        sink.IndentLevel = 3;
        if (sink.Indent()) return -1;
        sink.IndentSize = 1;
        if (sink.Indent()) return -2;
        return writes * 100 + score + x;
    }
}

