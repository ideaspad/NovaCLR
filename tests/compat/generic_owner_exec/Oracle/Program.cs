using System.Buffers.Binary;
using System.Globalization;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using static OwnerCases;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
var module = typeof(OwnerCases).Module;
using var pe = new PEReader(File.OpenRead(module.FullyQualifiedName));
var metadata = pe.GetMetadataReader();
var word = typeof(int);
var text = typeof(string);
var tiny = typeof(Tiny);
var allowed = new[] { word, text, tiny };
using var trace = new StreamWriter("owners.txt");
int samples = 0;

// Only the known C# wrappers are decoded. Method operands must be real calls,
// not byte patterns that happen to occur inside other metadata operands.
static List<int> Calls(MethodInfo wrapper)
{
    byte[] il = wrapper.GetMethodBody()!.GetILAsByteArray()!;
    var targets = new List<int>();
    for (int i = 0; i < il.Length;)
    {
        switch (il[i++])
        {
            case >= 0x02 and <= 0x0d or >= 0x14 and <= 0x1e or 0x2a or 0x58 or 0x59 or 0x5a or 0x66:
                break;
            case 0x12 or 0x1f or >= 0x2b and <= 0x37:
                ++i;
                break;
            case 0x6f or 0x72 or 0x7b or 0x7d:
                i += 4;
                break;
            case 0x28:
                targets.Add(BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(i)));
                i += 4;
                break;
            default:
                throw new InvalidDataException($"Unexpected {wrapper.Name} IL {Convert.ToHexString(il)}");
        }
    }
    return targets;
}

void VerifyCall(int token, string name, Type owner, Type? methodType,
                Type[]? typeArguments = null, Type[]? methodArguments = null)
{
    var handle = MetadataTokens.EntityHandle(token);
    if (methodType != null)
    {
        if (handle.Kind != HandleKind.MethodSpecification)
            throw new InvalidDataException("Generic call requires MethodSpec");
        handle = metadata.GetMethodSpecification((MethodSpecificationHandle)handle).Method;
    }
    if (handle.Kind != HandleKind.MemberReference)
        throw new InvalidDataException("Expected MemberRef on a closed owner");
    var member = metadata.GetMemberReference((MemberReferenceHandle)handle);
    var closed = typeof(Ops<>).MakeGenericType(owner);
    var expected = closed.GetMethod(name)!;
    if (methodType != null)
        expected = expected.MakeGenericMethod(methodType);
    if (member.Parent.Kind != HandleKind.TypeSpecification ||
        module.ResolveType(MetadataTokens.GetToken(member.Parent), typeArguments, methodArguments) != closed ||
        module.ResolveMethod(token, typeArguments, methodArguments) != expected ||
        expected.Module != module || !expected.IsStatic || expected.ContainsGenericParameters ||
        !allowed.Contains(expected.ReturnType))
        throw new InvalidDataException($"Unexpected target 0x{token:X8} for {expected}");
}

var forward = typeof(Ops<>).GetMethod("Forward")!;
int inner = Calls(forward).Single();
VerifyCall(inner, "Select", text, word, [word], [text]);
VerifyCall(inner, "Select", word, tiny, [tiny], [word]);
var empty = typeof(Ops<>).GetMethod("Empty")!;
byte[] bytes = empty.GetMethodBody()!.GetILAsByteArray()!;
if (bytes.Length != 10 || !bytes.AsSpan(0, 4).SequenceEqual(new byte[] { 0x12, 0, 0xfe, 0x15 }) ||
    bytes[8] != 6 || bytes[9] != 0x2a)
    throw new InvalidDataException($"Unexpected default IL {Convert.ToHexString(bytes)}");
int parameter = BinaryPrimitives.ReadInt32LittleEndian(bytes.AsSpan(4));
if (parameter >> 24 != 0x1b || allowed.Any(t => module.ResolveType(parameter, [t], null) != t))
    throw new InvalidDataException("Expected TypeSpec !0");
var reset = typeof(Ops<>).GetMethod("Reset")!.GetMethodBody()!.GetILAsByteArray()!;
if (reset.Length != 10 || !reset.AsSpan(0, 4).SequenceEqual(new byte[] { 0x0f, 0, 0xfe, 0x15 }) ||
    BinaryPrimitives.ReadInt32LittleEndian(reset.AsSpan(4)) != parameter || reset[8] != 2 || reset[9] != 0x2a)
    throw new InvalidDataException($"Unexpected reset IL {Convert.ToHexString(reset)}");
Console.WriteLine($"Forward 0x{inner:X8} Empty {Convert.ToHexString(bytes)} Reset {Convert.ToHexString(reset)}");

void Check(Func<int, int> entry, Func<int, int> expected, string target,
           params (Type Owner, Type? Argument)[] calls)
{
    var tokens = Calls(entry.Method);
    if (tokens.Count != calls.Length)
        throw new InvalidDataException($"Unexpected call count {entry.Method.Name}");
    for (int i = 0; i < tokens.Count; ++i)
        VerifyCall(tokens[i], target, calls[i].Owner, calls[i].Argument);
    Console.WriteLine($"{entry.Method.Name} {target} {string.Join(' ', tokens.Select(t => $"0x{t:X8}"))}");
    Run(entry, expected);
}

void Run(Func<int, int> entry, Func<int, int> expected)
{
    trace.Write(entry.Method.Name);
    foreach (int input in new[] { int.MinValue, -7, -2, -1, 0, 1, 2, 3, int.MaxValue })
    {
        int value = entry(input);
        if (value != expected(input))
            throw new InvalidDataException($"{entry.Method.Name}({input}) returned {value}");
        trace.Write($" {input} {value}");
        ++samples;
    }
    trace.WriteLine();
}

void CheckException(Func<int, int> entry, Type argument, bool direct = false)
{
    var failure = typeof(OwnerCases).GetNestedType("PrivateFailure", BindingFlags.NonPublic)!;
    const BindingFlags flags = BindingFlags.NonPublic | BindingFlags.Static;
    var ctor = failure.GetConstructors(BindingFlags.NonPublic | BindingFlags.Instance).Single();
    var factory = failure.GetMethod("New", flags)!.MakeGenericMethod(argument);
    var helper = direct ? failure.GetMethod("Direct", flags)! :
        failure.GetMethod("Exercise", flags)!.MakeGenericMethod(argument);
    int target = Calls(entry.Method).Single();
    if (!failure.IsNestedPrivate || failure.BaseType != typeof(Exception) ||
        !ctor.IsPrivate || ctor.GetParameters().Length != 0 || !factory.IsPrivate ||
        module.ResolveMethod(target) != helper)
        throw new InvalidDataException($"Unexpected exception entry {entry.Method.Name}");

    var body = helper.GetMethodBody()!;
    var clause = body.ExceptionHandlingClauses.Single();
    byte[] code = body.GetILAsByteArray()!;
    int call = BinaryPrimitives.ReadInt32LittleEndian(code.AsSpan(1));
    if (clause.Flags != ExceptionHandlingClauseOptions.Clause || clause.CatchType != failure ||
        clause.TryOffset != 0 || clause.TryLength != 6 || code[0] != 0x28 || code[5] != 0x7a ||
        call >> 24 != 0x2b || module.ResolveMethod(call, null, helper.GetGenericArguments()) != factory)
        throw new InvalidDataException($"Unexpected exception factory call {Convert.ToHexString(code)}");

    byte[] il = factory.GetMethodBody()!.GetILAsByteArray()!;
    if (il.Length != 6 || il[0] != 0x73 || il[5] != 0x2a ||
        module.ResolveMethod(BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(1))) != ctor)
        throw new InvalidDataException($"Unexpected exception constructor {Convert.ToHexString(il)}");
    Console.WriteLine($"{entry.Method.Name} New<{argument.Name}> 0x{call:X8} ctor 0x{ctor.MetadataToken:X8}");
    Run(entry, x => unchecked(x + (direct ? -5 : 7)));
}

Check(Word, x => x, "Identity", (word, null));
Check(Text, x => x < 0 ? 3 : 2, "Identity", (text, null));
Check(Record, x => unchecked(x - 7), "Identity", (tiny, null));
Check(Ordered, x => unchecked(3 * x + 1), "Identity", (word, null), (text, null), (tiny, null));
Check(Reversed, x => unchecked(3 * x - 10), "Identity", (tiny, null), (text, null), (word, null));
Check(PickText, x => x < 0 ? 4 : 5, "Select", (word, text));
Check(PickWord, x => unchecked(x + 13), "Select", (tiny, word));
Check(PickRecord, x => unchecked(x - 11), "Select", (text, tiny));
Check(Exchange, x => unchecked(3 * x + 8), "Select", (word, text), (text, word), (word, tiny));
Check(ReverseExchange, x => unchecked(8 - 2 * x), "Select", (word, tiny), (text, word), (word, text));
Check(EmptyWord, x => x, "Empty", (word, null));
Check(EmptyText, x => x, "Empty", (text, null));
Check(EmptyRecord, x => unchecked(-x), "Empty", (tiny, null));
Check(Defaults, x => x, "Empty", (tiny, null), (word, null), (text, null));
Check(RelayWord, x => unchecked(x + 3), "Forward", (word, text));
Check(RelayRecord, x => unchecked(x - 5), "Forward", (tiny, word));
Check(Clear, x => unchecked(x + 5), "Reset", (text, null));
Check(Reinitialize, x => unchecked(x - 7), "Reset", (text, null), (text, null));
CheckException(ExceptionWord, word);
CheckException(ExceptionText, text);
CheckException(ExceptionDirect, text, direct: true);
// Resolve the same open MethodSpec in opposite declaring and method scopes.
int projected = Calls(typeof(Lane<>).GetMethod("Flip")!).Single();
foreach (var (left, right) in new[] {
    (typeof(Parcel<int>), typeof(Parcel<uint>)),
    (typeof(Parcel<uint>), typeof(Parcel<int>))
})
{
    var expected = typeof(Lane<>).MakeGenericType(right).GetMethod("Mark")!.MakeGenericMethod(left);
    if (projected >> 24 != 0x2b || module.ResolveMethod(projected, [left], [right]) != expected ||
        module.ResolveType(parameter, [left], null) != left ||
        module.ResolveType(parameter, [left.MakeArrayType()], null) != left.MakeArrayType())
        throw new InvalidDataException($"Unexpected nested generic projection 0x{projected:X8}");
}
var clear = typeof(Lane<>).GetMethod("Clear")!.GetMethodBody()!.GetILAsByteArray()!;
int methodParameter = BinaryPrimitives.ReadInt32LittleEndian(clear.AsSpan(4));
if (clear.Length != 10 || !clear.AsSpan(0, 4).SequenceEqual(reset.AsSpan(0, 4)) ||
    !clear.AsSpan(8).SequenceEqual(reset.AsSpan(8)) || methodParameter >> 24 != 0x1b ||
    module.ResolveType(methodParameter, [typeof(Parcel<int>[])], [typeof(Parcel<uint>[])]) != typeof(Parcel<uint>[]))
    throw new InvalidDataException($"Unexpected !!0 reset {Convert.ToHexString(clear)}");
Console.WriteLine($"Flip 0x{projected:X8} Clear {Convert.ToHexString(clear)}");
Run(Marks, x => unchecked(x + 45));
Run(Flipped, x => unchecked(x - 18));
Run(ParcelRelay, x => unchecked(3 * x - 12));
Run(VectorRelay, x => unchecked(3 * x + 7));
Run(MixedRelay, x => unchecked(x + 4));
Run(VectorDefault, x => unchecked(x));
Console.WriteLine($"{Environment.Version} samples={samples}");
