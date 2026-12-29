using System.Buffers.Binary;
using System.Reflection;
using System.Reflection.Emit;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text.Json;

// Isolated Microsoft .NET reference process. Only the trusted suite runs here.
var assembly = typeof(Language14).Assembly;
const BindingFlags Declared = BindingFlags.Public | BindingFlags.NonPublic |
                              BindingFlags.Static | BindingFlags.Instance | BindingFlags.DeclaredOnly;
var opcodes = typeof(OpCodes).GetFields(BindingFlags.Public | BindingFlags.Static)
    .Select(field => (OpCode)field.GetValue(null)!)
    .ToDictionary(op => unchecked((ushort)op.Value));
var entries = typeof(Language14).GetMethods(Declared).Where(m => m.IsPublic)
    .OrderBy(m => m.MetadataToken).ToArray();
var results = new Dictionary<string, int>();
foreach (var entry in entries)
{
    if (entry.IsGenericMethod || !entry.IsStatic || entry.ReturnType != typeof(int) ||
        entry.GetParameters().Length != 0)
        throw new InvalidDataException($"Unexpected host signature: {entry}");
    var invoke = entry.CreateDelegate<Func<int>>();
    int value = invoke();
    if (invoke() != value)
        throw new InvalidDataException($"Result changed on repeat: {entry}");
    results.Add(entry.Name, value);
}

var methods = assembly.GetTypes()
    .SelectMany(type => type.GetMethods(Declared).Cast<MethodBase>().Concat(type.GetConstructors(Declared)))
    .OrderBy(method => method.MetadataToken)
    .Select(method =>
    {
        var body = method.GetMethodBody();
        byte[]? il = body?.GetILAsByteArray();
        return new
        {
            type = method.DeclaringType!.FullName,
            method = method.ToString(),
            token = method.MetadataToken,
            il = il is null ? null : Convert.ToHexString(il),
            references = il is null ? null : References(method, il),
            catches = body?.ExceptionHandlingClauses
                .Where(c => c.Flags == ExceptionHandlingClauseOptions.Clause)
                .Select(c => c.CatchType!.FullName)
        };
    }).ToArray();

Console.WriteLine(JsonSerializer.Serialize(new
{
    runtime = RuntimeInformation.FrameworkDescription,
    architecture = RuntimeInformation.ProcessArchitecture.ToString(),
    assembly = assembly.FullName,
    mvid = assembly.ManifestModule.ModuleVersionId,
    sha256 = Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(assembly.Location))),
    results,
    methods
}));

// Inspect real metadata operands, including delegate targets and field accesses.
// All IL belongs to the SDK-built fixture. No external assembly is an input.
List<object> References(MethodBase method, byte[] il)
{
    var references = new List<object>();
    for (int pc = 0; pc < il.Length;)
    {
        int offset = pc;
        ushort code = il[pc++];
        if (code == 0xfe)
            code = (ushort)(0xfe00 | il[pc++]);
        var op = opcodes[code];
        int width = op.OperandType switch
        {
            OperandType.InlineNone => 0,
            OperandType.ShortInlineBrTarget or OperandType.ShortInlineI or OperandType.ShortInlineVar => 1,
            OperandType.InlineVar => 2,
            OperandType.InlineI8 or OperandType.InlineR => 8,
            OperandType.InlineSwitch => checked(4 + 4 * BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(pc))),
            _ => 4
        };
        if (width < 0 || width > il.Length - pc)
            throw new InvalidDataException($"Bad operand in {method} at {offset}");
        if (op.OperandType is OperandType.InlineMethod or OperandType.InlineField)
        {
            int token = BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(pc));
            var member = method.Module.ResolveMember(token, method.DeclaringType!.GetGenericArguments(),
                method.IsGenericMethod ? method.GetGenericArguments() : null)!;
            references.Add(new { offset, opcode = op.Name, token, type = member.DeclaringType!.FullName,
                                 target = member.ToString(), definition = member.MetadataToken });
        }
        pc += width;
    }
    return references;
}
