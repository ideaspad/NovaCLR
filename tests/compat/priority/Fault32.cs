#nullable disable
using System;
using System.Diagnostics;
using System.Diagnostics.SymbolStore;
using System.Runtime.CompilerServices;

public static class Fault32Cases
{
    public static int SymbolIds(int x)
    {
        int mask = 0;
        if (SymDocumentType.Text.ToString() == "5a869d0b-6611-11d3-bd2a-0000f80849bd") mask |= 1;
        if (SymLanguageType.C.ToString() == "63a08714-fc37-11d2-904c-00c04fa302a1") mask |= 2;
        if (SymLanguageType.CPlusPlus.ToString() == "3a12d0b7-c26c-11d0-b442-00a0244a1dd2") mask |= 4;
        if (SymLanguageType.CSharp.ToString() == "3f5162f8-07c6-11d3-9053-00c04fa302a1") mask |= 8;
        if (SymLanguageType.Basic.ToString() == "3a12d0b8-c26c-11d0-b442-00a0244a1dd2") mask |= 16;
        if (SymLanguageType.Java.ToString() == "3a12d0b4-c26c-11d0-b442-00a0244a1dd2") mask |= 32;
        if (SymLanguageType.Cobol.ToString() == "af046cd1-d0e1-11d2-977c-00a0c9b4d50c") mask |= 64;
        if (SymLanguageType.Pascal.ToString() == "af046cd2-d0e1-11d2-977c-00a0c9b4d50c") mask |= 128;
        if (SymLanguageType.ILAssembly.ToString() == "af046cd3-d0e1-11d2-977c-00a0c9b4d50c") mask |= 256;
        if (SymLanguageType.JScript.ToString() == "3a12d0b6-c26c-11d0-b442-00a0244a1dd2") mask |= 512;
        if (SymLanguageType.SMC.ToString() == "0d9b9f7b-6611-11d3-bd2a-0000f80849bd") mask |= 1024;
        if (SymLanguageType.MCPlusPlus.ToString() == "4b35fde8-07c6-11d3-9053-00c04fa302a1") mask |= 2048;
        if (SymLanguageVendor.Microsoft.ToString() == "994b45c4-e6e9-11d2-903f-00c04fa302a1") mask |= 4096;
        return x + mask;
    }

    public static int SymbolBytes(int x)
    {
        Guid id = x < 0 ? SymLanguageType.CSharp : SymDocumentType.Text;
        var bytes = SymLanguageType.C.ToByteArray();
        int mask = id == SymLanguageType.CSharp ? 1 : 0;
        if (id != Guid.Empty) mask |= 2;
        if (SymLanguageType.Basic != SymLanguageType.Java) mask |= 4;
        if (SymLanguageVendor.Microsoft.Equals(new Guid("994b45c4-e6e9-11d2-903f-00c04fa302a1"))) mask |= 8;
        return mask + bytes[0] * 100 + bytes[15] * 10000;
    }

    public static int Synthetic(int x)
    {
        var frame = new StackFrame("synthetic.cs", x, -4);
        int flags = frame.HasSource() && frame.GetFileName() == "synthetic.cs" ? 1 : 0;
        if (frame.GetFileLineNumber() == x && frame.GetFileColumnNumber() == -4) flags |= 2;
        if (frame.HasMethod() && frame.GetMethod().Name == nameof(Synthetic)) flags |= 4;
        var other = new StackFrame(null, -1);
        if (!other.HasSource() && other.GetFileColumnNumber() == 0 && other.GetFileLineNumber() == -1) flags |= 8;
        return flags;
    }

    public static int SingleFrame(int x)
    {
        var frame = new StackFrame("", 1, 2);
        var trace = new StackTrace(frame);
        int result = frame.HasSource() && trace.FrameCount == 1 ? 1 : 0;
        if (trace.GetFrame(-1) == null && trace.GetFrame(1) == null) result |= 2;
        if (trace.GetFrame(0) == frame) result |= 4;
        var empty = new StackTrace((StackFrame)null);
        if (empty.FrameCount == 1 && empty.GetFrame(0) == null) result |= 8;
        return x + result;
    }

    public static int CurrentFrames(int x)
    {
        var direct = new StackFrame();
        var withoutFile = new StackFrame(false);
        var skip = new StackFrame(0);
        var missing = new StackFrame(32000, false);
        int result = direct.GetMethod().Name == nameof(CurrentFrames) ? 1 : 0;
        if (direct.HasMethod() && withoutFile.HasMethod() && skip.HasMethod()) result |= 2;
        if (direct.GetMethod() == skip.GetMethod()) result |= 4;
        if (!missing.HasMethod() && !missing.HasSource()) result |= 8;
        if (missing.GetILOffset() == -1 && missing.GetNativeOffset() == -1) result |= 16;
        return x + result;
    }

    public static int CurrentTrace(int x)
    {
        var trace = new StackTrace();
        var withoutFile = new StackTrace(false);
        var none = new StackTrace(32000);
        var skipped = new StackTrace(32000, false);
        int result = trace.GetFrame(0).GetMethod().Name == nameof(CurrentTrace) ? 1 : 0;
        if (trace.GetFrame(0).GetMethod() == withoutFile.GetFrame(0).GetMethod()) result |= 2;
        if (none.FrameCount == 0 && skipped.GetFrame(0) == null) result |= 4;
        if (trace.GetFrame(0) == trace.GetFrame(0)) result |= 8;
        return result + x;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Fail() => throw new InvalidOperationException("synthetic");

    public static int ExceptionFrames(int x)
    {
        try { Fail(); }
        catch (InvalidOperationException error)
        {
            var trace = new StackTrace(error);
            var clone = new StackTrace(error, false);
            var skip = new StackTrace(error, 1);
            var next = new StackTrace(error, 2, false);
            int result = trace.FrameCount == 2 && clone.FrameCount == 2 ? 1 : 0;
            if (trace.GetFrame(0).GetMethod().Name == nameof(Fail)) result |= 2;
            if (skip.FrameCount == 1 && skip.GetFrame(0).GetMethod().Name == nameof(ExceptionFrames)) result |= 4;
            if (next.FrameCount == 0 && next.GetFrame(0) == null) result |= 8;
            return x + result;
        }
        return -1;
    }

    public static int ArgumentErrors(int x)
    {
        var error = new InvalidOperationException();
        int flags = new StackTrace(error).FrameCount == 0 ? 1 : 0;
        try { _ = new StackTrace((Exception)null); }
        catch (ArgumentNullException e) { if (e.ParamName == "e") flags |= 2; }
        try { _ = new StackTrace(error, -1); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "skipFrames") flags |= 4; }
        try { _ = new StackTrace(-1, false); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "skipFrames") flags |= 8; }
        return x + flags;
    }

    public static int MethodData(int x)
    {
        var frame = new StackFrame("local", x);
        var info = DiagnosticMethodInfo.Create(frame);
        int flags = info.Name == nameof(MethodData) ? 1 : 0;
        if (info.DeclaringTypeName == nameof(Fault32Cases)) flags |= 2;
        if (info.DeclaringAssemblyName == System.Reflection.Assembly.GetExecutingAssembly().FullName) flags |= 4;
        if (DiagnosticMethodInfo.Create(new StackFrame(32000)) == null) flags |= 8;
        if (frame.HasILOffset() && frame.GetILOffset() >= 0) flags |= 16;
        return flags + x;
    }

    private static int Increment(int x) => x + 1;

    public static int DelegateData(int x)
    {
        var callback = new Func<int, int>(Increment);
        var info = DiagnosticMethodInfo.Create(callback);
        int flags = info.Name == nameof(Increment) ? 1 : 0;
        if (info.DeclaringTypeName == nameof(Fault32Cases)) flags |= 2;
        if (info.DeclaringAssemblyName == System.Reflection.Assembly.GetExecutingAssembly().FullName) flags |= 4;
        return flags + x;
    }

    public static int NullArguments(int x)
    {
        int flags = 0;
        try { DiagnosticMethodInfo.Create((Delegate)null); }
        catch (ArgumentNullException e) { if (e.ParamName == "@delegate") flags |= 1; }
        try { DiagnosticMethodInfo.Create((StackFrame)null); }
        catch (ArgumentNullException e) { if (e.ParamName == "frame") flags |= 2; }
        try { StackFrameExtensions.HasSource(null); }
        catch (NullReferenceException) { flags |= 4; }
        return x + flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static string ReadCaller(int skip)
    {
        var frame = new StackFrame(skip, false);
        return DiagnosticMethodInfo.Create(frame).Name;
    }

    public static int Caller(int x)
    {
        int result = ReadCaller(0) == nameof(ReadCaller) ? 1 : 0;
        if (ReadCaller(1) == nameof(Caller)) result |= 2;
        if (new StackFrame(32000).HasILOffset()) return -1;
        return x + result;
    }

    private static int Last(int x) => x - 1;

    public static int Multicast(int x)
    {
        var action = new Func<int, int>(Increment);
        action += new Func<int, int>(Last);
        var info = DiagnosticMethodInfo.Create(action);
        int result = info.Name == nameof(Last) ? 1 : 0;
        if (action(x) == x - 1) result |= 2;
        return result;
    }

    public static int GuidConstants(int x)
    {
        Guid original = SymLanguageType.Pascal;
        var first = original.ToByteArray();
        first[0] = 0;
        int result = original == SymLanguageType.Pascal ? 1 : 0;
        if (Guid.Empty.ToString() == "00000000-0000-0000-0000-000000000000") result |= 2;
        if (SymLanguageType.Pascal.ToByteArray()[0] != first[0]) result |= 4;
        return result + x;
    }
}

