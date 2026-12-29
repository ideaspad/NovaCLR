using System;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Text;
using Sample;

using var output = new StreamWriter(args[0], false, new UTF8Encoding(false));
var assembly = typeof(Child).Assembly;
var types = assembly.GetTypes().OrderBy(t => t.MetadataToken).ToArray();
static int Token(MemberInfo info) => info?.MetadataToken ?? 0;
static string Describe(MemberInfo member)
{
    var property = member as PropertyInfo;
    return $"{Token(member)}:{Token(member.DeclaringType)}:{member.Name}:" +
           $"{Token(property?.GetGetMethod(true))}:{Token(property?.GetSetMethod(true))}";
}
void Record(string query, string expected) => output.WriteLine($"{query}\t{expected}");
Record("types", string.Join(",", types.Select(t =>
    $"{Token(t)}:{Token(t.DeclaringType)}:{t.FullName}:{(t.IsVisible ? 1 : 0)}")));
foreach (var type in types)
{
    string name = type.FullName;
    Record($"type 0 {name}", Token(assembly.GetType(name)).ToString());
    Record($"type 1 {name.ToUpperInvariant()}", Token(assembly.GetType(name.ToUpperInvariant(), false, true)).ToString());
    Record($"type 0 {name.ToUpperInvariant()}", Token(assembly.GetType(name.ToUpperInvariant())).ToString());
}
Record("type 0 Missing.Type", Token(assembly.GetType("Missing.Type")).ToString());

foreach (var type in types)
foreach (var kind in new[] {MemberTypes.Field, MemberTypes.Method, MemberTypes.Property})
{
    var names = type.GetMembers((BindingFlags)60)
        .Where(m => m.MemberType == kind && m.Module == assembly.ManifestModule)
        .Select(m => m.Name).Append("Absent").Distinct().ToArray();
    for (int bits = 0; bits <= 127; ++bits)
    {
        var flags = (BindingFlags)bits;
        var members = type.GetMembers(flags)
            .Where(m => m.MemberType == kind && m.Module == assembly.ManifestModule)
            .OrderBy(Token);
        string key = $"{Token(type)} {kind} {bits}";
        Record($"enum {key}", string.Join(",", members.Select(Describe)));
        if ((bits & 12) == 0 || (bits & 48) == 0) continue;
        foreach (var original in names)
        {
            string name = flags.HasFlag(BindingFlags.IgnoreCase) ? original.ToUpperInvariant() : original;
            string expected;
            try
            {
                MemberInfo member = kind switch
                {
                    MemberTypes.Method => type.GetMethod(name, flags),
                    MemberTypes.Property => type.GetProperty(name, flags),
                    _ => type.GetField(name, flags)
                };
                expected = Token(member).ToString();
            }
            catch (AmbiguousMatchException) { expected = "ambiguous"; }
            Record($"find {key} {name}", expected);
        }
    }
}

foreach (var name in new[] { "Twice", "Divide", "ValueOf", "Useful", "Same", "Choose" })
{
    var method = typeof(Child).GetMethod(name, (BindingFlags)120, [typeof(int)]);
    try
    {
        method.Invoke(null, []);
        throw new Exception("accepted wrong parameter count");
    }
    catch (TargetParameterCountException)
    {
        Record($"arity {Token(typeof(Child))} {name}", $"{Token(method)}:rejected");
    }
    foreach (int arg in new[] { 0, 7, -13 })
    {
        string result;
        try { result = method.Invoke(null, [arg]).ToString(); }
        catch (TargetInvocationException e) { result = e.InnerException.GetType().FullName; }
        Record($"invoke {Token(typeof(Child))} {name} {arg}", $"{Token(method)}:{result}");
    }
}
Console.WriteLine($"Microsoft .NET {Environment.Version}, {types.Length} types");
