using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Reflection;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
var fixture = Assembly.Load("Priority");
var inputs = new[] { 0, 1, -1, int.MinValue, int.MaxValue };

// Generational promotion can depend on earlier allocation and collection
// history. Start each bounded group in a fresh reference process. Keep a
// fixture's methods together, including any shared class initialization.
const int limit = 384;
var groups = new List<List<MethodInfo>>();
IEnumerable<Type> Fixtures()
{
    if (args.Length == 0)
        return fixture.GetExportedTypes().OrderBy(t => t.Name, StringComparer.Ordinal);
    if (args.Length < 2 || args[0] != "--batch") throw new ArgumentException("Invalid reference batch.");
    // Enumerating every MethodInfo in the worker would itself change the
    // live heap before the first test. Resolve only the requested TypeDefs.
    return args.Skip(1).Select(token => fixture.ManifestModule.ResolveType(int.Parse(token)));
}
foreach (var type in Fixtures())
{
    if (!type.Name.EndsWith("Cases", StringComparison.Ordinal))
    {
        // A misspelled fixture name must not silently remove its tests.
        if (type.IsAbstract && type.IsSealed)
            throw new InvalidDataException($"Exported static fixture needs a Cases suffix: {type.FullName}");
        continue;
    }
    var methods = type.GetMethods(BindingFlags.Static | BindingFlags.Public | BindingFlags.DeclaredOnly);
    if (methods.Length == 0) throw new InvalidDataException(type.Name);
    if (groups.Count == 0 || groups[^1].Count + methods.Length > limit)
        groups.Add(new List<MethodInfo>());
    groups[^1].AddRange(methods.OrderBy(m => m.Name, StringComparer.Ordinal));
}

void Evaluate(List<MethodInfo> methods, TextWriter output)
{
    foreach (var method in methods)
    {
        var call = method.CreateDelegate<Func<int, int>>();
        output.WriteLine($"{method.DeclaringType.Name}\t{method.Name}\t{string.Join("\t", inputs.Select(call))}");
    }
}

if (args.Length != 0)
{
    if (groups.Count != 1) throw new InvalidDataException("Expected one reference batch.");
    Evaluate(groups[0], Console.Out);
    return;
}

using var output = new StreamWriter("cases.tsv");
var count = 0;
for (int i = 0; i < groups.Count; ++i)
{
    var methods = groups[i];
    if (groups.Count == 1)
    {
        Evaluate(methods, output);
    }
    else
    {
        var start = new ProcessStartInfo(Environment.ProcessPath)
        {
            UseShellExecute = false,
            RedirectStandardOutput = true,
            CreateNoWindow = true,
            ArgumentList = { "--fx-version", Environment.Version.ToString(),
                Assembly.GetExecutingAssembly().Location, "--batch" }
        };
        foreach (var type in methods.Select(m => m.DeclaringType).Distinct())
            start.ArgumentList.Add(type.MetadataToken.ToString());
        using var child = Process.Start(start);
        foreach (var method in methods)
        {
            string row = child.StandardOutput.ReadLine();
            string prefix = $"{method.DeclaringType.Name}\t{method.Name}\t";
            if (row == null || !row.StartsWith(prefix, StringComparison.Ordinal))
                throw new InvalidDataException($"Missing or reordered reference row for {prefix}");
            output.WriteLine(row);
        }
        if (child.StandardOutput.ReadLine() != null)
            throw new InvalidDataException($"Unexpected reference output in batch {i}");
        child.WaitForExit();
        if (child.ExitCode != 0)
            throw new InvalidDataException($"Reference batch {i} exited with {child.ExitCode}");
    }
    count += methods.Count;
}
Console.WriteLine($"{Environment.Version} {count}");
