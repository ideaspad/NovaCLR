using System;
using System.Diagnostics;
using System.Diagnostics.Contracts;
using System.Diagnostics.Tracing;

// Only metadata instances are used. No debugger activation or event emission.
public static class Diagnostics28Cases
{
    public static int EventDefaults(int x)
    {
        var e = new EventAttribute(x);
        if (e.Level != EventLevel.Informational || e.Keywords != EventKeywords.None ||
            e.Message != null || e.Opcode != EventOpcode.Info || e.Task != EventTask.None) return 7;
        if (e.Tags != EventTags.None || e.Channel != EventChannel.None || e.Version != 0 ||
            e.ActivityOptions != EventActivityOptions.None) return 11;
        return e.EventId;
    }

    public static int EventOptions(int x)
    {
        var a = new EventAttribute(1);
        var b = new EventAttribute(2);
        var e = (x & 1) == 0 ? a : b;
        e.Level = (EventLevel)x;
        e.Channel = (EventChannel)x;
        e.ActivityOptions = (EventActivityOptions)x;
        e.Task = (EventTask)x;
        e.Opcode = (EventOpcode)x;
        e.Tags = (EventTags)x;
        e.Version = (byte)x;
        return unchecked((int)e.Level + (int)e.Channel * 3 + (int)e.ActivityOptions * 7 +
            (int)e.Task * 11 + (int)e.Opcode * 17 + (int)e.Tags * 31 + e.Version * 47 +
            (int)a.Channel * 53 + (int)b.Opcode * 97);
    }

    public static int EventText(int x)
    {
        var e = new EventAttribute(x);
        e.Message = "event message";
        int length = e.Message.Length;
        e.Message = null;
        return e.Message == null ? x ^ length : -1;
    }

    public static int EventBits(int x)
    {
        var e = new EventAttribute(1);
        e.Keywords = (EventKeywords)(((long)x << 32) | 0xFEDCBA98L);
        long bits = (long)e.Keywords;
        return unchecked((int)(bits >> 32) ^ (int)bits);
    }

    public static int FieldMetadata(int x)
    {
        var f = new EventFieldAttribute();
        if (f.Tags != EventFieldTags.None || f.Format != EventFieldFormat.Default) return 17;
        f.Format = (EventFieldFormat)x;
        f.Tags = (EventFieldTags)~x;
        return unchecked((int)f.Format * 11 + (int)f.Tags);
    }

    public static int ModeBooleans(int x)
    {
        var a = new DebuggableAttribute((x & 1) == 0, (x & 2) == 0);
        return (int)a.DebuggingFlags + (a.IsJITOptimizerDisabled ? 5 : 0) +
            (a.IsJITTrackingEnabled ? 3 : 0);
    }

    public static int ModeFlags(int x)
    {
        var a = new DebuggableAttribute((DebuggableAttribute.DebuggingModes)x);
        return (int)a.DebuggingFlags ^ (a.IsJITOptimizerDisabled ? 13 : 0) ^
            (a.IsJITTrackingEnabled ? 23 : 0);
    }

    public static int DisplayText(int x)
    {
        var d = new DebuggerDisplayAttribute((x & 1) == 0 ? "value" : null);
        if (d.Name != "" || d.Type != "" || d.TargetTypeName != null) return -7;
        d.Name = "name";
        d.Type = "type";
        d.TargetTypeName = "Name.Sample";
        return d.Value.Length + d.Name.Length * 17 + d.Type.Length * 31 + d.TargetTypeName.Length;
    }

    public static int ProxyText(int x)
    {
        var p = new DebuggerTypeProxyAttribute((x & 1) == 0 ? "proxy" : (string)null);
        p.TargetTypeName = "Sample";
        return (p.ProxyTypeName == null ? 11 : p.ProxyTypeName.Length) + p.TargetTypeName.Length;
    }

    public static int VisualizerText(int x)
    {
        var first = new DebuggerVisualizerAttribute("visual");
        var second = new DebuggerVisualizerAttribute("viewer", "source");
        if (first.VisualizerObjectSourceTypeName != null || second.Description != null) return 7;
        var selected = (x & 1) == 0 ? first : second;
        selected.Description = "preview";
        selected.TargetTypeName = "Example";
        return selected.Description.Length ^ selected.TargetTypeName.Length * 11 ^
               second.VisualizerObjectSourceTypeName.Length * 17 ^ first.VisualizerTypeName.Length ^
               (first.Description == null ? 17 : 13);
    }

    public static int ContractFlag(int x)
    {
        var o = new ContractOptionAttribute("runtime", "setting", (x & 1) != 0);
        return o.Category.Length + o.Setting.Length * 9 + (o.Enabled ? 23 : 0) + (o.Value == null ? 31 : 0);
    }

    public static int ContractText(int x)
    {
        var o = new ContractOptionAttribute(null, "on", (x & 1) == 0 ? "hello" : null);
        return (o.Category == null ? 5 : 0) + o.Setting.Length * 11 + (o.Enabled ? 17 : 31) +
               (o.Value == null ? 13 : o.Value.Length);
    }
}
