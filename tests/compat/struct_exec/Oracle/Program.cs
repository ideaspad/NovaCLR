using System;
using System.Buffers.Binary;
using System.Globalization;
using System.IO;
using System.Reflection;

internal static class Program
{
    private static void Verify(string method, int offset, int opcode, MemberInfo target = null)
    {
        var il = typeof(StructCases).GetMethod(method).GetMethodBody().GetILAsByteArray().AsSpan(offset);
        int width = opcode > 255 ? 2 : 1;
        if ((width == 1 ? il[0] : BinaryPrimitives.ReadUInt16BigEndian(il)) != opcode ||
            (target != null && BinaryPrimitives.ReadInt32LittleEndian(il[width..]) != target.MetadataToken))
            throw new InvalidDataException($"{method} changed at IL_{offset:X4}");
    }

    private static void CheckBasic()
    {
        var pair = typeof(Pair);
        var constructor = pair.GetConstructor(new[] { typeof(int), typeof(int) });
        Verify("Construct", 2, 0x73, constructor);
        Verify("Construct", 7, 0x7b, pair.GetField("X"));
        Verify("Default", 2, 0xfe15, pair);
        Verify("LocalCopy", 5, 0x28, constructor);
        Verify("LocalCopy", 16, 0x7d, pair.GetField("X"));
        Verify("Instance", 13, 0x28, pair.GetMethod("Shift"));
        Verify("Modify", 0, 0x0f);
        Verify("Returned", 1, 0x28, typeof(StructCases).GetMethod("Make"));
        Verify("ByRef", 12, 0x28, typeof(StructCases).GetMethod("Update"));
    }

    private static void CheckCombined()
    {
        var pair = typeof(Pair);
        Verify("Alias", 11, 0x28, typeof(StructCases).GetMethod("Change"));
        Verify("Transfer", 2, 0x71, pair);
        Verify("Transfer", 7, 0x81, pair);
        Verify("Transfer", 13, 0xfe15, pair);
        Verify("BoxRound", 6, 0x8c, pair);
        Verify("BoxCopy", 8, 0x8c, pair);
        Verify("Unpack", 1, 0xa5, pair);
        Verify("IsPair", 1, 0x75, pair);
        Verify("Wrong", 29, 0x8c, typeof(Other));
    }

    private static void CheckNested()
    {
        var pair = typeof(Pair);
        var parcel = typeof(Parcel);
        var first = parcel.GetField("First");
        var second = parcel.GetField("Second");
        Verify("Pack", 16, 0x73, parcel.GetConstructor(new[] { typeof(int), pair, pair }));
        Verify("NestedCopy", 11, 0x7c, first);
        Verify("SiblingCopy", 10, 0x7b, first);
        Verify("SiblingCopy", 15, 0x7d, second);
        Verify("NestedReplace", 15, 0x28, parcel.GetMethod("Replace"));
        Verify("NestedTransfer", 9, 0x7c, first);
        Verify("NestedTransfer", 16, 0x7c, second);
    }

    private static void CheckAliases()
    {
        var pair = typeof(Pair);
        var parcel = typeof(Parcel);
        var first = parcel.GetField("First");
        var second = parcel.GetField("Second");
        Verify("KeepPair", 9, 0x7c, first);
        Verify("KeepPair", 21, 0x0a);
        Verify("KeepPair", 23, 0x28, pair.GetMethod("Shift"));
        Verify("KeepInt", 9, 0x7c, first);
        Verify("KeepInt", 14, 0x7c, pair.GetField("Y"));
        Verify("KeepInt", 28, 0x28, typeof(StructCases).GetMethod("Overwrite"));
        Verify("Overwrite", 2, 0x81, parcel);
        Verify("KeepInt", 34, 0x4a);
        Verify("KeepInt", 37, 0x54);
        Verify("ResetAlias", 9, 0x7c, second);
        Verify("ResetAlias", 16, 0xfe15, parcel);
        Verify("MixedAlias", 9, 0x7c, first);
        Verify("MixedAlias", 15, 0x7b, first);
        Verify("MixedAlias", 22, 0x7c, first);
        Verify("MixedAlias", 27, 0x28, pair.GetMethod("Combine"));
    }

    public static void Main(string[] args)
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        string group = args[0];
        if (group is "basic" or "full") CheckBasic();
        if (group is "combined" or "full") CheckCombined();
        if (group is "nested" or "full") CheckNested();
        if (group is "aliases" or "full") CheckAliases();
        Func<int, int>[] basic = {
            StructCases.Construct, StructCases.Default, StructCases.LocalCopy,
            StructCases.Instance, StructCases.ByValue, StructCases.Returned, StructCases.ByRef
        };
        Func<int, int>[] combined = {
            StructCases.Alias, StructCases.WholeCopy, StructCases.BoxRound,
            StructCases.BoxCopy, StructCases.Identity, StructCases.Wrong
        };
        Func<int, int>[] nested = {
            StructCases.NestedCopy, StructCases.SiblingCopy, StructCases.NestedReplace, StructCases.NestedTransfer
        };
        Func<int, int>[] aliases = {
            StructCases.KeepPair, StructCases.KeepInt, StructCases.ResetAlias, StructCases.MixedAlias
        };
        Func<int, int>[] methods = group switch
        {
            "basic" => basic, "combined" => combined, "nested" => nested, "aliases" => aliases,
            "full" => [.. basic, .. combined, .. nested, .. aliases],
            _ => throw new ArgumentException(nameof(group))
        };
        int[] inputs = { 7, 3, int.MinValue, -129, -1, 0, 1, 0, int.MaxValue, -8192, -2, 5 };
        int count = methods.Length;
        int invalid = 0, nulls = 0;
        using var output = new StreamWriter("rows.txt");
        foreach (var method in methods)
        {
            output.WriteLine(method.Method.Name);
            foreach (int x in inputs)
            {
                int value = 0;
                string outcome = "ok";
                try
                {
                    value = method(x);
                }
                catch (InvalidCastException) when (method.Method.Name == "Wrong" && x < 0)
                {
                    outcome = "invalid";
                    ++invalid;
                }
                catch (NullReferenceException) when (method.Method.Name == "Wrong" && x == 0)
                {
                    outcome = "null";
                    ++nulls;
                }
                output.WriteLine($"{x} {value} {outcome}");
            }
        }
        bool unboxing = group is "combined" or "full";
        if (invalid != (unboxing ? 5 : 0) || nulls != (unboxing ? 2 : 0))
            throw new InvalidDataException("Unexpected unboxing behavior");
        Console.WriteLine(Environment.Version);
        Console.WriteLine($"methods={count} rows={count * inputs.Length} invalid={invalid} nulls={nulls}");
    }
}
