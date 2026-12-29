using System;
using System.IO;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

public static class Generic<T>
{
    public static U Pick<U>(T ignored, U value) => value;
}

public static class Wrapper
{
    public static int Pair(int a, int b) => Probe.ViaSpan(new int[] { a, b });
    public static int Empty() => Probe.ViaSpan(new int[0]);
    public static int Null() => Probe.ViaSpan(null);
    public static int Indexed(int length, int index) => Read(new int[length], index);
    private static int Read(ReadOnlySpan<int> source, int index) => source[index];

    public static int GenericInt(int value) => Generic<int>.Pick(1, value);
    public static int GenericLong(int value) => (int)Generic<long>.Pick(1L, (long)value);

    public static int Trace;
    public static int Nested(int length)
    {
        Trace = 0;
        try
        {
            try
            {
                try
                {
                    return Probe.ViaSpan(new int[length]);
                }
                finally
                {
                    Trace = Trace * 10 + 1;
                }
            }
            finally
            {
                Trace = Trace * 10 + 2;
            }
        }
        catch (IndexOutOfRangeException)
        {
            Trace = Trace * 10 + 3;
            return -1;
        }
    }

    private static string Observe(Func<int> invoke)
    {
        try
        {
            return invoke().ToString();
        }
        catch (IndexOutOfRangeException ex)
        {
            return ex.GetType().FullName;
        }
    }

    // Keep the original small/fat EH section bytes. Reflection independently
    // supplies the expected handler locations and catch type for the reader.
    private static void ExportRegions()
    {
        var method = typeof(Wrapper).GetMethod(nameof(Nested));
        var body = method.GetMethodBody();
        using var file = File.OpenRead(typeof(Wrapper).Assembly.Location);
        using var pe = new PEReader(file);
        var handle = (MethodDefinitionHandle)MetadataTokens.Handle(method.MetadataToken);
        int rva = pe.GetMetadataReader().GetMethodDefinition(handle).RelativeVirtualAddress;
        var bytes = pe.GetSectionData(rva).GetContent(0, pe.GetMethodBody(rva).Size).AsSpan();
        int ilSize = body.GetILAsByteArray().Length;
        int section = ((bytes[1] >> 4) * 4 + ilSize + 3) & ~3;
        File.WriteAllBytes("eh.bin", bytes[section..]);
        using var output = File.CreateText("expected.txt");
        output.WriteLine($"{ilSize} {body.ExceptionHandlingClauses.Count}");
        foreach (var clause in body.ExceptionHandlingClauses)
        {
            if (clause.Flags == System.Reflection.ExceptionHandlingClauseOptions.Clause &&
                clause.CatchType != typeof(IndexOutOfRangeException))
                throw new InvalidDataException();
            output.WriteLine($"{(int)clause.Flags} {clause.TryOffset} {clause.TryLength} " +
                             $"{clause.HandlerOffset} {clause.HandlerLength}");
        }
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        File.WriteAllText("corelib.txt", typeof(object).Assembly.Location);
        Console.WriteLine($"{Pair(7, 8)} {Pair(-19, 3)} {Observe(Empty)} {Observe(Null)}");
        Console.WriteLine($"{GenericInt(-15)} {GenericLong(37)}");
        Console.WriteLine($"{Nested(2)} {Trace}");
        Console.WriteLine($"{Nested(0)} {Trace}");
        Console.WriteLine($"{Indexed(4, 3)} {Observe(() => Indexed(4, -1))}");
        ExportRegions();
    }
}
