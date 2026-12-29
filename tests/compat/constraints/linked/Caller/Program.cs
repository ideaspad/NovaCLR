using Components;
using System;
using System.Buffers.Binary;
using System.Collections.Generic;
using System.IO;
using System.Reflection;
using System.Reflection.Emit;

public class ClientMarker { }
public class ClientChild : ClientMarker { }
public class LocalBox<T> { }
public static class MixedSites
{
    public static int Raw() => Blend<ClientMarker>.Read<int>();
    public static int Inverted() => Inverse<ClientMarker>.Read<int>();
    public static int Nested() => NestedBlend<LocalBox<ClientMarker[]>>.Read<int>();
    public static int LeftGood() => Blend<ClientMarker>.NeedLeft<Native>();
    public static int LeftBad() => Blend<ClientMarker>.NeedLeft<ClientMarker>();
    public static int RightGood() => Blend<ClientMarker>.NeedRight<ClientChild>();
    public static int RightBad() => Blend<ClientMarker>.NeedRight<Native>();
    public static int Dropped() => Dropping<ClientMarker>.Read<int>();
    public static int DroppedBad() => Dropping<int>.Read<int>();
    public static int MethodOnly() => Dropping<ClientMarker>.Read<ClientMarker>();
    public static int SourceOnly() => SourceBlend<ClientMarker>.Read<int>();
    public static int TargetOnly() => Blend<Native>.Read<int>();
}

public static class HierarchySites
{
    public static int Distinct() => Flow<ClientMarker>.Read<int>();
    public static int Composed() => Flow<LocalBox<ClientMarker[]>>.Read<int>();
    public static int Constraint() => Flow<ClientMarker>.Check<ClientChild>();
    public static int WrongScope() => Flow<ClientMarker>.Check<Native>();
    public static int Scalar() => Rotate<int, uint>.Read<long>();
    public static int MethodFailure() => Rotate<int, uint>.Read<string>();
    public static int Erased() => Discard<int>.Read<int>();
    public static int ErasedName() => Discard<ClientMarker>.Read<int>();
    public static int ReferenceFlag() => Retained<ClientMarker>.Read<int>();
    public static int ReferenceBound() => Refined<Native>.Read<int>();
    public static int MissingProof() => Unproven<int>.Read<int>();
    public static int MatchingProof() => Related<int, int>.Read<int>();
    public static int DifferentVariable() => OtherBound<int, int>.Read<int>();
    public static int DiscardedInvalid() => Guarded<int>.Read<int>();
    public static int Ordinary() => Fixed.Plain();
}

public static class HierarchyContext<T> where T : struct
{
    public static int Combined<U>() => Rotate<U, T>.Read<T>();
}

public class ClientTicket : Contracts.Ticket { }
public class ClientIssued : Issued { }
public interface IPolicy { }
public class Impostor : IPolicy { }

public static class CollectionSites
{
    public static int Numbers() => Shared.Integers<List<int>>();
    public static int Text() => Shared.Objects<List<string>>();
    public static int List() => Shared.ReadOnly<List<string>>();
    public static int Set() => Shared.Integers<HashSet<int>>();
    public static int Queue() => Shared.Integers<Queue<int>>();
    public static int Map() => Shared.Items<Dictionary<string, int>>();
    public static int Permissions() => Shared.Tickets<List<Contracts.Authority.Permit>>();
    public static int Forward<T>() where T : IEnumerable<int> => Shared.Integers<T>();
}

public static class ContractSites
{
    public static int Local() => Shared.Any<ClientTicket>();
    public static int External() => Shared.Any<Contracts.Ticket>();
    public static int Declaring() => Shared.Accept<Issued>();
    public static int Indirect() => Shared.Accept<ClientIssued>();
    public static int Nested() => Shared.Accept<Contracts.Authority.Permit>();
    public static int Wrapped() => Shared.Any<Holder<Contracts.Ticket>>();
    public static int Variant() => Shared.Read<Contracts.Envelope<Contracts.Authority.Permit>>();
    public static int Mixed() => Shared.Pair<Contracts.Envelope<Issued>, Issued>();
    public static int Caller<T>() where T : Contracts.IPolicy => Shared.Accept<T>();
}

public static class ClosedSlots
{
    public static bool Boolean(bool x) => Operations.Identity<bool>(x);
    public static char Char(char x) => Operations.Identity<char>(x);
    public static sbyte I1(sbyte x) => Operations.Identity<sbyte>(x);
    public static byte U1(byte x) => Operations.Identity<byte>(x);
    public static short I2(short x) => Operations.Identity<short>(x);
    public static ushort U2(ushort x) => Operations.Identity<ushort>(x);
    public static int I4(int x) => Operations.Identity<int>(x);
    public static uint U4(uint x) => Operations.Identity<uint>(x);
    public static long I8(long x) => Operations.Identity<long>(x);
    public static ulong U8(ulong x) => Operations.Identity<ulong>(x);
    public static nint NativeInt(nint x) => Operations.Identity<nint>(x);
    public static nuint NativeUInt(nuint x) => Operations.Identity<nuint>(x);
    public static float Single(float x) => Operations.Identity<float>(x);
    public static double Double(double x) => Operations.Identity<double>(x);
    public static string Text(string x) => Operations.Identity<string>(x);
    public static object Ref(object x) => Operations.Identity<object>(x);
    public static string[] TextVector(string[] x) => Operations.Identity<string[]>(x);
    public static object[] RefVector(object[] x) => Operations.Identity<object[]>(x);
    public static int[] SignedVector(int[] x) => Operations.Identity<int[]>(x);
    public static uint[] UnsignedVector(uint[] x) => Operations.Identity<uint[]>(x);
    public static string[][] TextVectors(string[][] x) => Operations.Identity<string[][]>(x);
    public static object[][] RefVectors(object[][] x) => Operations.Identity<object[][]>(x);
    public static string[,] TextMatrix(string[,] x) => Operations.Identity<string[,]>(x);
    public static object[,] RefMatrix(object[,] x) => Operations.Identity<object[,]>(x);
    public static int[,] SignedMatrix(int[,] x) => Operations.Identity<int[,]>(x);
    public static uint[,] UnsignedMatrix(uint[,] x) => Operations.Identity<uint[,]>(x);
    public static int[,,] Tensor(int[,,] x) => Operations.Identity<int[,,]>(x);
    public static decimal Amount(decimal x) => Operations.Identity<decimal>(x);
    public static DateTime Time(DateTime x) => Operations.Identity<DateTime>(x);
    public static Code Enumeration(Code x) => Operations.Identity<Code>(x);
    public static Code[] EnumVector(Code[] x) => Operations.Identity<Code[]>(x);
    public static Plain Ordinary(Plain x) => Operations.Identity<Plain>(x);
    public static Array BaseArray(Array x) => Operations.Identity<Array>(x);
    public static Transient StackOnly(Transient x) => Operations.IdentityByRefLike<Transient>(x);
    public static ITextList TextList(ITextList x) => Operations.Identity<ITextList>(x);
    public static IIntegerList IntList(IIntegerList x) => Operations.Identity<IIntegerList>(x);
    public static IObjectComparison Compare(IObjectComparison x) => Operations.Identity<IObjectComparison>(x);
}

public static class Local<T> where T : struct
{
    public static T Echo(T x) => x;
}

public static class Sites
{
    public static int Direct(int x) => Operations.Identity<int>(x);
    public static int Binary(int x, int y) => Operations.First<int>(x, y);
    public static int Zero() => Operations.Unit<int>();
    public static int Value(int x) => Operations.Value<int>(x);
    public static int Compare(int x) => Operations.Comparable<int>(x);
    public static int Number(int x) => Operations.Select<string>(x);
    public static int Text(string s) => Operations.Select<int>(s);
    public static int Named(Item item) => Operations.Select<int>(item);
    public static int Other(Unrelated item) => Operations.Select<int>(item);
    public static int Constructed(Container<Child> item) => Operations.Select<int>(item);
    public static int Framework(Func<int, int> f) => Operations.Select<int>(f);
    public static int Related() => Operations.Require<Child>();
    public static int Nested() => Operations.RequireNested<Container<Child>>();
    public static int TypeOnly(int x) => Ops<int>.Identity(x);
    public static int TypeAndMethod(int x) => Ops<int>.Convert<int>(x, x);
    public static int OuterAndInner(int x) => Outer<Item>.Inner<Child>.Select<int>(x);
    public static int LocalOnly(int x) => Local<int>.Echo(x);
    public static int Two(int x, int y) => Operations.Pair<int, int>(x, y);
    public static int Eight(int x) => Operations.Last<int, int, int, int, int, int, int, int>(x);
    public static int Nine(int x) => Operations.Ninth<int, int, int, int, int, int, int, int, int>(x);
    public static int Hidden(int x) => Operations.Hidden<int, string>(x);
    public static int ReferenceLocal(int x) => Operations.BadLocal<int, int>(x);
}

public static class Variable<T> where T : struct
{
    public static T ClassArg(T arg) => Ops<T>.Identity(arg);
    public static U MethodArg<U>(U arg) => Operations.Identity<U>(arg);
    public static U Mixed<U>(T x, U y) where U : IComparable<U> => Ops<T>.Convert<U>(x, y);
    public static int ValueArg<U>(int x) where U : struct => Operations.Value<U>(x);
    public static U Both<U>(T x, U y) where U : IComparable<U> => Operations.Pair<T, U>(x, y);
}

public interface IHandlers<in TIn, out TOut>
{
    Comparison<TIn> Order();
    Predicate<TIn> Match();
    Converter<TIn, TOut> Transform();
    IObserver<TIn> Receiver();
    IObservable<TOut> Sender();
}

public interface IStream<out T> { IAsyncEnumerable<T> Items(); }
public interface IChannel<TIn, TOut> : IObserver<TIn>, IObservable<TOut> { }

public static class DeclarationSites
{
    public static int Handlers() => Shared.Any<IHandlers<object, string>>();
    public static int Stream() => Shared.Any<IStream<string>>();
    public static int Channel() => Shared.Any<IChannel<object, string>>();
    public static int InputValue() => Shared.Any<IChannel<int, string>>();
    public static int OutputValue() => Shared.Any<IChannel<object, int>>();
    public static int Forward<T>() where T : IObserver<string>, IObservable<object> => Shared.Exchange<T>();
}

static class Program
{
    static string Describe(Type t)
    {
        if (t == typeof(int)) return "i4";
        if (t == typeof(uint)) return "u4";
        if (t == typeof(long)) return "i8";
        if (t.IsArray) return Describe(t.GetElementType()!) + "[" + new string(',', t.GetArrayRank() - 1) + "]";
        string module = t.Module == typeof(Native).Module ? "T" :
            t.Module == typeof(ClientMarker).Module ? "S" :
            t.Module == typeof(Contracts.Ticket).Module ? "M" : throw new InvalidDataException();
        string head = module + t.MetadataToken;
        if (!t.IsConstructedGenericType) return head;
        return head + "<" + string.Join(',', Array.ConvertAll(t.GetGenericArguments(), Describe)) + ">";
    }

    static void MixedCases(string prefix)
    {
        SignatureArrays.Projection(prefix + ".lift");
        if (typeof(Native).MetadataToken != typeof(ClientMarker).MetadataToken)
            throw new InvalidDataException();
        File.Copy(typeof(Native).Assembly.Location, prefix + ".rebased", true);
        using var writer = new StreamWriter(prefix + ".mixed");
        foreach (var site in typeof(MixedSites).GetMethods(BindingFlags.Public | BindingFlags.Static))
        {
            int token = SiteToken(site);
            writer.Write($"{site.Name} {token} ");
            try
            {
                var closed = (MethodInfo)site.Module.ResolveMethod(token)!;
                var owner = closed.DeclaringType!;
                var types = owner.GetGenericArguments();
                var methods = closed.GetGenericArguments();
                if (owner.GetGenericTypeDefinition() != typeof(PairSlots<,>)) throw new InvalidDataException();
                owner.GetGenericTypeDefinition().MakeGenericType(types);
                closed.GetGenericMethodDefinition().MakeGenericMethod(methods);
                if ((int)site.Invoke(null, null)! != 42) throw new InvalidDataException();
                writer.WriteLine($"{closed.MetadataToken} {owner.MetadataToken} " +
                    string.Join('|', Array.ConvertAll(types, Describe)) + " " +
                    string.Join('|', Array.ConvertAll(methods, Describe)));
            }
            catch (Exception e) when (e is ArgumentException or TypeLoadException or System.Security.VerificationException)
            {
                writer.WriteLine("0");
            }
        }
    }

    static void HierarchyCases(string prefix)
    {
        var root = Assembly.LoadFrom(Path.Combine(AppContext.BaseDirectory, "Depth.dll"));
        var middle = typeof(Contracts.Ticket).Assembly;
        if (middle.GetType("Contracts.Marker", true)!.MetadataToken != typeof(Native).MetadataToken ||
            typeof(Native).MetadataToken != typeof(ClientMarker).MetadataToken) throw new InvalidDataException();
        File.Copy(root.Location, prefix + ".root", true);
        File.Copy(middle.Location, prefix + ".middle", true);
        using var writer = new StreamWriter(prefix + ".paths");
        foreach (var host in new[] { typeof(HierarchySites), typeof(HierarchyContext<int>) })
        foreach (var definition in host.GetMethods(BindingFlags.Public | BindingFlags.Static))
        {
            var site = definition.IsGenericMethod ? definition.MakeGenericMethod(typeof(uint)) : definition;
            int token = SiteToken(site);
            writer.Write($"{site.Name} {token} ");
            try
            {
                var closed = (MethodInfo)site.Module.ResolveMethod(token, host.GetGenericArguments(),
                    site.GetGenericArguments())!;
                var owner = closed.DeclaringType!;
                var types = owner.GetGenericArguments();
                var methods = closed.GetGenericArguments();
                if (owner.Assembly != root) throw new InvalidDataException();
                if (owner.IsGenericType) owner.GetGenericTypeDefinition().MakeGenericType(types);
                if (closed.IsGenericMethod) closed.GetGenericMethodDefinition().MakeGenericMethod(methods);
                if ((int)site.Invoke(null, null)! != 42) throw new InvalidDataException();
                writer.WriteLine($"{closed.MetadataToken} {owner.MetadataToken} " +
                    (types.Length > 0 ? string.Join('|', Array.ConvertAll(types, Describe)) : "-") + " " +
                    (methods.Length > 0 ? string.Join('|', Array.ConvertAll(methods, Describe)) : "-"));
            }
            catch (Exception e) when (e is ArgumentException or TypeLoadException or System.Security.VerificationException)
            {
                writer.WriteLine("0");
            }
        }
    }

    internal static int SiteToken(MethodInfo site)
    {
        var il = site.GetMethodBody()!.GetILAsByteArray()!;
        if (il.Length != 6 || il[0] != 0x28 || il[5] != 0x2a) throw new InvalidDataException();
        return BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(1, 4));
    }

    static void CollectionCases(string prefix)
    {
        SignatureArrays.Compare(prefix + ".arrays");
        File.Copy(Assembly.Load("System.Collections").Location, prefix + ".collections", true);
        File.Copy(typeof(object).Assembly.Location, prefix + ".corelib", true);
        SubstitutionCases(typeof(CollectionSites), prefix + ".lists");
        SubstitutionCases(typeof(DeclarationSites), prefix + ".declarations");
    }

    static void SubstitutionCases(Type owner, string path)
    {
        var forward = owner.GetMethod("Forward")!;
        int open = SiteToken(forward);
        using var writer = new StreamWriter(path);
        writer.WriteLine(open);
        foreach (var site in owner.GetMethods(BindingFlags.Public | BindingFlags.Static))
        {
            if (site.IsGenericMethod) continue;
            int token = SiteToken(site);
            var closed = (MethodInfo)site.Module.ResolveMethod(token)!;
            var args = closed.GetGenericArguments();
            if (closed.Module != typeof(Shared).Module || args.Length != 1 || !args[0].IsConstructedGenericType)
                throw new InvalidDataException();
            closed.GetGenericMethodDefinition().MakeGenericMethod(args);
            if (!Equals(site.Invoke(null, null), closed.Invoke(null, null))) throw new InvalidDataException();
            writer.Write($"{site.Name} {token} {closed.MetadataToken} ");
            try
            {
                var substituted = (MethodInfo)forward.Module.ResolveMethod(open, null, args)!;
                substituted.GetGenericMethodDefinition().MakeGenericMethod(args);
                writer.WriteLine(substituted.MetadataToken);
            }
            catch (Exception e) when (e is ArgumentException or System.Security.VerificationException)
            {
                writer.WriteLine(0);
            }
        }
    }

    static void DirectCoreLib(string prefix)
    {
        // PersistedAssemblyBuilder uses the actual CoreLib and its full
        // public key for these TypeRefs. Resolve the very same output bytes.
        var assembly = new PersistedAssemblyBuilder(new AssemblyName("DirectCore"), typeof(object).Assembly);
        var module = assembly.DefineDynamicModule("DirectCore");
        var type = module.DefineType("Direct", TypeAttributes.Public);
        var flags = MethodAttributes.Public | MethodAttributes.Static;
        var accept = type.DefineMethod("Accept", flags, typeof(void), Type.EmptyTypes);
        var parameter = accept.DefineGenericParameters("T")[0];
        parameter.SetBaseTypeConstraint(typeof(Exception));
        accept.GetILGenerator().Emit(OpCodes.Ret);
        var site = type.DefineMethod("Site", flags, typeof(void), Type.EmptyTypes);
        var body = site.GetILGenerator();
        body.Emit(OpCodes.Call, accept.MakeGenericMethod(typeof(Exception)));
        body.Emit(OpCodes.Ret);
        type.CreateType();
        assembly.Save(prefix + ".core");
        var loaded = Assembly.Load(File.ReadAllBytes(prefix + ".core"));
        var runtime = loaded.GetType("Direct")!.GetMethod("Site")!;
        int token = SiteToken(runtime);
        var closed = (MethodInfo)runtime.Module.ResolveMethod(token)!;
        if (closed.GetGenericArguments()[0] != typeof(Exception)) throw new InvalidDataException();
        runtime.Invoke(null, null);
        File.WriteAllText(prefix + ".core.txt", $"{token} {closed.MetadataToken}");
    }

    static bool NeedsSource(Type t) =>
        t.Assembly != typeof(Shared).Assembly || Array.Exists(t.GetGenericArguments(), NeedsSource);

    static void ContractCases(string prefix)
    {
        File.Copy(typeof(Contracts.Ticket).Assembly.Location, prefix + ".contracts", true);
        using var writer = new StreamWriter(prefix + ".third");
        foreach (var site in typeof(ContractSites).GetMethods(BindingFlags.Public | BindingFlags.Static))
        {
            int token = SiteToken(site);
            Type[] contexts = site.IsGenericMethod ? [typeof(ClientTicket), typeof(Impostor)] : [typeof(void)];
            foreach (var t in contexts)
            {
                int arg = site.IsGenericMethod ? t.MetadataToken : 0;
                writer.Write($"{site.Name} {token} {arg} ");
                try
                {
                    Type[] actual = site.IsGenericMethod ? [t] : [];
                    var closed = (MethodInfo)site.Module.ResolveMethod(token, null, actual)!;
                    var types = closed.GetGenericArguments();
                    closed.GetGenericMethodDefinition().MakeGenericMethod(types);
                    if (closed.Module != typeof(Shared).Module) throw new InvalidDataException();
                    writer.WriteLine($"{closed.MetadataToken} {(Array.Exists(types, NeedsSource) ? 1 : 0)}");
                }
                catch (Exception e) when (e is ArgumentException or System.Security.VerificationException)
                {
                    writer.WriteLine("0 0");
                }
            }
        }
    }

    static void ClosedCases(string path)
    {
        using var writer = new StreamWriter(path);
        var sites = typeof(ClosedSlots).GetMethods(BindingFlags.Static | BindingFlags.Public);
        writer.WriteLine(sites.Length);
        foreach (var site in sites)
        {
            var il = site.GetMethodBody()!.GetILAsByteArray()!;
            if (il.Length < 6 || il[^6] != 0x28 || il[^1] != 0x2a) throw new InvalidDataException();
            int token = BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(il.Length - 5, 4));
            var closed = (MethodInfo)site.Module.ResolveMethod(token)!;
            if (closed.Module != typeof(Operations).Module || closed.ReturnType != site.ReturnType ||
                closed.GetGenericArguments()[0] != site.ReturnType) throw new InvalidDataException();
            writer.WriteLine($"{token} {closed.MetadataToken} {site.ReturnType.FullName}");
        }
        foreach (var constraint in typeof(ScalarConstraints).GetMethods(BindingFlags.Static | BindingFlags.Public))
        {
            int width = constraint.GetGenericArguments().Length;
            if (width is < 1 or > 2) throw new InvalidDataException();
            for (int i = 0; i < sites.Length; ++i)
            for (int j = 0; j < (width == 2 ? sites.Length : 1); ++j)
            {
                Type[] args = width == 2 ? [sites[i].ReturnType, sites[j].ReturnType] : [sites[i].ReturnType];
                bool pass = true;
                try { constraint.MakeGenericMethod(args); }
                catch (ArgumentException) { pass = false; }
                writer.WriteLine($"{constraint.Name} {constraint.MetadataToken} {width} {i} {j} {(pass ? 1 : 0)}");
            }
        }
    }

    static void Encode(TextWriter writer, Type t)
    {
        Type[] args = t.GetGenericArguments();
        int code = t == typeof(int) ? -1 : t == typeof(string) ? -2 : t == typeof(object) ? -3 : t.MetadataToken;
        writer.Write($" {code} {args.Length} {(t.IsValueType ? 1 : 0)}");
        foreach (var arg in args) Encode(writer, arg);
    }

    static void Main(string[] args)
    {
        if (args.Length == 2 && args[1] == "hierarchy")
        {
            HierarchyCases(args[0]);
            return;
        }
        if (args.Length == 2 && args[1] == "mixed")
        {
            MixedCases(args[0]);
            return;
        }
        ClosedCases(args[0] + ".closed");
        ContractCases(args[0]);
        DirectCoreLib(args[0]);
        CollectionCases(args[0]);
        // The verifier opens only explicitly supplied bytes. Register a
        // wrong identity and a real facade without its forwarded target.
        var wrong = new PersistedAssemblyBuilder(
            new AssemblyName("System.Runtime") { Version = new Version(9, 0, 0, 0) }, typeof(object).Assembly);
        wrong.DefineDynamicModule("DifferentVersion");
        wrong.Save(args[0] + ".wrong");
        File.Copy(Assembly.Load("System.Runtime").Location, args[0] + ".facade", true);
        using var log = new StreamWriter(args[0]);
        if (Sites.Two(5, 9) != 9 || Sites.Eight(7) != 7 || Sites.Nine(8) != 8)
            throw new InvalidDataException();
        Type[] inputs = [typeof(int), typeof(string), typeof(object)];
        foreach (Type siteType in new[] { typeof(Sites), typeof(Variable<>) })
        foreach (var site in siteType.GetMethods(BindingFlags.Public | BindingFlags.Static))
        {
            var il = site.GetMethodBody()!.GetILAsByteArray()!;
            if (il.Length < 6 || il[^6] != 0x28 || il[^1] != 0x2a) throw new InvalidDataException();
            int token = BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(il.Length - 5, 4));
            bool local = site.Name == nameof(Sites.LocalOnly);
            foreach (var a in siteType.IsGenericType ? inputs : new[] { typeof(int) })
            foreach (var b in site.IsGenericMethod ? inputs : new[] { typeof(int) })
            {
                log.Write($"{site.Name} {token} {(local ? 1 : 0)}");
                Encode(log, a);
                Encode(log, b);
                try
                {
                    var method = (MethodInfo)site.Module.ResolveMethod(token, [a], [b])!;
                    var owner = method.DeclaringType!;
                    Type[] types = owner.GetGenericArguments(), methods = method.GetGenericArguments();
                    if (owner.IsGenericType) owner.GetGenericTypeDefinition().MakeGenericType(types);
                    if (method.IsGenericMethod) method.GetGenericMethodDefinition().MakeGenericMethod(methods);
                    string name = (owner.IsGenericType ? owner.GetGenericTypeDefinition() : owner).FullName!;
                    var expected = local ? typeof(Sites).Assembly : typeof(Operations).Assembly;
                    if (method.Module.Assembly != expected) throw new InvalidDataException();
                    log.Write($" 1 {method.MetadataToken} {owner.MetadataToken} {name} {types.Length} {methods.Length}");
                    foreach (var t in types) Encode(log, t);
                    foreach (var t in methods) Encode(log, t);
                }
                catch (Exception e) when (e is ArgumentException or TypeLoadException or System.Security.VerificationException)
                {
                    log.Write(" 0");
                }
                log.WriteLine();
            }
        }
        Console.WriteLine($"runtime={Environment.Version} remote={typeof(Operations).Assembly.FullName}");
    }
}
