using System;
using System.Buffers.Binary;
using System.Globalization;
using System.IO;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

internal static class Program
{
    private static void Verify(MetadataReader reader, string wrapper, int offset,
                               string owner, string member, string signature)
    {
        var method = typeof(CalendarCases).GetMethod(wrapper);
        var il = method.GetMethodBody().GetILAsByteArray().AsSpan(offset);
        if (il[0] != 0x28) throw new InvalidDataException($"{wrapper} missing call at IL_{offset:X4}");
        var handle = MetadataTokens.EntityHandle(BinaryPrimitives.ReadInt32LittleEndian(il[1..]));
        var reference = reader.GetMemberReference((MemberReferenceHandle)handle);
        var type = reader.GetTypeReference((TypeReferenceHandle)reference.Parent);
        var assembly = reader.GetAssemblyReference((AssemblyReferenceHandle)type.ResolutionScope);
        string identity = assembly.GetAssemblyName().FullName;
        string actual = reader.GetString(type.Namespace) + "." + reader.GetString(type.Name);
        string name = reader.GetString(reference.Name);
        string bytes = Convert.ToHexString(reader.GetBlobBytes(reference.Signature));
        if (identity != "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a" ||
            assembly.Flags != 0 || actual != owner || name != member || signature != bytes)
            throw new InvalidDataException($"{wrapper} bound to {identity} {actual}.{name} {bytes}");
    }

    public static void Main()
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        using var file = File.OpenRead(typeof(CalendarCases).Assembly.Location);
        using var pe = new PEReader(file);
        var reader = pe.GetMetadataReader();
        Verify(reader, "Leap", 1, "System.DateTime", "IsLeapYear", "00010208");
        Verify(reader, "Weeks", 1, "System.Globalization.ISOWeek", "GetWeeksInYear", "00010808");
        Verify(reader, "Days", 2, "System.DateTime", "DaysInMonth", "0002080808");
        Verify(reader, "CaughtDays", 2, "System.DateTime", "DaysInMonth", "0002080808");

        using var rows = new StreamWriter("rows.txt");
        int valid = 0, samples = 0, errors = 0;
        var years = new[] { 2000, 1900, 0, 1, 4, 100, 400, 1582, 9999, 10000, -1,
                            int.MinValue, int.MaxValue, 2100, 2400, 2024 };
        var dates = new[] {
            (2000, 2), (1900, 2), (2024, 0), (2024, 13), (0, 2), (10000, 2), (-1, 1),
            (int.MaxValue, int.MinValue), (int.MinValue, 12), (1, int.MaxValue),
            (9999, 12), (1, 1), (1582, 10), (2100, 2), (2400, 2), (2024, 2)
        };

        void Test(string name, int arity, Func<int, int, int> invoke, int months)
        {
            rows.WriteLine($"{name} {arity} {9999 * months}");
            for (int year = 1; year <= 9999; ++year)
            {
                for (int month = 1; month <= months; ++month)
                {
                    rows.WriteLine($"{year} {month} {invoke(year, month)} 0");
                    ++valid;
                }
            }
            for (int i = 0; i < years.Length; ++i)
            {
                var (year, month) = arity == 1 ? (years[i], 0) : dates[i];
                int value = 0, failure = 0;
                try
                {
                    value = invoke(year, month);
                }
                catch (ArgumentOutOfRangeException e) when (name != "CaughtDays")
                {
                    if (e.ParamName != (arity == 2 && (month < 1 || month > 12) ? "month" : "year"))
                        throw new InvalidDataException($"{name}({year},{month}) rejected {e.ParamName}");
                    failure = 1;
                    ++errors;
                }
                rows.WriteLine($"{year} {month} {value} {failure}");
                ++samples;
            }
        }
        Test("Leap", 1, (y, m) => CalendarCases.Leap(y), 1);
        Test("Days", 2, CalendarCases.Days, 12);
        Test("Weeks", 1, (y, m) => CalendarCases.Weeks(y), 1);
        Test("CaughtDays", 2, CalendarCases.CaughtDays, 0);
        if (valid != 139986 || samples != 64 || errors != 18)
            throw new InvalidDataException($"Unexpected counts {valid} {samples} {errors}");
        Console.WriteLine(Environment.Version);
        Console.WriteLine($"methods=4 valid={valid} samples={samples} errors={errors}");
    }
}
