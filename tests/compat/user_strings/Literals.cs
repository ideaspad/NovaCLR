using System;
using System.Buffers.Binary;
using System.IO;
using System.Reflection;
using System.Text;

public static class Literals
{
    private const string Block = "0123456789abcdef";
    private const string Medium = Block + Block + Block + Block;
    private const string Large = Medium + Medium + Medium + Medium;
    private const string Page = Large + Large + Large + Large;
    private const string Long = Page + Page + Page + Page;

    public static string Empty() => "";
    public static string Nul() => "\0A\0B\0";
    public static string Pair() => "A\0中\U0001F600B";
    public static string High() => "\uD800";
    public static string Low() => "\uDFFF";
    public static string Swapped() => "\uDC00\uD800";
    public static string Composed() => "\u00E9";
    public static string Decomposed() => "e\u0301";
    public static string Marked() => "\u0001\u0008\u000e\u001f'-\u007f";
    public static string Plain() => "\t\n\r\u0080\u00ff";
    public static string TwoBytes() => Medium;
    public static string FourBytes() => Long + Long;
    public static string Repeated() => "A\0中\U0001F600B";

    public static void Main()
    {
        // Emit integral code units, avoiding console transcoding of lone surrogates.
        using var output = new BinaryWriter(File.Create("expected.bin"), Encoding.UTF8);
        foreach (var method in typeof(Literals).GetMethods(BindingFlags.Public |
                 BindingFlags.Static | BindingFlags.DeclaredOnly))
        {
            if (method.ReturnType != typeof(string)) continue;
            byte[] il = method.GetMethodBody().GetILAsByteArray();
            if (il.Length != 6 || il[0] != 0x72 || il[5] != 0x2a)
                throw new InvalidDataException(method.Name);
            int token = BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(1));
            string value = (string)method.Invoke(null, null);
            if (!string.Equals(method.Module.ResolveString(token), value, StringComparison.Ordinal))
                throw new InvalidDataException(method.Name);
            output.Write(method.MetadataToken);
            output.Write(token);
            output.Write(value.Length);
            foreach (char unit in value)
                output.Write((ushort)unit);
            Console.WriteLine($"{method.Name} {token:X8} {value.Length}");
        }
    }
}
