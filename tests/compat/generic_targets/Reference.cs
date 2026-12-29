using System.Buffers.Binary;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Security.Cryptography;
using System.Text.Json;

// Query only the pinned reference CoreLib's interface map. Priority.dll is
// read as PE metadata and IL, never loaded into the reference runtime.
var core = typeof(int).Assembly;
if (Environment.Version != new Version(10, 0, 14) ||
    Convert.ToHexStringLower(SHA256.HashData(File.ReadAllBytes(core.Location))) != args[2])
    throw new InvalidDataException("Wrong reference implementation");
using var pe = new PEReader(File.OpenRead(args[0]));
var md = pe.GetMetadataReader();
using var doc = JsonDocument.Parse(File.ReadAllBytes(args[1]));

static int Hex(JsonElement token) => Convert.ToInt32(token.GetString(), 16);
Type[] Types(JsonElement values) => values.EnumerateArray()
    .Select(t => core.GetType("System." + t.GetString(), throwOnError: true)!)
    .ToArray();

static MethodInfo Close(MethodInfo method, Type[] arguments)
{
    var result = arguments.Length == 0 ? method : method.MakeGenericMethod(arguments);
    if (result.ContainsGenericParameters || result.GetGenericArguments().Length != arguments.Length)
        throw new InvalidDataException("Open method");
    return result;
}

foreach (var row in doc.RootElement.GetProperty("contexts").EnumerateArray())
{
    var helper = row.GetProperty("helper_site");
    var token = MetadataTokens.EntityHandle(Hex(helper[0]));
    var method = md.GetMethodDefinition((MethodDefinitionHandle)token);
    byte[] il = pe.GetMethodBody(method.RelativeVirtualAddress).GetILBytes()!;
    int pos = Convert.ToInt32(helper[1].GetString()![3..], 16);
    var callerArgs = Types(row.GetProperty("caller_arguments"));
    if (callerArgs.Length != method.GetGenericParameters().Count || pos < 6 || pos + 5 > il.Length ||
        il[pos - 6] != 0xfe || il[pos - 5] != 0x16 || il[pos] is not (0x28 or 0x6f) ||
        BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(pos + 1)) != Hex(helper[2]))
        throw new InvalidDataException($"Expected a constrained call at {helper}");
    int constraint = BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(pos - 4));
    var spec = md.GetTypeSpecification((TypeSpecificationHandle)MetadataTokens.EntityHandle(constraint));
    var blob = md.GetBlobReader(spec.Signature);
    if (blob.ReadSignatureTypeCode() != SignatureTypeCode.GenericMethodParameter)
        throw new InvalidDataException("Expected a method parameter constraint");
    int parameter = blob.ReadCompressedInteger();
    if (blob.RemainingBytes != 0 || (uint)parameter >= (uint)callerArgs.Length)
        throw new InvalidDataException("Invalid constraint argument");
    var receiver = callerArgs[parameter];
    var slot = row.GetProperty("interface_slot");
    var face = core.GetType(row.GetProperty("owner").GetString()!, throwOnError: true)!
        .MakeGenericType(Types(row.GetProperty("type_arguments")));
    if (core.GetName().Name != slot[0].GetString() || core.ManifestModule.ModuleVersionId != slot[1].GetGuid()
        || !face.IsInterface || !face.IsAssignableFrom(receiver))
        throw new InvalidDataException("Wrong interface or receiver");
    var map = receiver.GetInterfaceMap(face);
    var index = Enumerable.Range(0, map.InterfaceMethods.Length)
        .Single(i => map.InterfaceMethods[i].MetadataToken == Hex(slot[2]));
    var methodArgs = Types(row.GetProperty("method_arguments"));
    var declaration = Close(map.InterfaceMethods[index], methodArgs);
    var target = Close(map.TargetMethods[index], methodArgs);
    if (declaration.DeclaringType != face || declaration.Name != row.GetProperty("name").GetString() ||
        !declaration.IsVirtual || declaration.IsStatic != (il[pos] == 0x28) ||
        target.IsAbstract || target.Module != core.ManifestModule ||
        target.IsStatic != declaration.IsStatic || target.ReturnType != declaration.ReturnType ||
        !target.GetParameters().Select(p => p.ParameterType)
            .SequenceEqual(declaration.GetParameters().Select(p => p.ParameterType)))
        throw new InvalidDataException("Interface map signature mismatch");
    var bytes = target.GetMethodBody()?.GetILAsByteArray();
    Console.WriteLine(JsonSerializer.Serialize(new {
        receiver = receiver.FullName, constraint = $"{constraint:X8}", argument_index = parameter,
        slot = $"{declaration.MetadataToken:X8}", is_static = declaration.IsStatic,
        declaring_type = target.DeclaringType!.ToString(), target = $"{target.MetadataToken:X8}",
        name = target.Name, module = core.GetName().Name, mvid = target.Module.ModuleVersionId,
        default_body = target.DeclaringType.IsInterface, il_bytes = bytes?.Length ?? 0,
        il_sha256 = bytes == null ? null : Convert.ToHexStringLower(SHA256.HashData(bytes))
    }));
}
