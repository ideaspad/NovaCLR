using System;
using System.Buffers.Binary;
using System.Globalization;
using System.IO;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

internal static class Program
{
    private static void VerifyType(MetadataReader reader, TypeReferenceHandle handle, string assemblyName,
                                   string typeName)
    {
        var type = reader.GetTypeReference(handle);
        var assembly = reader.GetAssemblyReference((AssemblyReferenceHandle)type.ResolutionScope);
        string actual = reader.GetString(type.Namespace) + "." + reader.GetString(type.Name);
        string identity = assembly.GetAssemblyName().FullName;
        if (actual != typeName || assembly.Flags != 0 || identity != assemblyName +
            ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a")
            throw new InvalidDataException($"Unexpected type {actual} in {identity}");
    }

    private static void VerifyCall(MetadataReader reader, System.Reflection.MethodInfo method)
    {
        string name = method.Name;
        bool binary = method.GetParameters().Length == 2;
        bool generic = name is not ("Sum" or "Min" or "Max" or "Average");
        int offset = name switch
        {
            "SequenceEqual" => 12, "ToArray" => 8, "TryGetNonEnumeratedCount" => 14,
            _ => binary ? 7 : 6
        };
        var il = method.GetMethodBody().GetILAsByteArray();
        bool BuildAt(int i, byte load) => il[i] == load && il[i + 1] == 0x28 &&
            method.Module.ResolveMethod(BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(i + 2))).Name == "Build";
        if (!BuildAt(name == "TryGetNonEnumeratedCount" ? 6 : 0, 0x02) || il[offset] != 0x28 ||
            (binary && il[6] != 0x03) || (name == "SequenceEqual" && !BuildAt(6, 0x03)) ||
            (name == "TryGetNonEnumeratedCount" && (il[12] != 0x12 || il[13] != 0)))
            throw new InvalidDataException($"Missing Build and Enumerable call in {name}");
        var handle = MetadataTokens.EntityHandle(BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(offset + 1)));
        if (generic)
        {
            var spec = reader.GetMethodSpecification((MethodSpecificationHandle)handle);
            if (Convert.ToHexString(reader.GetBlobBytes(spec.Signature)) != "0A0108")
                throw new InvalidDataException($"{name} must be specialized on Int32");
            handle = spec.Method;
        }
        var member = reader.GetMemberReference((MemberReferenceHandle)handle);
        VerifyType(reader, (TypeReferenceHandle)member.Parent, "System.Linq", "System.Linq.Enumerable");
        string prefix = name switch
        {
            "Sum" or "Min" or "Max" => "0001081512",
            "Average" => "00010D1512",
            "Count" => "100101081512",
            "LongCount" => "1001010A1512",
            "ToArray" => "1001011D1E001512",
            "Any" => "100101021512",
            "Contains" or "SequenceEqual" or "TryGetNonEnumeratedCount" => "100102021512",
            _ when binary => "1001021E001512",
            _ => "1001011E001512"
        };
        var signature = reader.GetBlobReader(member.Signature);
        if (reader.GetString(member.Name) != name ||
            Convert.ToHexString(signature.ReadBytes(prefix.Length / 2)) != prefix)
            throw new InvalidDataException($"Unexpected signature in {name}");
        var source = signature.ReadTypeHandle();
        VerifyType(reader, (TypeReferenceHandle)source, "System.Runtime", "System.Collections.Generic.IEnumerable`1");
        string suffix = generic ? "011E00" : "0108";
        if (name == "SequenceEqual")
        {
            if (Convert.ToHexString(signature.ReadBytes(5)) != "011E001512")
                throw new InvalidDataException("Unexpected SequenceEqual parameters");
            VerifyType(reader, (TypeReferenceHandle)signature.ReadTypeHandle(), "System.Runtime",
                       "System.Collections.Generic.IEnumerable`1");
        }
        else if (name == "TryGetNonEnumeratedCount") suffix += "1008";
        else if (binary) suffix += name is "ElementAt" or "ElementAtOrDefault" ? "08" : "1E00";
        if (Convert.ToHexString(signature.ReadBytes(signature.RemainingBytes)) != suffix)
            throw new InvalidDataException($"Unexpected element type in {name}");
    }

    public static void Main()
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        using var file = File.OpenRead(typeof(LinqCases).Assembly.Location);
        using var pe = new PEReader(file);
        var reader = pe.GetMetadataReader();
        foreach (var handle in reader.MemberReferences)
        {
            if (reader.GetString(reader.GetMemberReference(handle).Name) == "InitializeArray")
                throw new InvalidDataException("Unexpected InitializeArray dependency");
        }
        Func<int, int>[] unary = {
            LinqCases.First, LinqCases.Last, LinqCases.Single, LinqCases.Count, LinqCases.Any,
            LinqCases.Sum, LinqCases.FirstOrDefault, LinqCases.LastOrDefault, LinqCases.SingleOrDefault,
            LinqCases.Min, LinqCases.Max, LinqCases.LongCount, LinqCases.Average, LinqCases.ToArray,
            LinqCases.TryGetNonEnumeratedCount, LinqCases.Caught
        };
        Func<int, int, int>[] binary = {
            LinqCases.Contains, LinqCases.ElementAt, LinqCases.ElementAtOrDefault,
            LinqCases.FirstOrDefault, LinqCases.LastOrDefault, LinqCases.SingleOrDefault,
            LinqCases.SequenceEqual
        };
        (int Key, int Extra)[] inputs = {
            (7, 0), (42, 0), (-1, int.MinValue), (0, int.MinValue), (2, 2),
            (3, 1), (4, 0), (5, 3), (6, 6), (9, -1), (0, 17), (0, 0), (2, -11),
            (2, 17), (10, 1), (9, int.MinValue), (6, int.MaxValue),
            (11, 11), (-1, -1), (int.MinValue, 0), (int.MaxValue, 0), (8, 0)
        };
        using var rows = new StreamWriter("rows.txt");
        int nulls = 0, invalid = 0, overflows = 0, bounds = 0;
        void Record(Delegate method)
        {
            string name = method.Method.Name;
            if (name != "Caught") VerifyCall(reader, method.Method);
            rows.WriteLine($"{name} {method.Method.GetParameters().Length}");
            foreach (var (x, extra) in inputs)
            {
                int value = 0, error = 0;
                try
                {
                    value = method is Func<int, int> one ? one(x) : ((Func<int, int, int>)method)(x, extra);
                    if (name == "Caught" && value != (x switch
                    {
                        -1 => -101, 0 or 2 or 6 or 11 => -102, 3 or 4 or 5 => -103, 10 => -104, 9 => 0, _ => x
                    })) throw new InvalidDataException($"Unexpected catch result {value} for {x}");
                }
                catch (ArgumentNullException e) when (name == "SequenceEqual"
                    ? (x == -1 || extra == -1) && e.ParamName == (x == -1 ? "first" : "second")
                    : x == -1 && e.ParamName == "source" && name != "Caught")
                {
                    ++nulls;
                    error = 1;
                }
                catch (InvalidOperationException) when (
                    (x == 0 && name is "First" or "Last" or "Single" or "Min" or "Max" or "Average") ||
                    ((x is >= 2 and <= 6 or 10 or 11) && name is "Single" or "SingleOrDefault"))
                {
                    ++invalid;
                    error = 2;
                }
                catch (OverflowException) when (name == "Sum" && x is 3 or 4 or 5 or 11)
                {
                    ++overflows;
                    error = 3;
                }
                catch (ArgumentOutOfRangeException e) when (name == "ElementAt" && e.ParamName == "index")
                {
                    ++bounds;
                    error = 4;
                }
                rows.WriteLine($"{x} {extra} {value} {error}");
            }
        }
        foreach (var method in unary) Record(method);
        foreach (var method in binary) Record(method);
        int methods = unary.Length + binary.Length;
        if (nulls != 45 || invalid != 48 || overflows != 4 || bounds != 11)
            throw new InvalidDataException($"Unexpected LINQ failures {nulls} {invalid} {overflows} {bounds}");
        Console.WriteLine(Environment.Version);
        Console.WriteLine($"methods={methods} rows={methods * inputs.Length} nulls={nulls} invalid={invalid} overflows={overflows} bounds={bounds}");
    }
}
