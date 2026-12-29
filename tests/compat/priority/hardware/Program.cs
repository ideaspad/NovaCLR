using System;
using System.Linq;
using System.Reflection;

if (Environment.Version.ToString() != "10.0.14") throw new InvalidOperationException();
foreach (var method in typeof(Hardware23Cases).GetMethods(BindingFlags.Static | BindingFlags.Public)
                                            .OrderBy(m => m.Name, StringComparer.Ordinal))
{
    var probe = method.CreateDelegate<Func<int, int>>();
    var values = new[] { 0, 1, -1, int.MinValue, int.MaxValue }.Select(x => probe(x));
    Console.WriteLine($"Hardware23Cases\t{method.Name}\t{string.Join("\t", values)}");
}
