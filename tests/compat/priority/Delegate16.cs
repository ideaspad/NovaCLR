#nullable disable
#pragma warning disable SYSLIB0050, SYSLIB0051
using System;
using System.Runtime.Serialization;

public static class DelegateSerializationCases
{
    private static void Noop() { }

    public static int Serialize(int x)
    {
        var info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        var first = new Action(Noop);
        Delegate d = x < 0 ? first : first + first;
        int flags = 0;
        try { d.GetObjectData(info, default); }
        catch (SerializationException error) { flags |= 1 + (error.Message.Length << 2); }
        try { d.GetObjectData(null, default); }
        catch (SerializationException) { flags |= 2; }
        return x ^ flags ^ (info.MemberCount << 8);
    }

    public static int NullReceiver(int x)
    {
        Delegate d = x == 0 ? null : new Action(Noop);
        try { d.GetObjectData(null, default); }
        catch (NullReferenceException) { return x ^ 3; }
        catch (SerializationException) { return x ^ 7; }
        return -1;
    }
}
