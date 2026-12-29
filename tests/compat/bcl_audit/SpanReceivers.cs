using System;
using System.Threading.Tasks;
using System.Reflection.Emit;

public static class Entry
{
    public static int Single(int x)
    {
        var a = new float[6];
        a[2] = x & 31;
        ReadOnlySpan<float> s = new ReadOnlySpan<float>(a, 1, 4);
        GC.Collect();
        return (int)s.Slice(1)[0] ^ x;
    }

    public static int SingleArray(int x)
    {
        float[] a = new float[5];
        a[2] = 51;
        GC.Collect();
        ReadOnlySpan<float> s = a;
        return (int)s[2] ^ x;
    }

    public static int Mutable(int x)
    {
        var a = new float[6];
        Span<float> s = new Span<float>(a, 1, 4);
        s[x & 3] = 42;
        GC.Collect();
        return (int)s[x & 3] ^ x;
    }

    public static int Objects(int x)
    {
        object[] a = new object[5];
        a[2] = x;
        ReadOnlySpan<object> s = new ReadOnlySpan<object>(a, 1, 3);
        ref readonly object item = ref s[1];
        a[2] = ~x;
        s = ReadOnlySpan<object>.Empty;
        GC.Collect();
        return (int)item;
    }

    public static int Strings(int x)
    {
        string[] a = new string[4];
        a[2] = "old";
        ReadOnlySpan<string> s = new ReadOnlySpan<string>(a, 1, 3);
        ref readonly string item = ref s.Slice(1)[0];
        a[2] = null;
        GC.Collect();
        return item == null ? x ^ 41 : x;
    }

    public static int Cast(int x)
    {
        string[] a = new string[4];
        a[2] = "old";
        ReadOnlySpan<string> s = new ReadOnlySpan<string>(a, 1, 2);
        ReadOnlySpan<object> objects = ReadOnlySpan<object>.CastUp<string>(s);
        ref readonly object item = ref objects[1];
        a[2] = x < 0 ? "negative" : "nonnegative";
        GC.Collect();
        return item == (object)a[2] ? x ^ 87 : x;
    }

    public static int Tasks(int x)
    {
        Task[] a = new Task[4];
        a[2] = Task.CompletedTask;
        ReadOnlySpan<Task> s = a;
        return s.Slice(1, 2)[1] == a[2] ? x ^ 43 : x;
    }

    public static int IntTasks(int x)
    {
        var a = new Task<int>[3];
        a[2] = Task.FromResult(x);
        ReadOnlySpan<Task<int>> s = a;
        return s.Slice(2)[0] == a[2] ? x ^ 53 : x;
    }

    public static int Generations(int x)
    {
        GC.Collect(0);
        var ages = GC.GetGCMemoryInfo().GenerationInfo;
        GC.Collect(1);
        var age = ages[x & 3];
        return age.SizeAfterBytes >= 0 ? x ^ 89 : x;
    }

    public static int Pauses(int x)
    {
        GC.Collect(2);
        var pauses = GC.GetGCMemoryInfo().PauseDurations;
        GC.Collect(0);
        return pauses[x & 1].Ticks >= 0 ? x ^ 97 : x;
    }

    public static int ObjectBounds(int x)
    {
        ReadOnlySpan<object> s = new object[2];
        try { return s[x] == null ? 11 : 12; }
        catch (IndexOutOfRangeException) { return x ^ 13; }
    }

    public static int StringBounds(int x)
    {
        ReadOnlySpan<string> s = new string[2];
        try { return s[x] == null ? 17 : 18; }
        catch (IndexOutOfRangeException) { return x ^ 19; }
    }

    public static int SingleBounds(int x)
    {
        ReadOnlySpan<float> s = new float[2];
        try { return (int)s[x]; }
        catch (IndexOutOfRangeException) { return x ^ 23; }
    }

    public static int TaskBounds(int x)
    {
        ReadOnlySpan<Task> s = new Task[2];
        try { return s[x] == null ? 27 : 28; }
        catch (IndexOutOfRangeException) { return x ^ 29; }
    }

    public static int IntTaskBounds(int x)
    {
        ReadOnlySpan<Task<int>> s = new Task<int>[2];
        try { return s[x] == null ? 37 : 38; }
        catch (IndexOutOfRangeException) { return x ^ 39; }
    }

    public static int GenerationBounds(int x)
    {
        ReadOnlySpan<GCGenerationInfo> s = default;
        try { return (int)s[x].SizeAfterBytes; }
        catch (IndexOutOfRangeException) { return x ^ 101; }
    }

    public static int PauseBounds(int x)
    {
        ReadOnlySpan<TimeSpan> s = default;
        try { return (int)s[x].Ticks; }
        catch (IndexOutOfRangeException) { return x ^ 103; }
    }

    // Reference-side decoding only. A MemberRef byte equal to 0x28 may
    // occur inside another instruction and must not be treated as a call.
    private static int Next(byte[] il, int offset)
    {
        int operand = offset + 1;
        int code = il[offset];
        if (code == 0xFE) code = 0xFE00 | il[operand++];
        foreach (var field in typeof(OpCodes).GetFields())
        {
            if (!field.IsStatic || field.GetValue(null) is not OpCode op || (ushort)op.Value != code)
                continue;
            return operand + (op.OperandType switch
            {
                OperandType.InlineNone => 0,
                OperandType.ShortInlineBrTarget or OperandType.ShortInlineI or OperandType.ShortInlineVar => 1,
                OperandType.InlineVar => 2,
                OperandType.InlineI8 or OperandType.InlineR => 8,
                OperandType.InlineSwitch => 4 + 4 * BitConverter.ToInt32(il, operand),
                _ => 4
            });
        }
        throw new InvalidOperationException();
    }

    private static void Row<T>(string name, Converter<int, int> invoke)
    {
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Entry\t" + name + "\t" + string.Join("\t", Array.ConvertAll(inputs, invoke)));
        var method = typeof(Entry).GetMethod(name);
        byte[] il = method.GetMethodBody().GetILAsByteArray();
        bool writable = name == nameof(Mutable);
        int sites = 0;
        for (int i = 0; i < il.Length; i = Next(il, i))
        {
            if (il[i] != 0x28 || il[i + 4] != 0x0A) continue;
            int raw = BitConverter.ToInt32(il, i + 1);
            var target = method.Module.ResolveMethod(raw);
            if (target.Name != "get_Item") continue;
            if (target.DeclaringType != (writable ? typeof(Span<T>) : typeof(ReadOnlySpan<T>)))
                throw new Exception(name);
            Console.Error.WriteLine($"{name}\t{method.MetadataToken:X8}\tIL_{i:X4}\t{raw:X8}\t{target.MetadataToken:X8}");
            sites++;
        }
        if (sites != (writable ? 2 : 1)) throw new Exception(name);
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14") throw new Exception();
        Row<float>(nameof(Single), Single);
        Row<float>(nameof(SingleArray), SingleArray);
        Row<float>(nameof(Mutable), Mutable);
        Row<object>(nameof(Objects), Objects);
        Row<string>(nameof(Strings), Strings);
        Row<object>(nameof(Cast), Cast);
        Row<Task>(nameof(Tasks), Tasks);
        Row<Task<int>>(nameof(IntTasks), IntTasks);
        Row<GCGenerationInfo>(nameof(Generations), Generations);
        Row<TimeSpan>(nameof(Pauses), Pauses);
        Row<object>(nameof(ObjectBounds), ObjectBounds);
        Row<string>(nameof(StringBounds), StringBounds);
        Row<float>(nameof(SingleBounds), SingleBounds);
        Row<Task>(nameof(TaskBounds), TaskBounds);
        Row<Task<int>>(nameof(IntTaskBounds), IntTaskBounds);
        Row<GCGenerationInfo>(nameof(GenerationBounds), GenerationBounds);
        Row<TimeSpan>(nameof(PauseBounds), PauseBounds);
    }
}
