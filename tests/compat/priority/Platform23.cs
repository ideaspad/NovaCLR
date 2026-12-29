#define DEBUG
#define TRACE
#nullable disable
using System;
using System.Diagnostics;

public static class Platform23Cases
{
    private static int lines;

    private sealed class Capture : TraceListener
    {
        public Capture(string name) : base(name) {}
        public override void Write(string value) {}
        public override void WriteLine(string value)
        {
            if (value == "line") ++lines;
        }
        public bool Toggle()
        {
            bool original = NeedIndent;
            NeedIndent = !original;
            return NeedIndent;
        }
    }

    public static int Names(int x)
    {
        var first = new Capture(null);
        int code = first.Name == "" ? 1 : 0;
        first.Name = "one";
        if (first.Name == "one") code |= 2;
        first.Name = null;
        if (first.Name == "") code |= 4;
        if (!first.IsThreadSafe) code |= 8;
        if (first.Toggle()) code |= 16;
        if (first.Toggle()) code |= 32;
        return code ^ x;
    }

    public static int Lookup(int x)
    {
        var list = Trace.Listeners;
        list.Clear();
        var first = new Capture("test");
        var second = new Capture("test");
        list.Add(first);
        list.Add(second);
        GC.Collect();
        int code = list["test"] == first ? 1 : 0;
        if (list["TEST"] == null) code |= 2;
        if (list[1] == second) code |= 4;
        list.Remove("absent");
        list.Remove("test");
        if (list.Count == 1 && list["test"] == second) code |= 8;
        second.Name = "next";
        if (list["next"] == second && list["test"] == null) code |= 16;
        list.Clear();
        return code ^ x;
    }

    public static int Index(int x)
    {
        var list = Trace.Listeners;
        list.Clear();
        list.Add(new Capture("zero"));
        int code;
        try { code = list[x].Name == "zero" ? 1 : 0; }
        catch (ArgumentOutOfRangeException ex) { code = ex.ParamName == "index" ? 2 : 4; }
        list.Clear();
        return code ^ x;
    }

    public static int Indent(int x)
    {
        var list = Trace.Listeners;
        list.Clear();
        int size = Trace.IndentSize, level = Trace.IndentLevel;
        var first = new Capture("first");
        int code = first.IndentSize == 4 && first.IndentLevel == 0 ? 1 : 0;
        first.IndentLevel = -2;
        if (first.IndentLevel == 0) code |= 2;
        first.IndentSize = 3;
        try { first.IndentSize = -1; }
        catch (ArgumentOutOfRangeException ex)
        {
            if (ex.ParamName == "IndentSize") code |= 4;
            if (first.IndentSize == 3) code |= 8;
        }
        Trace.IndentSize = 2;
        Trace.IndentLevel = 7;
        list.Add(first);
        if (first.IndentSize == 2 && first.IndentLevel == 7) code |= 16;
        Debug.Indent();
        if (first.IndentLevel == 8) code |= 32;
        Trace.Unindent();
        if (first.IndentLevel == 7) code |= 64;
        Trace.IndentSize = 6;
        if (first.IndentSize == 6) code |= 128;
        list.Clear();
        Trace.IndentSize = size;
        Trace.IndentLevel = level;
        return code ^ x;
    }

    public static int Print(int x)
    {
        Trace.Listeners.Clear();
        Trace.Listeners.Add(new Capture("sink"));
        lines = 0;
        Debug.Print("line");
        Trace.Listeners.Clear();
        return x ^ lines;
    }
}
