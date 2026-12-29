using System;
using System.Diagnostics;

// Only the detached state is exercised. Never start or look up an OS process.
public static class Process26Cases
{
    public static int DetachedDefaults(int x)
    {
        var process = new Process();
        if (process.EnableRaisingEvents) return x ^ 1;
        var info = process.StartInfo;
        if (info == null || info != process.StartInfo) return x ^ 2;
        return x ^ info.FileName.Length ^ info.Arguments.Length;
    }

    public static int ReplaceInfo(int x)
    {
        var first = new Process();
        var second = new Process();
        var original = first.StartInfo;
        original.FileName = "alpha";
        var shared = new ProcessStartInfo("beta");
        first.StartInfo = shared;
        if ((x & 1) != 0) second.StartInfo = first.StartInfo;
        second.StartInfo.Arguments = "two";
        shared.FileName = "changed";
        return x ^ (original.FileName.Length * 11 + first.StartInfo.Arguments.Length * 19 +
                    first.StartInfo.FileName.Length * 31 + second.StartInfo.FileName.Length);
    }

    public static int ResetState(int x)
    {
        var first = new Process();
        var second = new Process();
        first.EnableRaisingEvents = (x & 1) == 0;
        second.EnableRaisingEvents = !first.EnableRaisingEvents;
        var target = (x & 2) != 0 ? first : second;
        var info = target.StartInfo;
        info.FileName = "unstarted";
        target.Refresh();
        target.Close();
        target.Close();
        return x ^ (first.EnableRaisingEvents ? 101 : 13) ^ (second.EnableRaisingEvents ? 97 : 17)
                 ^ (info == target.StartInfo ? 0 : 83) ^ target.StartInfo.FileName.Length;
    }

    public static int NullInfo(int x)
    {
        var process = new Process();
        var original = process.StartInfo;
        try { process.StartInfo = null; return x; }
        catch (ArgumentNullException ex)
        {
            return process.StartInfo == original && ex.ParamName == "value" ? ~x : x;
        }
    }

    public static int DetachedMessage(int x)
    {
        var process = new Process();
        process.Close();
        try { return process.Id; }
        catch (InvalidOperationException ex) { return x ^ ex.Message.Length; }
    }

#pragma warning disable CS0618
    public static int BasePriority(int x)
    {
        try { _ = new Process().BasePriority; return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int ExitCode(int x)
    {
        try { _ = new Process().ExitCode; return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int Id(int x)
    {
        try { _ = new Process().Id; return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int NonpagedSystemMemorySize(int x)
    {
        try { _ = new Process().NonpagedSystemMemorySize; return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int PagedMemorySize(int x)
    {
        try { _ = new Process().PagedMemorySize; return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int PagedSystemMemorySize(int x)
    {
        try { _ = new Process().PagedSystemMemorySize; return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int PeakPagedMemorySize(int x)
    {
        try { _ = new Process().PeakPagedMemorySize; return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int PeakVirtualMemorySize(int x)
    {
        try { _ = new Process().PeakVirtualMemorySize; return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int PeakWorkingSet(int x)
    {
        try { _ = new Process().PeakWorkingSet; return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int PrivateMemorySize(int x)
    {
        try { _ = new Process().PrivateMemorySize; return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int SessionId(int x)
    {
        try { _ = new Process().SessionId; return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int HandleCount(int x)
    {
        try { _ = new Process().HandleCount; return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int VirtualMemorySize(int x)
    {
        try { _ = new Process().VirtualMemorySize; return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int WorkingSet(int x)
    {
        try { _ = new Process().WorkingSet; return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int NonpagedSystemMemorySize64(int x)
    {
        try { _ = new Process().NonpagedSystemMemorySize64; return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int PagedMemorySize64(int x)
    {
        try { _ = new Process().PagedMemorySize64; return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int PagedSystemMemorySize64(int x)
    {
        try { _ = new Process().PagedSystemMemorySize64; return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int PeakPagedMemorySize64(int x)
    {
        try { _ = new Process().PeakPagedMemorySize64; return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int PeakVirtualMemorySize64(int x)
    {
        try { _ = new Process().PeakVirtualMemorySize64; return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int PeakWorkingSet64(int x)
    {
        try { _ = new Process().PeakWorkingSet64; return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int PrivateMemorySize64(int x)
    {
        try { _ = new Process().PrivateMemorySize64; return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int VirtualMemorySize64(int x)
    {
        try { _ = new Process().VirtualMemorySize64; return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int WorkingSet64(int x)
    {
        try { _ = new Process().WorkingSet64; return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int Handle(int x)
    {
        try { _ = new Process().Handle; return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int MaxWorkingSet(int x)
    {
        try { _ = new Process().MaxWorkingSet; return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int MinWorkingSet(int x)
    {
        try { _ = new Process().MinWorkingSet; return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int MainWindowHandle(int x)
    {
        try { _ = new Process().MainWindowHandle; return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int HasExited(int x)
    {
        try { _ = new Process().HasExited; return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int PriorityBoostEnabled(int x)
    {
        try { _ = new Process().PriorityBoostEnabled; return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int Responding(int x)
    {
        try { _ = new Process().Responding; return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int MachineName(int x)
    {
        try { _ = new Process().MachineName; return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int ProcessName(int x)
    {
        try { _ = new Process().ProcessName; return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int MainWindowTitle(int x)
    {
        try { _ = new Process().MainWindowTitle; return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int StartTime(int x)
    {
        try { _ = new Process().StartTime; return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int ExitTime(int x)
    {
        try { _ = new Process().ExitTime; return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int PrivilegedProcessorTime(int x)
    {
        try { _ = new Process().PrivilegedProcessorTime; return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int TotalProcessorTime(int x)
    {
        try { _ = new Process().TotalProcessorTime; return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int UserProcessorTime(int x)
    {
        try { _ = new Process().UserProcessorTime; return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int PriorityClass(int x)
    {
        try { _ = new Process().PriorityClass; return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int WaitForExit(int x)
    {
        try { new Process().WaitForExit(); return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int WaitForInputIdle(int x)
    {
        try { new Process().WaitForInputIdle(); return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int CloseMainWindow(int x)
    {
        try { new Process().CloseMainWindow(); return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int BeginOutputReadLine(int x)
    {
        try { new Process().BeginOutputReadLine(); return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int BeginErrorReadLine(int x)
    {
        try { new Process().BeginErrorReadLine(); return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int CancelOutputRead(int x)
    {
        try { new Process().CancelOutputRead(); return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int CancelErrorRead(int x)
    {
        try { new Process().CancelErrorRead(); return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int WaitForExitWithTimeout(int x)
    {
        try { new Process().WaitForExit(x & 3); return x; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int WaitForInputIdleWithTimeout(int x)
    {
        try { new Process().WaitForInputIdle(x & 3); return x; }
        catch (InvalidOperationException) { return ~x; }
    }
#pragma warning restore CS0618
}
