using System;
using System.Reflection;
using System.Collections.Generic;
using System.Runtime.CompilerServices;
using System.Threading;
using System.Threading.Tasks;
using System.Runtime.InteropServices;

public interface IDefault
{
    Point Identity(Point value) => value;
}

public struct Point : IDefault
{
    public int X;
    public Point(int x) => X = x;
    public Point Plus(in Point other) => new(X + other.X);
}

[StructLayout(LayoutKind.Explicit)]
public struct Pair
{
    [FieldOffset(0)] public Point Left;
    [FieldOffset(4)] public Point Right;
}

public static class Samples
{
    public static ref Point First(ref Pair pair) => ref pair.Left;
    public static Point Copy(Pair pair, out Point right)
    {
        ref Point first = ref First(ref pair);
        right = pair.Right;
        return first;
    }

    public static double Number(long x, float y, double z)
    {
        long a = x + 1;
        float b = y + a;
        double c = z + b;
        return c;
    }

    public static ulong Unsigned(ulong x) => x;
    public static float Single(float x) => x;
    public static Exception Widen(System.Runtime.AmbiguousImplementationException x)
    {
        System.Runtime.AmbiguousImplementationException local = x;
        return local;
    }

    public static Exception Wrapped(System.Runtime.CompilerServices.RuntimeWrappedException x) => x;
    public static InvalidOperationException Disposed(ObjectDisposedException x) => x;
    public static SystemException Missing(MissingMethodException x) => x;

    public static nint NativeValues(nint signed, nuint unsigned)
    {
        nint a = signed;
        nuint b = unsigned;
        return a + (nint)b;
    }
    public static nuint UnsignedNative(nuint x) => x;
}

public static class ExtendedSlots
{
    public static System.Text.StringBuilder BuilderField;
    public static System.Text.Rune RuneField;
    public static ArraySegment<int> SegmentField;
    public static FieldInfo FieldInfoField;
    public static byte[] ByteField;
    public static System.Text.StringBuilder Builder(System.Text.StringBuilder value) => value;
    public static System.Text.Rune Rune(ref System.Text.Rune value) => value;
    public static ArraySegment<int> Segment(ArraySegment<int> value) => value;
    public static ReadOnlySpan<byte> Bytes(byte[] input, Span<byte> span) => span;
    public static Type SegmentType() => typeof(ArraySegment<int>);
    public static Type TupleType() => typeof((int, int, int, int, int, int, int, int));
    public static Type ActionType() => typeof(Action<string, object>);
    public static Type FuncType() => typeof(Func<int, int>);
    public static void NarrowLocals(int x)
    {
        bool flag = x < 0;
        short signed = (short)x;
        ushort unsigned = (ushort)x;
        uint word = (uint)x;
        GC.KeepAlive(flag); GC.KeepAlive(signed); GC.KeepAlive(unsigned); GC.KeepAlive(word);
    }
    public static void NarrowEscape(short x, ushort y, bool flag) { }
    public static void Locals()
    {
        System.Text.StringBuilder builder = null;
        System.Text.Rune rune = default;
        ArraySegment<int> segment = default;
        ValueTuple empty = default;
        (int, int) pair = default;
        (int, int, int, int, int, int, int, int) octet = default;
        FieldInfo field = null;
        FieldInfo[] fields = null;
        AppDomain domain = null;
        AppDomainSetup setup = null;
        Index index = default;
        Range range = default;
        byte[] bytes = null;
        Span<byte> span = bytes;
        ReadOnlySpan<byte> read = span;
        ReadOnlySpan<char> chars = default;
        Action<string, object> callback = null;
        Func<int, int> map = null;
        GC.KeepAlive(builder); GC.KeepAlive(rune); GC.KeepAlive(segment);
        GC.KeepAlive(empty); GC.KeepAlive(pair); GC.KeepAlive(octet);
        GC.KeepAlive(field); GC.KeepAlive(fields); GC.KeepAlive(domain); GC.KeepAlive(setup);
        GC.KeepAlive(index); GC.KeepAlive(range); GC.KeepAlive(read.Length + chars.Length);
        GC.KeepAlive(callback); GC.KeepAlive(map);
    }

    public static void WrongTuple() { (int, long) v = default; GC.KeepAlive(v); }
    public static void WrongSegment() { ArraySegment<uint> v = default; GC.KeepAlive(v); }
    public static void WrongDelegate() { Func<bool, int> v = null; GC.KeepAlive(v); }
    public static void WrongSpan() { Span<sbyte> v = default; GC.KeepAlive(v.Length); }
    public static void Escape(FieldInfo info) { }
}

public static class BufferSlots
{
    public static int? NullableField;
    public static Memory<int> MemoryField;
    public static ReadOnlyMemory<int> ReadOnlyField;
    public static object[] ObjectField;
    public static string[] StringField;
    public static char[] CharField;
    public static ReadOnlySpan<char> Chars(char[] values, Span<char> span) => span;
    public static ref char Address(ref char first) => ref first;
    public static object[] Objects(object[] values) => values;
    public static string[] Strings(string[] values) => values;
    public static ReadOnlyMemory<int> Buffer(Memory<int> source) => source;
    public static int? Nullable(int? maybe) => maybe;
    public static bool Positive(int value) => value > 0;
    public static int Read(int? value) => value.GetValueOrDefault();
    public static Type NullableType() => typeof(int?);
    public static Type ReadOnlyType() => typeof(ReadOnlyMemory<int>);
    public static Type MemoryType() => typeof(Memory<int>);
    public static Type WriteCharsType() => typeof(Span<char>);
    public static Type ReadCharsType() => typeof(ReadOnlySpan<char>);
    public static void Locals()
    {
        object[] objects = null;
        string[] strings = null;
        char[] chars = null;
        Span<char> writable = chars;
        ReadOnlySpan<char> read = writable;
        int? maybe = default;
        Memory<int> memory = default;
        ReadOnlyMemory<int> view = memory;
        GC.KeepAlive(objects); GC.KeepAlive(strings); GC.KeepAlive(read.Length);
        GC.KeepAlive(maybe); GC.KeepAlive(view);
    }
    public static void Events()
    {
        Exception[] errors = null;
        System.Collections.ObjectModel.ReadOnlyCollection<Exception> list = null;
        System.Runtime.ExceptionServices.ExceptionDispatchInfo dispatch = null;
        System.Runtime.ExceptionServices.FirstChanceExceptionEventArgs first = null;
        UnhandledExceptionEventArgs last = null;
        IAsyncResult result = null;
        GC.KeepAlive(errors); GC.KeepAlive(list); GC.KeepAlive(dispatch);
        GC.KeepAlive(first); GC.KeepAlive(last); GC.KeepAlive(result);
    }
    public static void Numbers()
    {
        (nint, nint) signed = default;
        (nuint, nuint) unsigned = default;
        Int128 wide = default;
        UInt128 positive = default;
        Half half = default;
        GC.KeepAlive(signed); GC.KeepAlive(unsigned); GC.KeepAlive(wide);
        GC.KeepAlive(positive); GC.KeepAlive(half);
    }
    public static void Handlers()
    {
        System.Runtime.CompilerServices.DefaultInterpolatedStringHandler a = default;
        System.Text.StringBuilder.AppendInterpolatedStringHandler b = default;
        a.AppendLiteral("a"); b.AppendLiteral("b");
    }
    public static void Scopes()
    {
        State state = default;
        State[] states = null;
        Assembly assembly = null;
        System.Runtime.Loader.AssemblyLoadContext context = null;
        var scope = default(System.Runtime.Loader.AssemblyLoadContext.ContextualReflectionScope);
        System.Dynamic.CallInfo info = null;
        System.Linq.Expressions.Expression expression = null;
        System.Dynamic.DynamicMetaObject meta = null;
        IFormatProvider provider = null;
        StringSplitOptions split = default;
        System.Globalization.CompareOptions compare = default;
        EventArgs args = null;
        EventHandler handler = null;
        var enumerator = Delegate.EnumerateInvocationList<Delegate>(null);
        GC.KeepAlive(state); GC.KeepAlive(states); GC.KeepAlive(assembly);
        GC.KeepAlive(context); GC.KeepAlive(scope); GC.KeepAlive(info);
        GC.KeepAlive(expression); GC.KeepAlive(meta); GC.KeepAlive(provider);
        GC.KeepAlive(split); GC.KeepAlive(compare); GC.KeepAlive(args);
        GC.KeepAlive(handler); GC.KeepAlive(enumerator.MoveNext());
    }
    public static void WrongBuffer(Memory<uint> buffer) { }
    public static void WrongView(ReadOnlyMemory<long> buffer) { }
    public static void WrongArray(object[][] buffer) { }
    public static void WrongChar(Span<ushort> buffer) { }
    public static void UnsignedNullable(uint? input) { }
    public static void NarrowNullable(short? signed, ushort? unsignedValue) { }
    public static void ByteNullable(sbyte? signed, byte? unsignedValue) { }
    public static char? CharNullable(char? input) => input;
    public static void WrongNullable(nuint? input) { }
    public static void InvalidPair() { (nint, nuint) pair = default; GC.KeepAlive(pair); }
}

public static class ProjectionSlots
{
    public static StringComparer ComparerField;
    public static Memory<char> MemoryField;
    public static ReadOnlyMemory<char> ViewField;
    public static AssemblyLoadEventHandler AssemblyLoaded;
    public static ResolveEventHandler Resolve;
    public static UnhandledExceptionEventHandler Unhandled;
    public static void Loaded(object source, AssemblyLoadEventArgs args) { }
    public static Assembly Resolution(object source, ResolveEventArgs args) => null;
    public static void Fault(object source, UnhandledExceptionEventArgs args) { }
    public static void Unloading(System.Runtime.Loader.AssemblyLoadContext context) { }
    public static (int, int) Pair(int x) => (x, -x);
    public static (int, int, int, int, int, int, int, int) Octet(int x) => (x, 1, 2, 3, 4, 5, 6, 7);
    public static void WrongPair((int, int) value) { }
    public static (int, long) WrongReturn(int x) => (x, x);
    public static void WrongCollection(System.Collections.IEnumerator state) { }
    public static void WrongDelegateArgument(Assembly assembly) { }
    public static void WrongDelegateByRef(ref Assembly assembly) { }
    public static ResolveEventArgs WrongDelegateResult() => null;
    public static void Metadata()
    {
        System.Collections.IDictionary data = null;
        MethodBase method = null;
        MethodInfo info = null;
        System.Threading.CancellationToken cancel = default;
        GC.KeepAlive(data); GC.KeepAlive(method); GC.KeepAlive(info); GC.KeepAlive(cancel);
    }
    public static StringComparer Identity(StringComparer value) => value;
    public static ReadOnlyMemory<char> View(Memory<char> value) => value;
    public static void Collections()
    {
        long[] longs = null;
        Array matrix = null;
        System.Collections.IEnumerator state = null;
        System.Collections.ObjectModel.ReadOnlyCollection<int> values = null;
        System.Runtime.CompilerServices.ITuple tuple = null;
        GC.KeepAlive(longs); GC.KeepAlive(matrix); GC.KeepAlive(state);
        GC.KeepAlive(values); GC.KeepAlive(tuple);
    }
    public static void Characters()
    {
        CharEnumerator chars = null;
        System.Text.StringRuneEnumerator first = default;
        System.Text.SpanRuneEnumerator second = default;
        System.Text.SpanLineEnumerator lines = default;
        MemoryExtensions.TryWriteInterpolatedStringHandler writer = default;
        Memory<char> memory = default;
        ReadOnlyMemory<char> view = memory;
        GC.KeepAlive(chars); GC.KeepAlive(first.MoveNext()); GC.KeepAlive(second.MoveNext());
        GC.KeepAlive(lines.MoveNext()); writer.AppendLiteral("value"); GC.KeepAlive(view);
    }
    public static unsafe void Stack(int count)
    {
        int* data = stackalloc int[count];
        data[0] = 0;
    }
    public static void BadArray() { ulong[] values = null; GC.KeepAlive(values); }
    public static void BadCollection()
    {
        System.Collections.ObjectModel.ReadOnlyCollection<uint> values = null;
        GC.KeepAlive(values);
    }
    public static void BadMemory() { ReadOnlyMemory<ushort> value = default; GC.KeepAlive(value); }
    public static unsafe void BadPointer(int count)
    {
        byte* data = stackalloc byte[count];
        data[0] = 0;
    }
}

public class FormatDynamic : System.Dynamic.DynamicObject { }
public sealed class FormatDerived : FormatDynamic { }
public static class FormatSlots
{
    public static System.Text.CompositeFormat Field;
    public static ReadOnlySpan<string> Strings(ReadOnlySpan<string> items) => items;
    public static ReadOnlySpan<object> Objects(ReadOnlySpan<object> items) => items;
    public static System.Text.CompositeFormat Format(System.Text.CompositeFormat item) => item;
    public static void ExceptionRaised(object sender, System.Runtime.ExceptionServices.FirstChanceExceptionEventArgs args) { }
    public static void Slots()
    {
        Type type = null;
        System.Text.CompositeFormat format = null;
        System.Globalization.CultureInfo culture = null;
        Range[] ranges = null;
        Span<Range> output = ranges;
        ReadOnlySpan<string> strings = default;
        ReadOnlySpan<object> objects = default;
        MemoryExtensions.SpanSplitEnumerator<char> iterator = default;
        GC.KeepAlive(type); GC.KeepAlive(format); GC.KeepAlive(culture);
        GC.KeepAlive(output.Length); GC.KeepAlive(strings.Length);
        GC.KeepAlive(objects.Length); GC.KeepAlive(iterator.MoveNext());
    }
    public static void DynamicSlots()
    {
        System.Dynamic.DynamicObject parent = null;
        FormatDynamic child = null;
        FormatDerived derived = null;
        GC.KeepAlive(parent); GC.KeepAlive(child); GC.KeepAlive(derived);
    }
    public static void BadSplit()
    {
        MemoryExtensions.SpanSplitEnumerator<byte> iterator = default;
        GC.KeepAlive(iterator.MoveNext());
    }
    public static void BadSpan(Span<string> writable) { }
    public static void BadElement(ReadOnlySpan<Type> types) { }
    public static void LocalType(Type type) { }
    public static void BadType(ref Type type) { }
    public static void BadTypeInfo(System.Reflection.TypeInfo type) { }
    public static void BadCulture(System.Globalization.CultureInfo info) { }
}

public abstract class MetaBase : System.Dynamic.DynamicMetaObjectBinder { }

public static class RuntimeSlots
{
    public static System.Dynamic.DynamicMetaObject Hidden;
    public static FormattableString Format(FormattableString value) => value;
    public static System.Dynamic.DynamicMetaObject Bind(System.Dynamic.DynamicMetaObject first,
        System.Dynamic.DynamicMetaObject[] others) => first;
    public static void Handle(System.ComponentModel.HandledEventArgs args) { }
#pragma warning disable SYSLIB0050
    public static void BadInterface(System.Runtime.Serialization.IFormatterConverter converter) { }
    public static void Save(System.Runtime.Serialization.SerializationInfo info,
        System.Runtime.Serialization.StreamingContext context,
        System.Runtime.Serialization.FormatterConverter converter) { }
    public static void Slots()
    {
        System.Text.NormalizationForm form = default;
        System.Text.StringBuilder.ChunkEnumerator chunks = default;
        System.Globalization.CompareInfo comparison = null;
        FormattableString format = null;
        System.Runtime.Serialization.SerializationInfo info = null;
        System.Runtime.Serialization.StreamingContext context = default;
        System.Runtime.Serialization.FormatterConverter converter = null;
        System.ComponentModel.HandledEventArgs args = null;
        System.Reflection.Assembly[] assemblies = null;
        System.Runtime.Loader.AssemblyLoadContext[] loaders = null;
        System.Collections.Generic.IEnumerable<Assembly> allAssemblies = null;
        System.Collections.Generic.IEnumerable<System.Runtime.Loader.AssemblyLoadContext> allLoaders = null;
        ArraySegment<int>.Enumerator items = default;
        ArgIterator iterator = default;
        RuntimeArgumentHandle handle = default;
        GC.KeepAlive(items); GC.KeepAlive(iterator.GetRemainingCount()); _ = handle;
        GC.KeepAlive(form); GC.KeepAlive(chunks); GC.KeepAlive(comparison); GC.KeepAlive(format);
        GC.KeepAlive(info); GC.KeepAlive(context); GC.KeepAlive(converter); GC.KeepAlive(args);
        GC.KeepAlive(assemblies); GC.KeepAlive(loaders); GC.KeepAlive(allAssemblies); GC.KeepAlive(allLoaders);
    }
#pragma warning restore SYSLIB0050
    public static void BadItems()
    {
        System.Collections.Generic.IEnumerable<ResolveEventArgs> events = null;
        GC.KeepAlive(events);
    }
    public static void BadArray(Assembly[] items) { }
    public static void BadDynamic(Microsoft.CSharp.RuntimeBinder.CSharpArgumentInfo[] items) { }
    public static void BadChunks(System.Text.StringBuilder.ChunkEnumerator items) { }
    public static void BadComparison(System.Globalization.CompareInfo info) { }
    public static void BadForm(System.Text.NormalizationForm form) { }
    public static System.ComponentModel.HandledEventArgs BadReturn() => null;
}

public sealed class LoaderChild : System.Runtime.Loader.AssemblyLoadContext { }
public class VariableSlots
{
    public static int Read(__arglist) => 0;
    public static int ReadFixed(int seed, __arglist) => seed;
    public static int Empty(int seed, __arglist) => seed;
    public static int All(int x) => Read(__arglist(x, 3)) + ReadFixed(x, __arglist(x)) + Empty(x, __arglist());
    public static int BadOptional(int x) => Read(__arglist(true, x));
    public static int BadParameter(uint x, __arglist) => 1;
    public static bool BadResult(int x, __arglist) => false;
    public int BadInstance(int x, __arglist) => x;
    public static System.Runtime.CompilerServices.StrongBox<int> Accept(System.Runtime.CompilerServices.StrongBox<int> box) => box;
    public static System.Runtime.CompilerServices.IStrongBox AcceptInterface(System.Runtime.CompilerServices.IStrongBox box) => box;
    public static void BadBox(System.Runtime.CompilerServices.StrongBox<uint> box) { }
    public static System.Runtime.CompilerServices.StrongBox<int> Field;
    public static void Slots()
    {
        System.Runtime.CompilerServices.IStrongBox box = null;
        System.Runtime.CompilerServices.StrongBox<int> strong = null;
        Span<int>.Enumerator span = default;
        ReadOnlySpan<int>.Enumerator readOnly = default;
        System.Buffers.MemoryHandle memory = default;
        System.Runtime.InteropServices.GCHandle gc = default;
        System.Buffers.SearchValues<char> chars = null;
        System.Buffers.SearchValues<string> strings = null;
        bool[] flags = null;
        System.Collections.Generic.IList<bool> bits = null;
        GC.KeepAlive(box); GC.KeepAlive(strong); GC.KeepAlive(span.MoveNext());
        GC.KeepAlive(readOnly.MoveNext()); GC.KeepAlive(memory); GC.KeepAlive(gc);
        GC.KeepAlive(chars); GC.KeepAlive(strings); GC.KeepAlive(flags); GC.KeepAlive(bits);
    }
    public static void BadSearch()
    {
        System.Buffers.SearchValues<byte> search = null;
        GC.KeepAlive(search);
    }
}

public sealed class SlotsManager : System.Buffers.MemoryManager<int>
{
    public override Span<int> GetSpan() => default;
    public override System.Buffers.MemoryHandle Pin(int index) => default;
    public override void Unpin() { }
    protected override void Dispose(bool disposing) { }
    public void BadDispose(ref bool disposing) { }
}

public abstract class SlotsComparer : StringComparer { }
public abstract class SlotsFormattable : FormattableString { }
public sealed class SlotsCustom : ICustomFormatter
{
    public string Format(string format, object value, IFormatProvider provider) => format;
}

public sealed class SlotsSiteBinder : System.Runtime.CompilerServices.CallSiteBinder
{
    public override System.Linq.Expressions.Expression Bind(object[] args,
        System.Collections.ObjectModel.ReadOnlyCollection<System.Linq.Expressions.ParameterExpression> parameters,
        System.Linq.Expressions.LabelTarget returnLabel) => null;
}

public static class FrameworkSlots
{
    public static IObserver<int> Observer;
    public static System.Runtime.CompilerServices.CallSite<Func<System.Runtime.CompilerServices.CallSite, object, int>> Site;
    public static decimal BadDecimal;
    public static decimal Copy(decimal x) => x;
    public static IDisposable Subscribe(IObservable<int> source, IObserver<int> sink) => source.Subscribe(sink);
    public static Assembly Resolve(System.Runtime.Loader.AssemblyLoadContext loader, AssemblyName name) => null;
    public static nint ResolveNative(Assembly assembly, string library) => 0;
#pragma warning disable SYSLIB0050 // Test only the metadata signature of this legacy event.
    public static void Failure(object sender, System.Runtime.Serialization.SafeSerializationEventArgs args) { }
#pragma warning restore SYSLIB0050
    public static void Slots()
    {
        SlotsManager manager = null;
        System.Buffers.MemoryManager<int> baseManager = manager;
        System.Buffers.IMemoryOwner<int> owner = baseManager;
        System.Buffers.IPinnable pinnable = baseManager;
        TimeSpan time = default;
        bool? maybe = null;
        decimal value = default;
        System.Runtime.CompilerServices.CallSite<Func<System.Runtime.CompilerServices.CallSite, object, int>> site = null;
        Func<System.Runtime.CompilerServices.CallSite, object, int> target = null;
        System.Configuration.Assemblies.AssemblyHashAlgorithm hash = default;
        Microsoft.CSharp.RuntimeBinder.CSharpBinderFlags binder = default;
        GC.KeepAlive(owner); GC.KeepAlive(pinnable); GC.KeepAlive(time);
        GC.KeepAlive(maybe); GC.KeepAlive(value); GC.KeepAlive(site); GC.KeepAlive(target);
        GC.KeepAlive(hash); GC.KeepAlive(binder);
    }
    public static System.Linq.Expressions.Expression BadBind(object[] args,
        System.Collections.ObjectModel.ReadOnlyCollection<System.Linq.Expressions.ParameterExpression> parameters,
        System.Linq.Expressions.LabelTarget returnLabel) => null;
    public static void BadOptions(StringSplitOptions options) { }
    public static void BadProvider(IFormatProvider provider) { }
    public static void BadManager(System.Buffers.MemoryManager<int> manager) { }
    public static void BadObserver(IObserver<uint> observer) { }
    public static bool? BooleanNullable(bool? input) => input;
    public static Guid? BadGuid() => null;
    public static TimeSpan BadTime;
}

public sealed class SlotConstant : System.Runtime.CompilerServices.CustomConstantAttribute
{
    public override object Value => 0;
}

public sealed class TaskSlots
{
    public static bool BadBooleanField;
    public static Task<int> BadTaskField;
    public static CancellationTokenSource BadSourceField;
    public static Uri BadUriField;
    public static bool Flag(bool x, int value, bool y) => x && value != 0 || y;
    public int Instance(bool value) => value ? 1 : 2;
    public static Uri UriValue(Uri value) => value;
    public static TimeSpan Time(TimeSpan value) => value;
    public static CancellationTokenSource Source(CancellationTokenSource value) => value;
    public static ICollection<string> Names(IList<string> names) => names;

    public static void Tasks()
    {
        Task task = null;
        Task<int> first = null;
        Task<Task<int>> nested = null;
        TaskAwaiter a = default;
        TaskAwaiter<int> b = default;
        TaskAwaiter<Task<int>> c = default;
        ValueTask<int> value = default;
        ValueTaskAwaiter<int> d = default;
        TaskStatus status = default;
        Task<int>[] tasks = null;
        Task<int[]> all = null;
        TaskAwaiter<int[]> results = default;
        GC.KeepAlive(tasks); GC.KeepAlive(all); GC.KeepAlive(results);
        GC.KeepAlive(task); GC.KeepAlive(first); GC.KeepAlive(nested);
        GC.KeepAlive(a); GC.KeepAlive(b); GC.KeepAlive(c);
        GC.KeepAlive(value); GC.KeepAlive(d); GC.KeepAlive(status);
    }

    public static void Objects()
    {
        List<int> list = null;
        List<int>.Enumerator iterator = default;
        IList<string> names = null;
        ICollection<string> collection = names;
        Version version = null;
        OperatingSystem system = null;
        Uri uri = null;
        CancellationTokenSource source = null;
        CustomConstantAttribute custom = null;
        DateTimeConstantAttribute date = null;
        System.Linq.Expressions.Expression<Func<int, int>> unary = null;
        System.Linq.Expressions.Expression<Func<int, int, int>> binary = null;
        System.Collections.ObjectModel.ReadOnlyCollection<System.Linq.Expressions.ParameterExpression> parameters = null;
        GC.KeepAlive(list); GC.KeepAlive(iterator); GC.KeepAlive(collection);
        GC.KeepAlive(version); GC.KeepAlive(system); GC.KeepAlive(uri); GC.KeepAlive(source);
        GC.KeepAlive(custom); GC.KeepAlive(date); GC.KeepAlive(unary); GC.KeepAlive(binary); GC.KeepAlive(parameters);
    }

    public static Task<uint> BadResult() => null;
    public static void BadTask(ref Task value) { }
    public static void BadRef(ref bool value) { }
    public void BadInstanceRef(ref bool value) { }
    public static ref bool BadRefResult(ref bool value) => ref value;
    public static void BadLocalUnsigned() { Task<uint> a = null; GC.KeepAlive(a); }
    public static void BadLocalDepth() { Task<Task<Task<int>>> a = null; GC.KeepAlive(a); }
    public static void BadLocalArray() { TaskAwaiter<uint[]> a = default; GC.KeepAlive(a); }
    public static void BadLocalTaskArray() { Task<uint>[] a = null; GC.KeepAlive(a); }
    public static void BadLocalValue() { ValueTask<Task<int>> a = default; GC.KeepAlive(a); }
    public static void BadLocalEnumerator() { List<uint>.Enumerator a = default; GC.KeepAlive(a); }
    public static void BadLocalNames() { ICollection<object> a = null; GC.KeepAlive(a); }
    public static void BadLocalLambda() { System.Linq.Expressions.Expression<Func<int, uint>> a = null; GC.KeepAlive(a); }
}

public static class LiteralReflectionSlots
{
    public static System.Reflection.FieldInfo BadField;
    public static CompilerFeatureRequiredAttribute BadAttribute;
    public static System.Reflection.FieldInfo BadResult() => null;
    public static void BadInput(CompilerFeatureRequiredAttribute attribute) { }

    public static void Handles()
    {
        Type owner = typeof(CompilerFeatureRequiredAttribute);
        System.Reflection.FieldInfo field = owner.GetField("RefStructs");
        System.Reflection.FieldAttributes flags = field.Attributes;
        CompilerFeatureRequiredAttribute feature = new((string)field.GetValue(null));
        GC.KeepAlive(owner); GC.KeepAlive(field); GC.KeepAlive(flags); GC.KeepAlive(feature);
    }
}

public static class Framework21Slots
{
    public static Task Echo(Task input) => input;
    public static Guid Identifier(Guid value) => value;
    public static DateOnly Date(DateOnly date) => date;
    public static TimeOnly Time(TimeOnly time) => time;
    public static System.Text.Encoding Codec(System.Text.Encoding codec) => codec;
    public static Memory<byte> Memory(Memory<byte> value) => value;
    public static ReadOnlyMemory<byte> View(ReadOnlyMemory<byte> value) => value;
    public static ArraySegment<byte> Segment(ArraySegment<byte> value) => value;
    public static void Tasks()
    {
        TaskCompletionSource source = null;
        Task<Task> result = null;
        TaskAwaiter<Task> wait = default;
        Task[] array = null;
        ReadOnlySpan<Task> span = array;
        InlineArray3<Task> buffer = default;
        AsyncTaskMethodBuilder builder = default;
        GC.KeepAlive(source); GC.KeepAlive(result); GC.KeepAlive(wait); GC.KeepAlive(array);
        GC.KeepAlive(span.Length); GC.KeepAlive(buffer); GC.KeepAlive(builder);
    }
    public static void Values()
    {
        System.Linq.IOrderedEnumerable<int> ordered = null;
        System.Net.IPAddress address = null;
        System.Net.Sockets.AddressFamily family = default;
        System.Text.UnicodeEncoding unicode = null;
        System.Text.UTF8Encoding utf8 = null;
        System.Text.ASCIIEncoding ascii = null;
        (sbyte, sbyte) small = default;
        (ulong, ulong) wide = default;
        (double, double) pair = default;
        GC.KeepAlive(ordered); GC.KeepAlive(address); GC.KeepAlive(family);
        GC.KeepAlive(unicode); GC.KeepAlive(utf8); GC.KeepAlive(ascii);
        GC.KeepAlive(small); GC.KeepAlive(wide); GC.KeepAlive(pair);
    }
    public static void BadPair() { (short, ushort) value = default; GC.KeepAlive(value); }
    public static void BadOrder() { System.Linq.IOrderedEnumerable<uint> value = null; GC.KeepAlive(value); }
    public static void BadTask() { Task<Task<uint>> value = null; GC.KeepAlive(value); }
    public static void BadSegment() { ArraySegment<sbyte> value = default; GC.KeepAlive(value); }
}

public static class ByteSlots
{
    public static sbyte BadSignedField;
    public static byte BadUnsignedField;
    public static void BadSignedArgument(sbyte item) { }
    public static void BadUnsignedArgument(byte item) { }
    public static int Narrow(int input)
    {
        sbyte signed = unchecked((sbyte)input);
        byte unsigned = unchecked((byte)input);
        return signed * 256 + unsigned;
    }
}

public static class AsyncSlots
{
    public static TaskCompletionSource<int> BadSourceField;
    public static AsyncTaskMethodBuilder<int> BadBuilderField;
    public static ConfiguredTaskAwaitable<int> BadConfiguredField;
    public static Task<int> Echo(Task<int> task) => task;
    public static Type WhenAllType() => typeof(TaskAwaiter<int[]>);
    public static Type WhenAnyType() => typeof(TaskAwaiter<Task<int>>);

    public static void Handles()
    {
        TaskCompletionSource<int> source = new();
        AsyncTaskMethodBuilder<int> builder = AsyncTaskMethodBuilder<int>.Create();
        ConfiguredTaskAwaitable<int> configured = source.Task.ConfigureAwait(false);
        ConfiguredTaskAwaitable<int>.ConfiguredTaskAwaiter awaiter = configured.GetAwaiter();
        GC.KeepAlive(source); GC.KeepAlive(builder); GC.KeepAlive(configured); GC.KeepAlive(awaiter);
    }
    public static void Framework()
    {
        UriBuilder builder = null;
        UriComponents parts = default;
        UriHostNameType host = default;
        UriFormat format = default;
        System.Runtime.InteropServices.OSPlatform platform = default;
        GC.KeepAlive(builder); GC.KeepAlive(parts); GC.KeepAlive(host);
        GC.KeepAlive(format); GC.KeepAlive(platform);
        GC.KeepAlive(typeof(long)); GC.KeepAlive(typeof(ulong));
    }
    public static TaskCompletionSource<int> BadResult() => null;
    public static void BadSource(TaskCompletionSource<int> source) { }
    public static void BadBuilder(AsyncTaskMethodBuilder<int> builder) { }
    public static void BadConfigured(ConfiguredTaskAwaitable<int> configured) { }
    public static void BadAwaiter(ConfiguredTaskAwaitable<int>.ConfiguredTaskAwaiter awaiter) { }
    public static void BadLocalSource() { TaskCompletionSource<uint> item = null; GC.KeepAlive(item); }
    public static void BadLocalBuilder() { AsyncTaskMethodBuilder<uint> item = default; GC.KeepAlive(item); }
    public static void BadLocalConfigured() { ConfiguredTaskAwaitable<uint> item = default; GC.KeepAlive(item); }
    public static void BadLocalAwaiter()
    {
        ConfiguredTaskAwaitable<uint>.ConfiguredTaskAwaiter item = default;
        GC.KeepAlive(item);
    }
}

public sealed class SlotsTrace : System.Diagnostics.TraceListener
{
    public override void Write(string text) { }
    public override void WriteLine(string text) { }
}

public class OpenTrace : System.Diagnostics.TraceListener
{
    public override void Write(string text) { }
    public override void WriteLine(string text) { }
}

public sealed class IndirectTrace : OpenTrace { }

public static class ListenerSlots
{
    public static System.Diagnostics.TraceListenerCollection BadCollection;
    public static DateTime BadTime;
    public static int Resume(Task<int> input) => input.Result;
    public static DateTime Time(DateTime input) => input;
    public static void Trace()
    {
        SlotsTrace listener = null;
        System.Diagnostics.TraceListenerCollection listeners = null;
        GC.KeepAlive(listener); GC.KeepAlive(listeners);
    }
    public static void Expressions()
    {
        System.Collections.ObjectModel.ReadOnlyCollection<System.Linq.Expressions.Expression> view = null;
        System.Linq.Expressions.Expression[] items = null;
        System.Linq.Expressions.BlockExpression block = null;
        System.Linq.Expressions.RuntimeVariablesExpression variables = null;
        System.Linq.Expressions.LabelExpression label = null;
        System.Linq.Expressions.LoopExpression loop = null;
        System.Linq.Expressions.InvocationExpression call = null;
        GC.KeepAlive(view); GC.KeepAlive(items); GC.KeepAlive(block); GC.KeepAlive(variables);
        GC.KeepAlive(label); GC.KeepAlive(loop); GC.KeepAlive(call);
    }
    public static void Values()
    {
        DateTime date = default;
        DateTimeKind kind = default;
        DayOfWeek day = default;
        TaskContinuationOptions options = default;
        Func<Task<int>, int> callback = new Func<Task<int>, int>(Resume);
        GC.KeepAlive(date); GC.KeepAlive(kind); GC.KeepAlive(day); GC.KeepAlive(options);
        GC.KeepAlive(callback);
    }
    public static void Buffers()
    {
        IEnumerable<int> items = null;
        ReadOnlySpan<Task<int>> tasks = default;
        GC.KeepAlive(items); GC.KeepAlive(tasks.Length);
    }
    public static void Inline()
    {
        System.Runtime.CompilerServices.InlineArray3<Task<int>> items = default;
        GC.KeepAlive(items);
    }
    public static void BadLocalInline()
    {
        System.Runtime.CompilerServices.InlineArray3<Task<uint>> items = default;
        GC.KeepAlive(items);
    }
    public static void BadLocalSpan()
    {
        ReadOnlySpan<Task<uint>> items = default;
        GC.KeepAlive(items.Length);
    }
    public static void BadListener(System.Diagnostics.TraceListenerCollection listeners) { }
    public static void BadTask(Task<int[]> array) { }
    public static void BadUnsigned(Task<uint> array) { }
    public static void BadNested(Task<Task<int>> array) { }
    public static void BadLocal() { Func<Task<uint>, int> callback = null; GC.KeepAlive(callback); }
}

public static class NativeLimits
{
    public static nint Signed;
    public static nuint Unsigned;
    public static nint[] Array(nint[] x) => x;
    public static ref nuint Address(ref nuint x) => ref x;
    public static unsafe int* Pointer(int* x) => x;
}

public static class LocalReferences
{
    public static ThreadStaticAttribute AttributeField;
    public static Tuple<int> TupleField;
    public static Tuple<int> TupleEscape(Tuple<int> value) => value;
    public static ThreadStaticAttribute AttributeEscape(ThreadStaticAttribute value) => value;
    public static void Locals()
    {
        ThreadStaticAttribute first = new();
        ContextStaticAttribute other = new();
        Tuple<int> one = new(1);
        Tuple<int, int, int, int, int, int, int> seven = new(1, 2, 3, 4, 5, 6, 7);
        Tuple<int, int, int, int, int, int, int, Tuple<int>> eight = new(1, 2, 3, 4, 5, 6, 7, new(8));
        GC.KeepAlive(first);
        GC.KeepAlive(other);
        GC.KeepAlive(one);
        GC.KeepAlive(seven);
        GC.KeepAlive(eight);
    }
    public static void Mixed()
    {
        Tuple<int, string> value = new(2, "mixed");
        GC.KeepAlive(value);
    }
    public static void TooMany()
    {
        Tuple<int, int, int, int, int, int, int,
            Tuple<int, int, int, int, int, int, int,
                Tuple<int, int, int, int, int, int, int, Tuple<int>>>> value = null;
        GC.KeepAlive(value);
    }
    public static void LongTuples()
    {
        Tuple<int, int, int, int, int, int, int, Tuple<int, int>> first = null;
        (int, int, int, int, int, int, int, int, int, int, int, int, int, int,
            int, int, int, int, int, int, int) last = default;
        GC.KeepAlive(first); GC.KeepAlive(last);
    }
    public static void MixedRest()
    {
        Tuple<int, int, int, int, int, int, int, Tuple<string>> value = new(1, 2, 3, 4, 5, 6, 7, new("8"));
        GC.KeepAlive(value);
    }
    public static void Slots(int x)
    {
        char c = (char)x;
        TypedReference address = __makeref(x);
        GC.KeepAlive(c);
        GC.KeepAlive(TypedReference.ToObject(address));
    }
    public static char CharEscape(char x) => x;
    public static object ReferenceEscape(TypedReference x) => TypedReference.ToObject(x);
}

public struct Open<T> { public T Item; public long Wide; }
public struct NumericFields
{
    public long Signed;
    public ulong Unsigned;
    public float Single;
    public double Double;
}
public struct NestedNumbers { public NumericFields Fields; }

public abstract class WideBase
{
    public readonly long Signed = 42;
    public ulong Hidden;
}

public sealed class WideObject : WideBase
{
    public float Single;
    public new double Hidden;
}

public sealed class OpenObject<T> { public double Wide; }

[StructLayout(LayoutKind.Sequential)]
public sealed class SequentialObject { public float Wide; }

[StructLayout(LayoutKind.Explicit)]
public sealed class ExplicitObject { [FieldOffset(0)] public long Wide; }
public enum State { Empty }

// Emit actual calli signatures without invoking pointers in the reference process.
public static unsafe class IndirectCalls
{
    public static delegate* managed<int, int> Stored;
    private static int Plus(int value) => value + 1;
    public static int Local(int value)
    {
        delegate* managed<int, int> handler = &Plus;
        return handler(value);
    }
    public static int Four(delegate* managed<int, int, int, int, int> f) => f(1, 2, 3, 4);
    public static void Empty(delegate* managed<void> f) => f();
    public static void Consume(delegate* managed<int, void> f) => f(5);
    public static long Wide(delegate* managed<long, long> f) => f(7);
    public static int Reference(delegate* managed<ref int, int> f, ref int x) => f(ref x);
    public static int Native(delegate* unmanaged[Cdecl]<int, int> f) => f(10);
}

public static class Unsupported
{
    public static long Wide;
    public static float Real;
    public static double Precise;
    public static void Rectangular(Point[,] x) { }
    public static void RealMatrix(double[,] x) { }
    public static void EnumMatrix(State[,] x) { }
    public static void WideArray(double[] x) { }
    public static void WideAddress(ref long x) { }
    public static void SingleAddress(ref float x) { }
    public static void Closed(Open<int> x) { }
    public static void Enumeration(State x) { }
}

public sealed class InstanceGeneric
{
    public T Echo<T>(T value) => value;
}

public static class StructArrays
{
    public static Point[] Stored;
    public static Point[] Copy(Point[] input, Pair[] other)
    {
        Point[] points = input;
        Pair[] pairs = other;
        GC.KeepAlive(pairs);
        return points;
    }
}

public static class Owner<T>
{
    public static T Identity(T input)
    {
        T local = input;
        return local;
    }

    public static U Select<U>(T first, U second)
    {
        T saved = first;
        U result = second;
        GC.KeepAlive(typeof(T));
        GC.KeepAlive(saved);
        return result;
    }

    public static T Forward<U>(T first, U second) => Owner<U>.Select<T>(second, first);
    public static T[] Items(T[] input) => input;
}

public static class Storage<A, B>
{
    public static A Left;
    public static B Right;

    static Storage()
    {
        A left = default;
        B right = default;
        Left = left;
        Right = right;
    }
}

public static class ArrayOwner<T> where T : class
{
    public static U Relay<U>(T first, U second) where U : class
    {
        T saved = first;
        U local = second;
        return ArrayOwner<U>.ReturnFirst(local, saved);
    }

    public static T ReturnFirst<U>(T first, U second) => first;
}

public static class ArrayMethods
{
    public static T Saved<T>(T item) where T : class
    {
        T local = item;
        return local;
    }

    public static string[] UnsupportedText(string[] values) => Saved(values);
    public static int[][] UnsupportedJagged(int[][] values) => Saved(values);
}

// Rotate forwards !1, !!0 to the owner and !!1, !0 to the method.
// Project forwards !!1, !0 once more to a non-generic method.
public static class Routes<A, B>
{
    public static A Rotate<X, Y>(A a, B b, X x, Y y) => Routes<B, X>.Project<Y, A>(b, x, y, a);

    public static Y Project<X, Y>(A a, B b, X x, Y y)
    {
        A first = a;
        Y last = y;
        return Routes<Y, A>.Take(last, first);
    }

    public static A Take(A first, B second) => first;
}

public static class RouteCases
{
    public static int Word(int x) => Routes<int, string>.Rotate<Point, WideObject>(x, "tag", new Point(x), null);
    public static int Text(int x) =>
        Routes<string, Point>.Rotate<WideObject, int>(x < 0 ? "east" : "sea", new Point(x), null, x).Length;
    public static int Record(int x) =>
        Routes<Point, int>.Rotate<string, WideObject>(new Point(x + 2), x, "tag", null).X;
    public static int Combined(int x) => Word(x) + Text(x) * 3 + Record(x) * 5;
    public static int Reversed(int x) => Record(x) * 7 + Text(x) * 11 - Word(x);
    public static int Arrays(int x)
    {
        int[] words = [x + 1];
        Point[] points = [new Point(x - 1)];
        int[] left = ArrayOwner<Point[]>.Relay(points, ArrayMethods.Saved(words));
        Point[] right = ArrayOwner<int[]>.Relay(words, ArrayMethods.Saved(points));
        return left[0] + right[0].X * 3;
    }
}

public static class GenericCases
{
    public static B Second<A, B>(A first, B second)
    {
        A saved = first;
        B result = second;
        GC.KeepAlive(saved);
        GC.KeepAlive(typeof(B));
        return result;
    }

    public static A Forward<A, B>(A first, B second) => Second(second, first);
    public static T Constrained<T>(T value) where T : struct => value;
    public static ref T Address<T>(ref T value) => ref value;

    public static bool Check()
    {
        Point point = new(11);
        Address(ref point).X = 12;
        Point[] points = [point];
        if (Owner<int>.Identity(7) != 7 || Owner<string>.Identity("text") != "text" ||
            Owner<int>.Select(3, "a") != "a" || Owner<string>.Forward("b", 4) != "b" ||
            Owner<Point>.Items(points) != StructArrays.Copy(points, [])) return false;
        return Second(1, 2) == 2 && Second("one", 2) == 2 && Second(1, "two") == "two" &&
               Forward(3, "four") == 3 && Constrained(5) == 5 &&
               new InstanceGeneric().Echo(6) == 6 && point.X == 12;
    }
}

public static class ArrayCases
{
    public static Delegate[] Field;
    public static Delegate[] Return() => Field;
    public static int Parameter(Delegate[] values) => values.Length;
    public static int Locals(Delegate value)
    {
        Delegate[] items = value.GetInvocationList();
        int[] numbers = [1, 2];
        return items.Length + numbers.Length;
    }
    public static int Concrete()
    {
        Action[] items = [];
        return items.Length;
    }
    public static int Multicast()
    {
        MulticastDelegate[] items = [];
        return items.Length;
    }
}

public static class Reference
{
    static string Slot(Type type)
    {
        if (type == typeof(void)) return "Void";
        if (type == typeof(int)) return "I32";
        if (type == typeof(long) || type == typeof(ulong)) return "I64";
        if (type == typeof(float)) return "F32";
        if (type == typeof(double)) return "F64";
        if (type == typeof(nint) || type == typeof(nuint)) return IntPtr.Size == 4 ? "I32" : "I64";
        if (typeof(Exception).IsAssignableFrom(type)) return type.Name;
        bool address = type.IsByRef;
        if (address) type = type.GetElementType();
        if (type != typeof(Point) && type != typeof(Pair)) throw new ArgumentException(type.Name);
        return (address ? "A" : "S") + type.MetadataToken;
    }

    public static void Main(string[] args)
    {
        if (args.Length == 1 && args[0] == "--routes")
        {
            foreach (int x in new[] { int.MinValue, -97, -1, 0, 1, 73, int.MaxValue })
                Console.WriteLine($"{x} {RouteCases.Word(x)} {RouteCases.Text(x)} {RouteCases.Record(x)} " +
                                  $"{RouteCases.Combined(x)} {RouteCases.Reversed(x)}");
            return;
        }
        if (!GenericCases.Check()) throw new InvalidOperationException("generic reference");
        const BindingFlags declared = BindingFlags.Public | BindingFlags.DeclaredOnly;
        var byref = typeof(bool).MakeByRefType();
        foreach (var (name, scope, result) in new[]
        {
            (nameof(TaskSlots.BadRef), BindingFlags.Static, typeof(void)),
            (nameof(TaskSlots.BadInstanceRef), BindingFlags.Instance, typeof(void)),
            (nameof(TaskSlots.BadRefResult), BindingFlags.Static, byref)
        })
        {
            var method = typeof(TaskSlots).GetMethod(name, declared | scope);
            if (method == null || method.ReturnType != result ||
                method.GetParameters() is not [{ ParameterType: var parameter }] || parameter != byref)
                throw new InvalidOperationException($"unexpected Boolean reference declaration {name}");
        }
        foreach (var (name, parameter) in new[]
        {
            (nameof(Unsupported.Rectangular), typeof(Point[,])),
            (nameof(Unsupported.RealMatrix), typeof(double[,])),
            (nameof(Unsupported.Enumeration), typeof(State)),
            (nameof(Unsupported.EnumMatrix), typeof(State[,]))
        })
        {
            var method = typeof(Unsupported).GetMethod(name, declared | BindingFlags.Static);
            if (method == null || method.ReturnType != typeof(void) ||
                method.GetParameters() is not [{ ParameterType: var actual }] || actual != parameter)
                throw new InvalidOperationException($"unexpected parameter declaration {name}");
        }
        const BindingFlags flags = BindingFlags.Public | BindingFlags.Instance |
                                   BindingFlags.Static | BindingFlags.DeclaredOnly;
        foreach (Type owner in new[] { typeof(IDefault), typeof(Point), typeof(Pair), typeof(Samples),
                                       typeof(WideBase), typeof(WideObject) })
        {
            foreach (FieldInfo field in owner.GetFields(flags))
                Console.WriteLine($"F {field.MetadataToken} {owner.MetadataToken} {Slot(field.FieldType)} " +
                                  $"{(field.IsInitOnly ? 1 : 0)}");
            foreach (MemberInfo member in owner.GetMembers(flags))
            {
                if (member is not MethodBase method) continue;
                Type result = method is MethodInfo info ? info.ReturnType : typeof(void);
                string row = $"M {method.MetadataToken} {owner.MetadataToken} " +
                             $"{(method.IsStatic ? 0 : 1)} {Slot(result)}";
                foreach (var parameter in method.GetParameters()) row += " " + Slot(parameter.ParameterType);
                row += " locals";
                foreach (var local in method.GetMethodBody().LocalVariables) row += " " + Slot(local.LocalType);
                Console.WriteLine(row);
            }
        }
    }
}
