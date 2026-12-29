#nullable disable
using System;
using System.Diagnostics;
using System.Diagnostics.Tracing;
using System.Diagnostics.Contracts;
using System.Diagnostics.SymbolStore;

public static class Streaming32Cases
{
    private const string Trace = "1234567890abcdef1234567890abcdef";
    private const string Span = "1234567890abcdef";
    private const string Parent = "00-" + Trace + "-" + Span + "-03";

    public static int TraceText(int x)
    {
        var id = ActivityTraceId.CreateFromString(Trace);
        var twin = ActivityTraceId.CreateFromString(Trace);
        var other = ActivityTraceId.CreateFromString("1234567890abcdef1234567890abcde0");
        int score = id.ToHexString() == Trace ? 1 : 0;
        if (id.ToString() == Trace) score |= 2;
        if (id.Equals(twin) && id == twin && id != other) score |= 4;
        if (default(ActivityTraceId).ToString() == "00000000000000000000000000000000") score |= 8;
        return x + score;
    }

    public static int SpanText(int x)
    {
        var id = ActivitySpanId.CreateFromString(Span);
        var twin = ActivitySpanId.CreateFromString(Span);
        var other = ActivitySpanId.CreateFromString("1234567890abcde0");
        int score = id.ToHexString() == Span ? 1 : 0;
        if (id.ToString() == Span) score |= 2;
        if (id.Equals(twin) && id == twin && id != other) score |= 4;
        if (default(ActivitySpanId).ToString() == "0000000000000000") score |= 8;
        return x + score;
    }

    public static int ByteFields(int x)
    {
        var data = new byte[16];
        data[0] = (byte)x;
        data[15] = 0xab;
        var trace = ActivityTraceId.CreateFromBytes(data);
        var span = ActivitySpanId.CreateFromBytes(data.AsSpan(8, 8));
        data[15] = 3;
        var output = new byte[20];
        trace.CopyTo(output.AsSpan(1, 16));
        span.CopyTo(output.AsSpan(11, 8));
        return output[1] + 300 * output[16] + 10000 * output[18];
    }

    public static int Utf8(int x)
    {
        var trace = ActivityTraceId.CreateFromUtf8String("1234567890ABCDEF1234567890abcdef"u8);
        var span = ActivitySpanId.CreateFromUtf8String("1234567890abcdef"u8);
        return x + (trace.ToHexString() == Trace ? 1 : 0) + (span.ToHexString() == Span ? 2 : 0);
    }

    public static int Defaults(int x)
    {
        var trace = ActivityTraceId.CreateFromBytes(new byte[16]);
        var span = ActivitySpanId.CreateFromBytes(new byte[8]);
        int result = trace == default ? 1 : 2;
        if (span != default) result |= 4;
        if (span.ToHexString() == default(ActivitySpanId).ToHexString()) result |= 8;
        return x + result;
    }

    public static int Invalid(int x)
    {
        int flags = 0;
        try { ActivityTraceId.CreateFromString("00000000000000000000000000000000"); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "idData") flags |= 1; }
        try { ActivitySpanId.CreateFromString("1234567890ABCDEF"); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "idData") flags |= 2; }
        try { ActivityTraceId.CreateFromBytes(new byte[17]); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "idData") flags |= 4; }
        try { ActivitySpanId.CreateFromUtf8String("short"u8); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "idData") flags |= 8; }
        return x + flags;
    }

    public static int CopyLengths(int x)
    {
        var span = ActivitySpanId.CreateFromString(Span);
        var shortTarget = new byte[3];
        var longTarget = new byte[9];
        span.CopyTo(shortTarget);
        try { span.CopyTo(longTarget); }
        catch (IndexOutOfRangeException) { return x + shortTarget[2] + 1000 * longTarget[7]; }
        return -1;
    }

    public static int ContextRead(int x)
    {
        var value = ActivityContext.Parse(Parent, "state");
        int score = (int)value.TraceFlags;
        if (value.TraceId.ToHexString() == Trace) score += 10;
        if (value.SpanId.ToHexString() == Span) score += 20;
        if (value.TraceState == "state" && !value.IsRemote) score += 40;
        return x + score;
    }

    public static int ContextWrite(int x)
    {
        var trace = ActivityTraceId.CreateFromString(Trace);
        var span = ActivitySpanId.CreateFromString(Span);
        bool remote = x < 0;
        var first = new ActivityContext(trace, span, (ActivityTraceFlags)3, "value", remote);
        var second = new ActivityContext(trace, span, (ActivityTraceFlags)3, "value", !remote);
        var parsed = ActivityContext.Parse(Parent, "value");
        int result = first.Equals(parsed) ? 1 : 0;
        if (first == parsed) result |= 2;
        if (first != second) result |= 4;
        if (first.IsRemote) result |= 8;
        return result;
    }

    public static int TryContext(int x)
    {
        if (!ActivityContext.TryParse(Parent, null, x < 0, out var context)) return -1;
        int result = context.IsRemote ? 8 : 4;
        if (ActivityContext.TryParse(null, null, out context)) return -2;
        if (context == default) result |= 1;
        if (ActivityContext.TryParse(Parent, "tag", out context) && !context.IsRemote) result |= 2;
        return result;
    }

    public static int InvalidParent(int x)
    {
        int score = 0;
        try { ActivityContext.Parse(null, null); }
        catch (ArgumentNullException e) { if (e.ParamName == "traceParent") score |= 1; }
        try { ActivityContext.Parse("bad", "state"); }
        catch (ArgumentException e) { if (e.ParamName == null) score |= 2; }
        if (!ActivityContext.TryParse("ff-" + Trace + "-" + Span + "-01", null, out _)) score |= 4;
        if (!ActivityContext.TryParse("01-" + Trace + "-0000000000000000-01", null, out _)) score |= 8;
        if (!ActivityContext.TryParse(Parent + "-extra", null, out _)) score |= 16;
        if (ActivityContext.TryParse("01-" + Trace + "-" + Span + "-ff", null, out var value))
            score += (int)value.TraceFlags;
        return x + score;
    }

    public static int Tokens(int x)
    {
        var first = new SymbolToken(x);
        var twin = new SymbolToken(x);
        var other = new SymbolToken(~x);
        int result = first.GetToken() == x && first.GetHashCode() == x ? 1 : 0;
        if (first == twin && first != other && first.Equals(twin)) result |= 2;
        if (first.Equals((object)twin) && !first.Equals((object)x)) result |= 4;
        return result;
    }

    public static int Links(int x)
    {
        var ctx = ActivityContext.Parse(Parent, "state");
        var first = new ActivityLink(ctx);
        var second = new ActivityLink(ctx);
        var other = new ActivityLink(default);
        int result = first.Context == ctx ? 1 : 0;
        if (first.Equals(second) && first == second && first != other) result |= 2;
        if (first.Equals((object)second) && !first.Equals((object)ctx)) result |= 4;
        if (other == default) result |= 8;
        return result + x;
    }

    public static int Boxes(int x)
    {
        var ctx = ActivityContext.Parse(Parent, "state");
        var span = ctx.SpanId;
        var trace = ctx.TraceId;
        object boxed = ctx;
        int result = ctx.Equals(boxed) && ctx == (ActivityContext)boxed ? 1 : 0;
        if (span.Equals((object)ctx.SpanId) && !span.Equals((object)trace)) result |= 2;
        if (trace.Equals((object)ctx.TraceId) && !trace.Equals((object)span)) result |= 4;
        if (object.Equals(boxed, (object)ActivityContext.Parse(Parent, "state"))) result |= 8;
        if (boxed is ActivityContext && !(boxed is ActivityTraceId)) result |= 16;
        return result + x;
    }

    public static int Options(int x)
    {
        var options = new EventSourceOptions
        {
            Level = (EventLevel)(x & 255), Opcode = (EventOpcode)((x + 9) & 255),
            Keywords = (EventKeywords)(0x100000000L + x), Tags = (EventTags)(x ^ 37),
            ActivityOptions = (EventActivityOptions)(x ^ 123)
        };
        var copy = options;
        options.Level = EventLevel.Error;
        options.Tags = EventTags.None;
        int flags = (int)copy.Level + 1000 * (int)copy.Opcode;
        if ((long)copy.Keywords == 0x100000000L + x) flags |= 1 << 20;
        if ((int)copy.Tags == (x ^ 37)) flags |= 1 << 21;
        if ((int)copy.ActivityOptions == (x ^ 123)) flags |= 1 << 22;
        return flags + (int)options.Tags + (int)options.Level;
    }

    public static int OptionErrors(int x)
    {
        var options = new EventSourceOptions();
        options.Level = EventLevel.Warning;
        options.Opcode = EventOpcode.Stop;
        int score = 0;
        try { options.Level = (EventLevel)256; }
        catch (OverflowException) { score |= 1; }
        try { options.Opcode = (EventOpcode)(-1); }
        catch (OverflowException) { score |= 2; }
        return x + score + 10 * (int)options.Level + 100 * (int)options.Opcode;
    }

    public static int ContractDetails(int x)
    {
        var cause = new InvalidOperationException("inner");
        var item = new ContractFailedEventArgs((ContractFailureKind)x, "details", "ready", cause);
        int result = (int)item.FailureKind == x ? 1 : 0;
        if (item.Condition == "ready" && item.Message == "details") result |= 2;
        if (item.OriginalException == cause && item.OriginalException.Message == "inner") result |= 4;
        if (!item.Handled && !item.Unwind) result |= 8;
        return result;
    }

    public static int ContractStates(int x)
    {
        var item = new ContractFailedEventArgs(ContractFailureKind.Assert, null, null, null);
        var other = new ContractFailedEventArgs(ContractFailureKind.Assume, "other", "guard", null);
        if (item.Message != null || item.Condition != null || item.OriginalException != null) return -1;
        item.SetHandled();
        item.SetHandled();
        if (!item.Handled || item.Unwind) return -2;
        item.SetUnwind();
        other.SetUnwind();
        int result = item.Handled && item.Unwind ? 1 : 0;
        if (!other.Handled && other.Unwind) result |= 2;
        return x + result;
    }

    private static ActivityContext LocalCopy(ActivityContext value)
    {
        return new ActivityContext(value.TraceId, value.SpanId, value.TraceFlags, value.TraceState, value.IsRemote);
    }

    public static int ContextCopies(int x)
    {
        if (!ActivityContext.TryParse(Parent, "state", x < 0, out var original)) return -1;
        var copy = LocalCopy(original);
        var changed = new ActivityContext(copy.TraceId, copy.SpanId, copy.TraceFlags, "", copy.IsRemote);
        int result = copy == original && changed != copy ? 1 : 0;
        object boxed = copy;
        if (ActivityContext.TryParse("", null, out copy)) return -2;
        if (copy == default && original.Equals(boxed)) result |= 2;
        try { _ = (ActivityLink)boxed; }
        catch (InvalidCastException) { result |= 4; }
        return x + result;
    }

    public static int ParentComponents(int x)
    {
        int score = 0;
        if (ActivityContext.TryParse("fe!" + Trace + "!" + Span + "!10", "ok", out var c))
            score += (int)c.TraceFlags;
        if (!ActivityContext.TryParse("FE-" + Trace + "-" + Span + "-03", null, out _)) score |= 1;
        if (!ActivityContext.TryParse("00-" + Trace + "-" + Span + "-F3", null, out _)) score |= 2;
        if (!ActivityContext.TryParse("00-00000000000000000000000000000000-" + Span + "-01", null, out _))
            score |= 4;
        return x + score;
    }
}

