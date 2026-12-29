using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Text;
using Tags;

static string Scalar(CustomAttributeTypedArgument arg) => arg.Value switch
{
    null => "-",
    Type t => t.FullName,
    string s => "x" + Convert.ToHexString(Encoding.UTF8.GetBytes(s)),
    bool v => v ? "1" : "0",
    char v => ((ushort)v).ToString("X"),
    float v => BitConverter.SingleToUInt32Bits(v).ToString("X"),
    double v => BitConverter.DoubleToUInt64Bits(v).ToString("X"),
    IFormattable v => v.ToString("X", null),
    _ => throw new NotSupportedException(arg.ArgumentType.FullName)
};

static string Format(CustomAttributeTypedArgument arg)
{
    var value = arg.Value is IList<CustomAttributeTypedArgument> items
        ? "[" + string.Join(",", arg.ArgumentType == typeof(object[])
            ? items.Select(Format) : items.Select(Scalar)) + "]" : Scalar(arg);
    return $"{arg.ArgumentType.FullName}={value}";
}

Type type = typeof(Tagged<>);
Assembly assembly = type.Assembly;
using var pe = new PEReader(File.OpenRead(assembly.Location));
var metadata = pe.GetMetadataReader();
using var output = new StreamWriter(args[0], false, new UTF8Encoding(false));
var entries = metadata.CustomAttributes.Select(h =>
{
    var row = metadata.GetCustomAttribute(h);
    return (Token: MetadataTokens.GetToken(h), Parent: MetadataTokens.GetToken(row.Parent),
            Constructor: MetadataTokens.GetToken(row.Constructor));
}).ToArray();
output.WriteLine("rows\t" + string.Join(",", entries.Select(e => $"{e.Token}:{e.Parent}:{e.Constructor}")));
int total = 0;
void Record(int target, IList<CustomAttributeData> decorations)
{
    var pending = entries.Where(e => e.Parent == target).ToList();
    foreach (var data in decorations)
    {
        var owner = data.AttributeType;
        if (owner != typeof(MarkAttribute) && owner != typeof(RichAttribute) && owner != typeof(AssemblyMetadataAttribute)
            && owner != typeof(ObsoleteAttribute)) continue;
        int position = pending.FindIndex(e =>
        {
            if (owner.Assembly == assembly) return e.Constructor == data.Constructor.MetadataToken;
            if ((e.Constructor >> 24) != 10) return false;
            var ctor = metadata.GetMemberReference(MetadataTokens.MemberReferenceHandle(e.Constructor & 0xffffff));
            var reference = metadata.GetTypeReference((TypeReferenceHandle)ctor.Parent);
            return metadata.GetString(reference.Name) == owner.Name &&
                   metadata.GetString(reference.Namespace) == owner.Namespace &&
                   metadata.GetString(ctor.Name) == ".ctor";
        });
        if (position < 0) throw new InvalidDataException("missing attribute constructor");
        var row = pending[position];
        pending.RemoveAt(position);
        if (data.ConstructorArguments.Any(a => a.ArgumentType == typeof(DayOfWeek) ||
                                                 a.Value is Type t && t.IsConstructedGenericType))
        {
            output.WriteLine($"unsupported {row.Token}\t5");
            continue;
        }
        var fixedArgs = string.Join(";", data.ConstructorArguments.Select(Format));
        var named = data.NamedArguments.Select(a =>
            $"{(a.IsField ? 'F' : 'P')}:{a.MemberName}:{Format(a.TypedValue)}").Order(StringComparer.Ordinal);
        output.WriteLine($"data {row.Token}\t{target}:{row.Constructor}:{owner.FullName}|{fixedArgs}|{string.Join(";", named)}");
        ++total;
    }
}

Record(0x20000001, assembly.GetCustomAttributesData());
Record(1, type.Module.GetCustomAttributesData());
Record(type.MetadataToken, type.GetCustomAttributesData());
Record(typeof(Records).MetadataToken, typeof(Records).GetCustomAttributesData());
foreach (var item in type.GetGenericArguments()) Record(item.MetadataToken, item.GetCustomAttributesData());
foreach (var member in type.GetMembers((BindingFlags)62))
{
    Record(member.MetadataToken, member.GetCustomAttributesData());
    if (member is MethodInfo method && method.Name == "Score")
    {
        var ret = method.ReturnParameter;
        Record(ret.MetadataToken, ret.GetCustomAttributesData());
        foreach (var param in method.GetParameters()) Record(param.MetadataToken, param.GetCustomAttributesData());
    }
}
Console.WriteLine($"Microsoft .NET {Environment.Version} rows={entries.Length} decoded={total}");
