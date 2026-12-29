using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Text;
using Reflected;

var module = typeof(Actions).Module;
using var pe = new PEReader(File.OpenRead(module.FullyQualifiedName));
var metadata = pe.GetMetadataReader();
using var output = new StreamWriter(args[0], false, new UTF8Encoding(false));
const BindingFlags scope = BindingFlags.DeclaredOnly | BindingFlags.Public | BindingFlags.NonPublic |
                           BindingFlags.Instance | BindingFlags.Static;
Type[] choices = [typeof(int), typeof(string), typeof(object), typeof(Parent), typeof(Child),
                  typeof(Hidden), typeof(Point)];

static string Format(Type t)
{
    if (t.IsGenericParameter)
        return (t.DeclaringMethod == null ? "!" : "!!") + t.GenericParameterPosition;
    if (t.IsByRef) return Format(t.GetElementType()) + "&";
    if (t.IsArray) return Format(t.GetElementType()) + "[" + new string(',', t.GetArrayRank() - 1) + "]";
    if (t.IsGenericType)
        return t.GetGenericTypeDefinition().FullName + "<" +
               string.Join(",", t.GetGenericArguments().Select(Format)) + ">";
    return t.FullName;
}

string Generic(Type t)
{
    var param = metadata.GetGenericParameter(MetadataTokens.GenericParameterHandle(t.MetadataToken & 0xffffff));
    var bounds = param.GetConstraints()
        .Select(h => MetadataTokens.GetToken(metadata.GetGenericParameterConstraint(h).Type)).ToArray();
    if (bounds.Length != t.GetGenericParameterConstraints().Length) throw new InvalidDataException();
    return $"{t.MetadataToken}:{t.Name}:{(int)t.GenericParameterAttributes}:{string.Join(",", bounds)}";
}

static string Parameter(ParameterInfo p)
{
    int token = (p.MetadataToken & 0xffffff) == 0 ? 0 : p.MetadataToken;
    return $"{token}:{p.Name}:{(int)p.Attributes}:{Format(p.ParameterType)}";
}

string Describe(MethodInfo method)
{
    var owner = method.DeclaringType;
    var args = method.GetGenericArguments();
    string declaration = "";
    if (method.ContainsGenericParameters)
        declaration = string.Join(";", owner.GetGenericArguments().Concat(args).Select(Generic));
    return $"{method.MetadataToken}:{owner.MetadataToken}:{method.Name}:{(int)method.Attributes}:" +
           $"{(method.IsGenericMethodDefinition ? 1 : 0)}:{(method.ContainsGenericParameters ? 1 : 0)}|" +
           $"{Format(owner)}|{string.Join(",", args.Select(Format))}|{declaration}|" +
           $"{Parameter(method.ReturnParameter)}|{string.Join(";", method.GetParameters().Select(Parameter))}";
}

static string Codes(Type[] types) => types.Length == 0 ? "-" : string.Join(",", types.Select(t =>
    t == typeof(int) ? "i" : t == typeof(string) ? "s" : t == typeof(object) ? "o" :
    (t.IsValueType ? "V" : "C") + t.MetadataToken));

IEnumerable<Type[]> Candidates(int count)
{
    if (count == 0) yield return [];
    else
        foreach (var prefix in Candidates(count - 1))
        foreach (var t in choices)
            yield return [..prefix, t];
}

int opened = 0, accepted = 0, rejected = 0;
foreach (Type owner in new[] { typeof(Actions), typeof(Holder<>) })
foreach (var definition in owner.GetMethods(scope).OrderBy(m => m.MetadataToken))
{
    output.WriteLine($"open {definition.MetadataToken}\t{Describe(definition)}");
    ++opened;
    int arity = definition.GetGenericArguments().Length;
    foreach (Type[] types in Candidates(owner.GetGenericArguments().Length))
    foreach (Type[] methods in Candidates(arity).Append(arity == 0 ? [typeof(int)] : Array.Empty<Type>()))
    {
        string query = $"make {definition.MetadataToken} {Codes(types)} {Codes(methods)}";
        MethodInfo result;
        try
        {
            var type = types.Length == 0 ? owner : owner.MakeGenericType(types);
            result = type.GetMethods(scope).Single(m => m.MetadataToken == definition.MetadataToken);
            if (arity != 0 || methods.Length != 0) result = result.MakeGenericMethod(methods);
        }
        catch (Exception e) when (e is ArgumentException || (arity == 0 && e is InvalidOperationException))
        {
            output.WriteLine($"{query}\trejected");
            ++rejected;
            continue;
        }
        if (result.ContainsGenericParameters) throw new InvalidDataException();
        output.WriteLine($"{query}\t{Describe(result)}");
        ++accepted;
    }
}
int specs = metadata.GetTableRowCount(TableIndex.MethodSpec);
int missing = 0;
for (int row = 1; row <= specs; ++row)
{
    int token = 0x2b000000 | row;
    (Type[] Types, Type[] Methods)[] contexts = [
        ([], []), ([typeof(Child)], [typeof(Point)]), ([typeof(Parent)], [typeof(string)])];
    foreach (var (types, methods) in contexts)
    {
        string query = $"resolve {token} {Codes(types)} {Codes(methods)}";
        MethodInfo resolved;
        try
        {
            resolved = (MethodInfo)module.ResolveMethod(token, types, methods);
        }
        catch (ArgumentException e) when (types.Length == 0 && e.InnerException is BadImageFormatException)
        {
            output.WriteLine($"{query}\tunbound");
            ++missing;
            continue;
        }
        if (resolved.Module != module || resolved.ContainsGenericParameters) throw new InvalidDataException();
        output.WriteLine($"{query}\t{Describe(resolved)}");
    }
}
Console.WriteLine($"Microsoft .NET {Environment.Version} open={opened} closed={accepted} " +
                  $"rejected={rejected} specs={specs} missingContext={missing}");
