using System;
using System.Reflection;
using Tags;

[assembly: AssemblyMetadata("key", "value")]
[assembly: Mark(17, "assembly")]
[module: Mark(-23, "module", Enabled = true)]

namespace Tags;

[AttributeUsage(AttributeTargets.All, AllowMultiple = true)]
public sealed class MarkAttribute : Attribute
{
    public MarkAttribute() => throw new InvalidOperationException();
    public MarkAttribute(int code, string text) => throw new InvalidOperationException();
    public MarkAttribute(bool b, char c, sbyte i1, byte u1, short i2, ushort u2, int i4, uint u4,
        long i8, ulong u8, float f, double d, int[] ints, string[] labels) =>
        throw new InvalidOperationException();
    public MarkAttribute(Type type) => throw new InvalidOperationException();
    public bool Enabled;
    public string Name { get; set; }
    public int[] Points;
    public double Rate { get; set; }
}

[Mark(0, null, Name = "", Points = new[] { 1, -7, int.MaxValue })]
[Mark(1, "", Enabled = true, Name = null, Points = null)]
[Mark(true, '界', -128, 255, -32768, 65535, int.MinValue, uint.MaxValue, long.MinValue,
      ulong.MaxValue, -0.0f, 1.25, new int[0], new[] { "x", null, "", "🚀\0B" }, Rate = -2.5)]
public class Tagged<[Mark] T>
{
    [Mark(-4, "field"), Obsolete("replaced", false, DiagnosticId = "T123", UrlFormat = "link/{0}")]
    public int Data;
    [Mark(23, "property")]
    public int Value { get; set; }
    [Mark]
    public Tagged() {}
    [Mark(9, "汉字\0tail", Enabled = false)]
    [return: Mark(5, "return")]
    public int Score([Mark(7, "parameter")] int n) => n;
    [Mark(4, "abcdefghijklmnopqrstuvwxabcdefghijklmnopqrstuvwxabcdefghijklmnopqrstuvwx" +
             "abcdefghijklmnopqrstuvwxabcdefghijklmnopqrstuvwxabcdefghijklmnopqrstuvwx")]
    public event Action Updated { add {} remove {} }
    [Mark(typeof(int))]
    public class Nested {}
}

public enum Tiny : sbyte { Min = sbyte.MinValue, Below = -1 }
public enum Code : ushort { High = 0xf123 }
public enum Wide : ulong { High = 1ul << 63, Max = ulong.MaxValue }
public enum Mode { Normal, Missing = -5 }
public enum Coda : ushort { Other = 0xf123 }
public enum Count : byte { High = byte.MaxValue }
public enum Scale : short { Min = short.MinValue }
public enum Offset : uint { High = uint.MaxValue }
public enum Delta : long { Min = long.MinValue }

[AttributeUsage(AttributeTargets.All, AllowMultiple = true)]
public sealed class RichAttribute : Attribute
{
    public RichAttribute(Type type, Tiny tag, Wide[] flags, object value) =>
        throw new InvalidOperationException();
    public RichAttribute(object value) => throw new InvalidOperationException();
    public Type[] Types;
    public Code Code;
    public Mode Mode { get; set; }
    public Tiny[] Bytes { get; set; }
    public Type Name { get; set; }
    public object Box { get; set; }
    public object[] Items;
}

[Rich(typeof(Records), Tiny.Min, new[]{Wide.Max, Wide.High}, (byte)244, Code = Code.High,
      Mode = Mode.Missing, Bytes = new[]{Tiny.Min, Tiny.Below}, Name = typeof(Tagged<>.Nested),
      Types = new[]{typeof(string), typeof(Tiny), null}, Box = Tiny.Below)]
[Rich(null, Tiny.Below, null, null, Name = null, Types = null, Box = null, Bytes = null)]
[Rich(typeof(int[]), Tiny.Min, new Wide[0], typeof(Tagged<>), Types = new Type[0])]
[Rich(new object[]{null, "mixed", Wide.High, -5L, typeof(bool), new int[]{-3, 7}, new Code[]{Code.High}},
      Items = new object[]{Tiny.Min, (short)-2, true, typeof(Records[]),
                           Count.High, Scale.Min, Offset.High, Delta.Min}, Box = new string[]{"", null})]
[Rich(new Wide[]{Wide.High}, Box = typeof(double))]
[Rich(Mode.Missing)]
[Rich(null)]
[Rich(typeof(Tagged<int>))]
[Rich(DayOfWeek.Sunday)]
public class Records {}
