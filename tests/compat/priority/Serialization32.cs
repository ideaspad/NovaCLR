using System;
using System.Runtime.Serialization;

#pragma warning disable SYSLIB0050, SYSLIB0051
public static class Serialization32Cases
{
    public static int Numbers(int x)
    {
        var info = new SerializationInfo(typeof(int), new FormatterConverter(), false);
        info.AddValue("signed", (sbyte)x);
        info.AddValue("unsigned", (byte)x);
        info.AddValue("char", (char)x);
        info.AddValue("short", (short)x);
        info.AddValue("word", (ushort)x);
        info.AddValue("flag", x < 0);
        int mask = info.MemberCount;
        if (info.GetSByte("signed") == (sbyte)x && info.GetByte("unsigned") == (byte)x) mask |= 8;
        if (info.GetChar("char") == (char)x) mask |= 16;
        if (info.GetInt16("short") == (short)x && info.GetUInt16("word") == (ushort)x) mask |= 32;
        if (info.GetBoolean("flag") == (x < 0)) mask |= 64;
        return mask;
    }

    public static int WideNumbers(int x)
    {
        var info = new SerializationInfo(typeof(int), new FormatterConverter());
        long value = 0x1234567800000000L + x;
        info.AddValue("i", x);
        info.AddValue("u", (uint)x);
        info.AddValue("I", value);
        info.AddValue("U", (ulong)(-value));
        info.AddValue("r4", (float)x);
        info.AddValue("r8", (double)x + 0.25);
        int mask = info.MemberCount;
        if (info.GetInt32("i") == x && info.GetUInt32("u") == (uint)x) mask |= 8;
        if (info.GetInt64("I") == value && info.GetUInt64("U") == (ulong)(-value)) mask |= 16;
        if (info.GetSingle("r4") == (float)x) mask |= 32;
        if (info.GetDouble("r8") == (double)x + 0.25) mask |= 64;
        return mask;
    }

    public static int DateAndDecimal(int x)
    {
        var info = new SerializationInfo(typeof(int), new FormatterConverter());
        var date = new DateTime(500000000000000000L + x, DateTimeKind.Utc);
        decimal amount = (decimal)x + 0.25m;
        info.AddValue("date", date);
        info.AddValue("price", amount);
        int mask = info.GetDateTime("date").Ticks == date.Ticks ? 1 : 0;
        if (info.GetDateTime("date").Kind == DateTimeKind.Utc) mask |= 2;
        if (info.GetDecimal("price") == amount) mask |= 4;
        return mask;
    }

    public static int Conversion(int x)
    {
        var info = new SerializationInfo(typeof(int), new FormatterConverter());
        info.AddValue("number", x);
        info.AddValue("small", (byte)x);
        info.AddValue("flag", x != 0);
        int mask = info.GetInt64("number") == x ? 1 : 0;
        if (info.GetDouble("small") == (byte)x) mask |= 2;
        if (info.GetBoolean("number") == (x != 0)) mask |= 4;
        if (info.GetString("flag") == "True") mask |= 8;
        try { return mask ^ (info.GetByte("number") << 5); }
        catch (OverflowException) { return mask | 16; }
    }

    public static int ObjectValue(int x)
    {
        var info = new SerializationInfo(typeof(int), new FormatterConverter());
        object boxed = x;
        info.AddValue("value", boxed, typeof(int));
        info.AddValue("null", null);
        info.AddValue("tag", "71");
        GC.Collect();
        int mask = info.GetInt32("value") == x ? 1 : 0;
        if (info.GetValue("value", typeof(int)) == boxed) mask |= 2;
        if (info.GetString("null") == null) mask |= 4;
        if (info.GetInt32("tag") == 71 && info.GetString("tag") == "71") mask |= 8;
        return mask;
    }

    public static int Metadata(int x)
    {
        var info = new SerializationInfo(typeof(int), new FormatterConverter(), true);
        info.AddValue("", x);
        int mask = info.ObjectType == typeof(int) && info.FullTypeName == "System.Int32" ? 1 : 0;
        var original = info.AssemblyName;
        info.AssemblyName = "custom";
        info.FullTypeName = "alias";
        info.SetType(typeof(int));
        if (info.IsAssemblyNameSetExplicit && info.IsFullTypeNameSetExplicit &&
            info.AssemblyName == "custom" && info.FullTypeName == "alias") mask |= 2;
        info.SetType(typeof(string));
        if (!info.IsFullTypeNameSetExplicit && !info.IsAssemblyNameSetExplicit &&
            info.FullTypeName == "System.String" && info.AssemblyName == original) mask |= 4;
        if (info.ObjectType == typeof(string) && info.GetInt32("") == x) mask |= 8;
        return mask;
    }

    public static int Errors(int x)
    {
        var info = new SerializationInfo(typeof(int), new FormatterConverter());
        int mask = x;
        info.AddValue("i", x);
        try { info.AddValue("i", x + 3); }
        catch (SerializationException) { mask ^= 1; }
        try { info.AddValue(null, x); }
        catch (ArgumentNullException e) { if (e.ParamName == "name") mask ^= 2; }
        try { _ = info.GetUInt16("I"); }
        catch (SerializationException) { mask ^= 4; }
        try { info.SetType(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "type") mask ^= 8; }
        try { info.FullTypeName = null; }
        catch (ArgumentNullException e) { if (e.ParamName == "value") mask ^= 16; }
        if (info.MemberCount == 1 && info.GetInt32("i") == x) mask ^= 32;
        return mask;
    }

    public static int Converter(int x)
    {
        var converter = new FormatterConverter();
        object value = (x & 63);
        int total = converter.ToByte(value) + converter.ToSByte(value) + converter.ToChar(value)
            + converter.ToInt16(value) + converter.ToUInt16(value) + converter.ToInt32(value);
        total += (int)(converter.ToUInt32(value) + converter.ToUInt64(value));
        total += (int)converter.ToInt64(value);
        total += (int)converter.ToDecimal(value) + (int)converter.ToDouble(value) + (int)converter.ToSingle(value);
        total += converter.ToBoolean(value) ? 1 : 0;
        total += converter.ToString(value).Length;
        var date = new DateTime(700000000000000000L + x, DateTimeKind.Utc);
        if (converter.ToDateTime(date).Ticks == date.Ticks) total += 3;
        if ((int)converter.Convert(value, typeof(int)) == (x & 63)) total += 5;
        if ((int)converter.Convert(value, TypeCode.Int32) == (x & 63)) total += 7;
        return total;
    }

    public static int Interface(int x)
    {
        IFormatterConverter converter = new FormatterConverter();
        object value = (x & 63);
        int total = converter.ToByte(value) + converter.ToSByte(value) + converter.ToChar(value)
            + converter.ToInt16(value) + converter.ToUInt16(value) + converter.ToInt32(value);
        total += (int)(converter.ToUInt32(value) + converter.ToUInt64(value));
        total += (int)converter.ToInt64(value);
        total += (int)converter.ToDecimal(value) + (int)converter.ToDouble(value) + (int)converter.ToSingle(value);
        total += converter.ToBoolean(value) ? 1 : 0;
        total += converter.ToString(value).Length;
        var date = new DateTime(700000000000000000L + x, DateTimeKind.Utc);
        if (converter.ToDateTime(date).Ticks == date.Ticks) total += 3;
        if ((int)converter.Convert(value, typeof(int)) == (x & 63)) total += 5;
        if ((int)converter.Convert(value, TypeCode.Int32) == (x & 63)) total += 7;
        return total;
    }

    public static int BadConversions(int x)
    {
        var c = new FormatterConverter();
        int mask = x;
        try { _ = c.ToInt64(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "value") mask ^= 1; }
        try { _ = c.ToInt32("overflow"); }
        catch (FormatException) { mask ^= 2; }
        try { _ = c.ToByte(-1); }
        catch (OverflowException) { mask ^= 4; }
        try { _ = c.ToChar(true); }
        catch (InvalidCastException) { mask ^= 8; }
        if (c.ToInt32("71") == 71 && c.ToBoolean("true")) mask ^= 16;
        return mask;
    }

    public static int Traversal(int x)
    {
        var info = new SerializationInfo(typeof(int), new FormatterConverter());
        info.AddValue("z", x);
        info.AddValue("a", "word");
        info.AddValue("n", null, typeof(string));
        var first = info.GetEnumerator();
        info.AddValue("late", 1);
        var next = info.GetEnumerator();
        int mask = 0;
        try { _ = first.Name; }
        catch (InvalidOperationException) { mask |= 1; }
        if (first.MoveNext() && first.Name == "z" && first.ObjectType == typeof(int)) mask |= 2;
        object saved = first.Value;
        GC.Collect();
        if ((int)saved == x && next.MoveNext() && next.Value == saved) mask |= 4;
        if (first.MoveNext() && first.Name == "a" && first.ObjectType == typeof(string)) mask |= 8;
        if (first.MoveNext() && first.ObjectType == typeof(string) && first.Value == null) mask |= 16;
        if (!first.MoveNext() && !first.MoveNext()) mask |= 32;
        try { _ = first.Value; }
        catch (InvalidOperationException) { mask |= 64; }
        first.Reset();
        if (first.MoveNext() && first.Value == saved) mask |= 128;
        int count = 1;
        while (next.MoveNext()) count++;
        return mask + count * 256;
    }
}
#pragma warning restore SYSLIB0050, SYSLIB0051
