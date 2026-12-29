using System;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Reflection;

public static class Oracle
{
    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14")
            throw new InvalidOperationException("reference runtime changed");
        CultureInfo.CurrentUICulture = CultureInfo.InvariantCulture;
        var inputs = new[] { 0, 1, -1, int.MinValue, int.MaxValue };
        var app = typeof(Oracle).Assembly;
        const BindingFlags declared = BindingFlags.Public | BindingFlags.Static | BindingFlags.DeclaredOnly;
        using var sites = new StreamWriter("sites.tsv");
        void Record(MethodBase method, string kind = "")
        {
            sites.WriteLine($"{method.DeclaringType.FullName}::{method.Name}{kind}\t{method.MetadataToken:X8}");
        }
        void RecordSite(MethodBase caller, byte opcode, MethodBase expected)
        {
            var il = caller.GetMethodBody().GetILAsByteArray();
            for (int i = 0; i + 4 < il.Length; ++i)
            {
                if (il[i] != opcode) continue;
                if (caller.Module == expected.Module ? il[i + 4] != 0x06 : il[i + 4] is not (0x0a or 0x2b)) continue;
                int token = BitConverter.ToInt32(il, i + 1);
                var target = caller.Module.ResolveMethod(token);
                if (target.Module != expected.Module || target.MetadataToken != expected.MetadataToken) continue;
                sites.WriteLine($"{caller.DeclaringType.FullName}::{caller.Name}@site\tIL_{i:X4}");
                sites.WriteLine($"{caller.DeclaringType.FullName}::{caller.Name}@operand\t{token:X8}");
                return;
            }
            throw new InvalidOperationException("missing call site");
        }
        foreach (var type in new[] { typeof(BorrowExtensions), typeof(FailureLibrary) })
            foreach (var method in type.GetMethods(declared))
                Record(method);
        Record(typeof(InvalidOperationException).GetConstructor(Type.EmptyTypes), "/0");
        Record(typeof(InvalidOperationException).GetConstructor(new[] { typeof(string) }), "/1");
        Record(typeof(SystemException).GetConstructor(new[] { typeof(string) }), "/1");
        Record(typeof(Exception).GetConstructor(new[] { typeof(string) }), "/1");
        Record(typeof(Exception).GetConstructor(Type.EmptyTypes), "/0");
        Record(typeof(Exception).GetProperty("HResult").SetMethod);
        Record(typeof(object).GetConstructor(Type.EmptyTypes), "/0");
        Record(typeof(string).GetProperty("Length").GetMethod);
        var strings = new[] { typeof(string), typeof(string) };
        var different = typeof(string).GetMethod("op_Inequality", strings);
        var equals = typeof(string).GetMethod("Equals", strings);
        Record(different);
        Record(equals);
        RecordSite(typeof(PlainCases).GetMethod("Text"), 0x28, different);
        RecordSite(different, 0x28, equals);
        var empty = typeof(InvalidOperationException).GetConstructor(Type.EmptyTypes);
        var text = typeof(InvalidOperationException).GetConstructor(new[] { typeof(string) });
        var exchange = typeof(BorrowExtensions).GetMethod("ExchangeAndThrow");
        RecordSite(exchange, 0x73, empty);
        RecordSite(typeof(ByteCases).GetMethod("Resume"), 0x28, exchange);
        RecordSite(typeof(PlainCases).GetMethod("Default"), 0x28, typeof(FailureLibrary).GetMethod("Default"));
        foreach (var method in typeof(FailureLibrary).GetMethods(declared))
            if (method.Name != "Next")
                RecordSite(method, 0x73, method.Name == "Text" || method.Name == "NullMessage" ? text : empty);
        const BindingFlags hidden = BindingFlags.NonPublic | BindingFlags.Static;
        var sr = typeof(Exception).Assembly.GetType("System.SR", true);
        Record(sr.GetMethod("get_Arg_InvalidOperationException", hidden));
        Record(sr.GetMethod("GetResourceString", hidden, new[] { typeof(string) }));
        foreach (var type in app.GetTypes().Where(t => t.IsPublic && t.Name.EndsWith("Cases"))
                           .OrderBy(t => t.Name, StringComparer.Ordinal))
        {
            foreach (var method in type.GetMethods(declared).OrderBy(m => m.MetadataToken))
            {
                if (type != typeof(PlainCases) && method.Name != "Resume") continue;
                Record(method);
                var invoke = method.CreateDelegate<Func<int, int>>();
                Console.WriteLine($"{type.Name}\t{method.Name}\t{string.Join("\t", inputs.Select(invoke))}");
            }
        }
    }
}
