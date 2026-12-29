using System;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Text;
using Calls;

var module = typeof(Scalars).Module;
using var pe = new PEReader(File.OpenRead(module.FullyQualifiedName));
using var output = new StreamWriter(args[0], false, new UTF8Encoding(false));
const BindingFlags flags = BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.DeclaredOnly | BindingFlags.Static;
int[] seeds = [int.MinValue, -123456789, -13, -1, 0, 1, 2, 3, 4, 5, 6, 123456789, int.MaxValue];
int success = 0, exceptions = 0, wrong = 0;

void Record(string key, MethodInfo method)
{
    if (method.Module != module || method.ContainsGenericParameters || method.ReturnType != typeof(int) ||
        method.GetParameters().Any(p => p.ParameterType != typeof(int))) throw new InvalidDataException();
    int count = method.GetParameters().Length;
    void Invoke(int[] values)
    {
        string outcome;
        try
        {
            outcome = ((int)method.Invoke(null, values.Cast<object>().ToArray())).ToString();
            ++success;
        }
        catch (TargetInvocationException e)
        {
            outcome = e.InnerException.GetType().FullName;
            ++exceptions;
        }
        catch (TargetParameterCountException)
        {
            outcome = "arity";
            ++wrong;
        }
        output.WriteLine($"{key} {(values.Length == 0 ? "-" : string.Join(",", values))}\t{method.MetadataToken}:{outcome}");
    }
    Invoke(new int[count + 1]);
    if (count == 0) Invoke([]);
    else if (count == 1)
        foreach (var a in seeds) Invoke([a]);
    else
        foreach (var a in seeds)
        foreach (var b in seeds)
            Invoke(count == 2 ? [a, b] : [a, b, unchecked(~b + a)]);
}

int definitions = 0;
foreach (var owner in new[] { typeof(Scalars), typeof(Cell<>) })
foreach (var definition in owner.GetMethods(flags).OrderBy(m => m.MetadataToken))
{
    int types = owner.GetGenericArguments().Length, argsCount = definition.GetGenericArguments().Length;
    if (definition.Name is "Last" or "Pick")
    {
        Type local = definition.Name == "Last" ? definition.GetGenericArguments()[1] :
                                                owner.GetGenericArguments()[0];
        if (!definition.GetMethodBody().LocalVariables.Any(slot => slot.LocalType == local))
            throw new InvalidDataException("expected a generic local in " + definition.Name);
    }
    var closed = types == 0 ? owner : owner.MakeGenericType(typeof(int));
    var method = closed.GetMethods(flags).Single(m => m.MetadataToken == definition.MetadataToken);
    if (argsCount != 0) method = method.MakeGenericMethod(Enumerable.Repeat(typeof(int), argsCount).ToArray());
    Record($"def {definition.MetadataToken} {types} {argsCount}", method);
    ++definitions;
}
int specs = pe.GetMetadataReader().GetTableRowCount(TableIndex.MethodSpec);
for (int row = 1; row <= specs; ++row)
{
    int token = 0x2b000000 | row;
    var method = (MethodInfo)module.ResolveMethod(token, [typeof(int)], [typeof(int)]);
    Record($"spec {token} 1 1", method);
}
Console.WriteLine($"Microsoft .NET {Environment.Version} definitions={definitions} specs={specs} " +
                  $"returned={success} exceptions={exceptions} arity={wrong}");
