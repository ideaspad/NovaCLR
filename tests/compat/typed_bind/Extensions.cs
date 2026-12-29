#define DEBUG
using System;
using System.Buffers;
using System.Buffers.Binary;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.Diagnostics;
using System.Diagnostics.Contracts;
using System.Globalization;
using System.Linq;
using System.Linq.Expressions;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Runtime.Loader;
using System.Runtime.Serialization;
using System.Text;
using System.Threading.Tasks;
using Microsoft.CSharp.RuntimeBinder;
using SiteAction = System.Func<System.Runtime.CompilerServices.CallSite, object, int>;

public sealed class Finalizable
{
    ~Finalizable() { }
}

public sealed class MessageForward : Exception
{
    public MessageForward(string message) : base(message) { }
    public MessageForward(string message, Exception inner) : base(message, inner) { }
}

public sealed class ParameterForward : ArgumentNullException
{
    public ParameterForward(string name) : base(name) { }
}

#pragma warning disable SYSLIB0051 // Exercise the framework's legacy protected constructor signature.
public class SerializationForward : Exception
{
    public SerializationForward(SerializationInfo info, StreamingContext context) : base(info, context) { }
}

public sealed class SecondSerializationForward : SerializationForward
{
    public SecondSerializationForward(SerializationInfo info, StreamingContext context) : base(info, context) { }
}
#pragma warning restore SYSLIB0051

public enum LocalChoice : int { First, Second }
public enum LocalByte : byte { First, Second }
public struct LocalReferences { public object? Value; }

// These listeners supply metadata only. No trace, debug or contract call in
// this assembly is executed by the binding tests.
public sealed class StringListener : TraceListener
{
    public override void Flush() { }
    public override void Close() { }
    public override void Write(string? message) { }
    public override void WriteLine(string? message) { }
}

public class OpenListener : TraceListener
{
    public override void Write(string? message) { }
    public override void WriteLine(string? message) { }
}

public sealed class EqualityListener : TraceListener
{
    public override void Write(string? message) { }
    public override void WriteLine(string? message) { }
    public override bool Equals(object? other) => other == this;
    public override int GetHashCode() => 0;
}

public interface IExtraSlot { void Notify(); }
public sealed class MappedListener : TraceListener, IExtraSlot
{
    public override void Write(string? message) { }
    public override void WriteLine(string? message) { }
    void IExtraSlot.Notify() { }
}

public abstract class SiteCache : CallSiteBinder
{
    public void Remember(SiteAction target) => CacheTarget(target);
    public void RememberUnsigned(Func<CallSite, object, uint> target) => CacheTarget(target);
}

public static class VarargBindings
{
    public static int Fixed(int value, __arglist) => value;
    public static int NoFixed(__arglist) => 0;
    private static int Private(int value, __arglist) => value;
    public static int Pair(int value) => Fixed(value, __arglist(2, 3));
    public static int Empty(int value) => Fixed(value, __arglist());
    public static int Single(int value) => NoFixed(__arglist(value));
    public static int Local(int value) => Private(value, __arglist(2, 3));
    public static int Unsigned(int value) => Fixed(value, __arglist(2U));
}

// Each wrapper ends with a single call or newobj, optional pop, and ret. The native tests
// read the emitted token directly. None of these methods is executed.
public static class TaskBuffer
{
    public static Task<int[]> Packed(Task<int> task) => Task.WhenAll(task, task, task);
}

public static class BindExtensions
{
    public static TraceListenerCollection Listeners() => Trace.Listeners;
    public static int RegisterListener(TraceListenerCollection sinks, TraceListener listener) => sinks.Add(listener);
    public static void ClearListeners(TraceListenerCollection sinks) => sinks.Clear();
    public static void WriteDiagnostic(string message) => Debug.WriteLine(message);
    public static void WriteDiagnosticObject(object value) => Debug.WriteLine(value);
    public static void Trigger(ContractFailureKind kind, string message, string user, string condition, Exception error) =>
        ContractHelper.TriggerFailure(kind, message, user, condition, error);
    public static Task<int> Continue(Task<int> task, Func<Task<int>, int> next) =>
        task.ContinueWith<int>(next, TaskContinuationOptions.ExecuteSynchronously);
    public static Task<uint> ContinueUnsigned(Task<int> task, Func<Task<int>, uint> next) =>
        task.ContinueWith<uint>(next, TaskContinuationOptions.ExecuteSynchronously);
    public static int InvokeContinuation(Func<Task<int>, int> callback, Task<int> task) => callback(task);
    public static int InvokeWrongContinuation(Func<Task<uint>, int> callback, Task<uint> task) => callback(task);
    public static uint InvokeWrongResult(Func<Task<int>, uint> callback, Task<int> task) => callback(task);
    public static Task<int[]> AllSpan(ReadOnlySpan<Task<int>> tasks) => Task.WhenAll<int>(tasks);
    public static int TaskCount(ReadOnlySpan<Task<int>> tasks) => tasks.Length;
    public static int WrongTaskCount(ReadOnlySpan<Task<uint>> tasks) => tasks.Length;
    public static List<int> Map(List<int> list, Converter<int, int> converter) => list.ConvertAll(converter);
    public static List<uint> MapUnsigned(List<int> list, Converter<int, uint> converter) => list.ConvertAll(converter);
    public static DateTime Date(long ticks) => new DateTime(ticks);
    public static long DateTicks(DateTime date) => date.Ticks;
    public static TimeSpan ParseExactInterval(ReadOnlySpan<char> value, ReadOnlySpan<char> format) =>
        TimeSpan.ParseExact(value, format, null);
    public static Task<int> ResultTask(int value) => Task.FromResult(value);
    public static Task<uint> UnsignedTask(uint value) => Task.FromResult(value);
    public static Task<int> FaultTask(Exception error) => Task.FromException<int>(error);
    public static Task<Task<int>> Race(Task<int> first, Task<int> second) => Task.WhenAny<int>(first, second);
    public static Task<int[]> All(Task<int>[] tasks) => Task.WhenAll<int>(tasks);
    public static int Result(Task<int> task) => task.Result;
    public static uint UnsignedResult(Task<uint> task) => task.Result;
    public static TaskAwaiter<int> Await(Task<int> task) => task.GetAwaiter();
    public static ValueTask<int> Immediate(int n) => new ValueTask<int>(n);
    public static void Add(List<int> list, int n) => list.Add(n);
    public static void AddUnsigned(List<uint> list, uint n) => list.Add(n);
    public static int ParseNumber(string text) => System.Convert.ToInt32(text);
    public static Uri Address(string text) => new Uri(text);
    public static int Port(Uri address) => address.Port;
    public static TimeSpan Interval(long ticks) => TimeSpan.FromTicks(ticks);
    public static TimeSpan ParseInterval(string text) => TimeSpan.Parse(text);
    public static int ThreadId() => Environment.CurrentManagedThreadId;
    public static bool ObjectReferences() => RuntimeHelpers.IsReferenceOrContainsReferences<object>();
    public static bool IntegerReferences() => RuntimeHelpers.IsReferenceOrContainsReferences<int>();
    public static bool NumberReferences() => RuntimeHelpers.IsReferenceOrContainsReferences<uint>();
    public static bool NestedReferences() => RuntimeHelpers.IsReferenceOrContainsReferences<LocalReferences>();
    public static bool EnumReferences() => RuntimeHelpers.IsReferenceOrContainsReferences<LocalChoice>();
    public static bool ClassReferences() => RuntimeHelpers.IsReferenceOrContainsReferences<Finalizable>();
    public static bool ArrayReferences() => RuntimeHelpers.IsReferenceOrContainsReferences<int[]>();
    public static bool PairReferences() => RuntimeHelpers.IsReferenceOrContainsReferences<(int, string)>();
    public static bool UnknownReferences() => RuntimeHelpers.IsReferenceOrContainsReferences<KeyValuePair<int, int>>();
    public static byte[] SliceBytes(byte[] input, Range range) => RuntimeHelpers.GetSubArray(input, range);
    public static char[] SliceUnits(char[] input, Range range) => RuntimeHelpers.GetSubArray(input, range);
    public static bool[] SliceFlags(bool[] input, Range range) => RuntimeHelpers.GetSubArray(input, range);
    public static string SimpleName(Type type) => type.Name;
    public static string? FullName(Type type) => type.FullName;
    public static string? ScopeName(Type type) => type.Namespace;
    public static bool EnumType(Type type) => type.IsEnum;
    public static bool ValueTypeFlag(Type type) => type.IsValueType;
    public static Memory<byte> ByteMemory(byte[] data) => data.AsMemory(1, 2);
    public static ArraySegment<byte> ByteSegment(byte[] data) => new(data);
    public static Guid ReadGuid(string text) => Guid.Parse(text);
    public static Expression<Func<int, int>> Identity(Expression body, ParameterExpression[] parameters) =>
        Expression.Lambda<Func<int, int>>(body, parameters);
    public static Expression<Func<int, uint>> UnsignedIdentity(Expression body, ParameterExpression[] parameters) =>
        Expression.Lambda<Func<int, uint>>(body, parameters);
    public static CallSite<SiteAction> CreateSite(CallSiteBinder binder) => CallSite<SiteAction>.Create(binder);
    public static SiteAction UpdateSite(CallSite<SiteAction> site) => site.Update;
    public static SiteAction? BindSite(CallSiteBinder binder, CallSite<SiteAction> site, object[] args) =>
        binder.BindDelegate(site, args);
    public static Func<CallSite, object, uint>? BindUnsignedSite(CallSiteBinder binder,
        CallSite<Func<CallSite, object, uint>> site, object[] args) => binder.BindDelegate(site, args);
    public static CallSite<Func<CallSite, object, uint>> UnsignedSite(CallSiteBinder binder) =>
        CallSite<Func<CallSite, object, uint>>.Create(binder);
    public static Span<int> ManagerSpan(MemoryManager<int> manager) => manager.GetSpan();
    public static Span<uint> UnsignedManager(MemoryManager<uint> manager) => manager.GetSpan();
    public static Memory<int> OwnerMemory(IMemoryOwner<int> owner) => owner.Memory;
    public static MemoryHandle Pin(IPinnable source, int index) => source.Pin(index);
    public static void Unpin(IPinnable source) => source.Unpin();
    public static void Observe(IObserver<int> observer, int value) => observer.OnNext(value);
    public static void ObserveText(IObserver<string> observer, string value) => observer.OnNext(value);
    public static void Completed(IObserver<int> observer) => observer.OnCompleted();
    public static void Error(IObserver<int> observer, Exception error) => observer.OnError(error);
    public static IDisposable Subscribe(IObservable<int> source, IObserver<int> observer) => source.Subscribe(observer);
    public static TimeSpan ProcessorTime(AppDomain domain) => domain.MonitoringTotalProcessorTime;
    public static bool? Compatibility(AppDomain domain, string name) => domain.IsCompatibilitySwitchSet(name);
    public static void Switch(string name, bool enabled) => AppContext.SetSwitch(name, enabled);
    public static AssemblyDependencyResolver Resolver(string path) => new AssemblyDependencyResolver(path);
    public static string Custom(ICustomFormatter formatter, string format, object value, IFormatProvider provider) =>
        formatter.Format(format, value, provider);
    public static decimal DecimalNumber(int value) => new decimal(value);
    public static StrongBox<int> Box(int value) => new StrongBox<int>(value);
    public static StrongBox<uint> UnsignedBox(uint value) => new StrongBox<uint>(value);
    public static object? BoxValue(IStrongBox box) => box.Value;
    public static ReadOnlySpan<object> CastText(ReadOnlySpan<string> text) => ReadOnlySpan<object>.CastUp<string>(text);
    public static ReadOnlySpan<object> CastTypes(ReadOnlySpan<Type> text) => ReadOnlySpan<object>.CastUp<Type>(text);
    public static RuntimeTypeHandle NextType(ArgIterator iter) => iter.GetNextArgType();
    public static string CreateNumber(int state) => string.Create(1, state, null!);
    public static string CreateText(string state) => string.Create(1, state, null!);
    public static string CreateObject(object state) => string.Create(1, state, null!);
    public static string CreateLocal(Finalizable state) => string.Create(1, state, null!);
    public static string CreateUnsigned(uint state) => string.Create(1, state, null!);
    public static object? LateIndex(object target, object[] arguments, string[] names) =>
        Microsoft.VisualBasic.CompilerServices.NewLateBinding.LateIndexGet(target, arguments, names);
    public static int Remaining(ArgIterator iter) => iter.GetRemainingCount();
    public static void EndArgs(ArgIterator iter) => iter.End();
    public static Assembly[] Loaded(IEnumerable<Assembly> assemblies) => assemblies.ToArray();
    public static AssemblyLoadContext[] Contexts(IEnumerable<AssemblyLoadContext> contexts) => contexts.ToArray();
    public static Type[] UnsupportedTypes(IEnumerable<Type> types) => types.ToArray();
    public static void CollectAll() => GC.Collect();
    public static void WaitAll() => GC.WaitForPendingFinalizers();
    public static void Suppress(object o) => GC.SuppressFinalize(o);
    public static void Register(object o) => GC.ReRegisterForFinalize(o);
    public static void Root(object o) => GC.KeepAlive(o);
    public static void Generation(int generation) => GC.Collect(generation);
    public static int HighestGeneration() => GC.MaxGeneration;
    public static int ObjectGeneration(object value) => GC.GetGeneration(value);
    public static int GenerationCount(int generation) => GC.CollectionCount(generation);
    public static int WeakGeneration(WeakReference weak) => GC.GetGeneration(weak);
    public static FieldInfo? FindField(Type type, string name) => type.GetField(name);
    public static object? FieldConstant(FieldInfo field) => field.GetRawConstantValue();
    public static bool LiteralFlag(FieldInfo field) => field.IsLiteral;
    public static bool StaticFlag(FieldInfo field) => field.IsStatic;
    public static bool InitOnlyFlag(FieldInfo field) => field.IsInitOnly;
    public static int FieldFlags(FieldInfo field) => (int)field.Attributes;
    public static object? FieldValue(FieldInfo field, object? obj) => field.GetValue(obj);
    public static long AbsLong(long value) => Math.Abs(value);
    public static float RootFloat(float value) => MathF.Sqrt(value);
    public static FieldInfo? FindPrivate(Type type, string name) => type.GetField(name, BindingFlags.NonPublic);
    public static void MakeReference(object value, FieldInfo[] fields) =>
        _ = TypedReference.MakeTypedReference(value, fields);
    public static AppDomain Domain() => AppDomain.CurrentDomain;
    public static int DomainId(AppDomain domain) => domain.Id;
    public static string BasePath(AppDomain domain) => domain.BaseDirectory;
    public static string? DomainText(AppDomain domain) => domain.ToString();
    public static string? ContextText(AssemblyLoadContext context) => context.ToString();
    public static StringBuilder AppendInt(StringBuilder text, int number) => text.Append(number);
    public static StringBuilder AppendDecimal(StringBuilder text, decimal number) => text.Append(number);
    public static StringBuilder AppendNumbers(StringBuilder text, int[] data) => text.AppendJoin<int>(',', data);
    public static StringBuilder AppendDecimals(StringBuilder text, decimal[] data) => text.AppendJoin<decimal>(',', data);
    public static int StringOrder(StringComparer comparer, string left, string right) => comparer.Compare(left, right);
    public static StringComparer CultureOrder(CultureInfo culture) => StringComparer.Create(culture, false);
    public static CharEnumerator GetChars(string value) => value.GetEnumerator();
    public static int TupleLength(ITuple value) => value.Length;
    public static CSharpArgumentInfo ArgumentInfo() => CSharpArgumentInfo.Create(CSharpArgumentInfoFlags.None, null);
    public static Rune Scalar(int value) => new Rune(value);
    public static Rune Upper(Rune value, CultureInfo culture) => Rune.ToUpper(value, culture);
    public static ArraySegment<int> Window(int[] items, int start, int length) =>
        new ArraySegment<int>(items, start, length);
    public static int Count(ArraySegment<int> items) => items.Count;
    public static int LongCount(ArraySegment<long> items) => items.Count;
    public static int Length(Span<byte> span) => span.Length;
    public static Span<byte> ByteWindow(byte[] data, int index, int count) => data.AsSpan(index, count);
    public static int ByteSearch(ReadOnlySpan<byte> data, byte key) => data.BinarySearch<byte, byte>(key);
    public static int Read(ReadOnlySpan<byte> span) => BinaryPrimitives.ReadInt32BigEndian(span);
    public static void Write(Span<byte> span, int n) => BinaryPrimitives.WriteInt32LittleEndian(span, n);
    public static int Reverse(int n) => BinaryPrimitives.ReverseEndianness(n);
    public static byte[] IntegerBytes(int n) => BitConverter.GetBytes(n);
    public static int BytesInteger(byte[] data) => BitConverter.ToInt32(data, 0);
    public static byte BufferByte(Array data, int index) => System.Buffer.GetByte(data, index);
    public static ReadOnlyCollection<int> ReadOnly(int[] data) => Array.AsReadOnly(data);
    public static ReadOnlyCollection<long> ReadOnlyLong(long[] data) => Array.AsReadOnly(data);
    public static void SortNull(Span<int> data) => data.Sort<int, IComparer<int>>((IComparer<int>)null!);
    public static void SortClass(Span<int> data, Comparer<int> c) => data.Sort<int, Comparer<int>>(c);
    public static void SortBoth(Span<int> keys, Span<int> values) =>
        keys.Sort<int, int, IComparer<int>>(values, (IComparer<int>)null!);
    public static int BinarySearch(Span<int> data, int n) => data.BinarySearch<int, IComparer<int>>(n, null!);
    public static (int, int) Pair(int x, int y) => ValueTuple.Create(x, y);
    public static (int, uint) Unsigned(int x, uint y) => ValueTuple.Create(x, y);
    public static object LongTuple((int, int, int, int, int, int, int, int, int) value) => value.ToTuple();
    public static object LongestTuple((int, int, int, int, int, int, int, int, int, int, int, int, int, int, int, int, int, int, int, int, int) value) =>
        value.ToTuple();
    public static void InvokeOne(Action<int> action, int n) => action(n);
    public static object? InvokeDynamic(Delegate target, object?[] args) => target.DynamicInvoke(args);
    public static Delegate.InvocationListEnumerator<Delegate> Enumerate(Delegate d) =>
        Delegate.EnumerateInvocationList(d);
    public static Delegate.InvocationListEnumerator<Action> EnumerateAction(Action d) =>
        Delegate.EnumerateInvocationList(d);
    public static bool Exists(int[] array, Predicate<int> predicate) => Array.Exists(array, predicate);
    public static int[] Convert(int[] array, Converter<int, int> map) => Array.ConvertAll(array, map);
    public static long[] ConvertLong(int[] array, Converter<int, long> map) => Array.ConvertAll(array, map);
    public static void Resize(ref int[]? array, int count) => Array.Resize(ref array, count);
    public static Memory<int> Buffer(int[] array) => new Memory<int>(array);
    public static Memory<long> LongBuffer(long[] array) => new Memory<long>(array);
    public static Memory<int> AsMemory(int[] array) => array.AsMemory();
    public static Memory<char> CharsAsMemory(char[] array) => array.AsMemory();
    public static Memory<ushort> WordsAsMemory(ushort[] array) => array.AsMemory();
    public static ReadOnlySpan<int> View(ReadOnlyMemory<int> memory) => memory.Span;
    public static bool Present(int? value) => value.HasValue;
    public static int Compare(int? left, int? right) => Nullable.Compare(left, right);
    public static int CompareUnsigned(uint? left, uint? right) => Nullable.Compare(left, right);
    public static string? ChoiceName(LocalChoice value) => Enum.GetName(value);
    public static string? ByteName(LocalByte value) => Enum.GetName(value);
    public static AssemblyLoadContext Loader() => AssemblyLoadContext.Default;
    public static AssemblyLoadContext NewLoader(string name) => new AssemblyLoadContext(name, true);
    public static string Text(char[] data) => new string(data);
    public static string JoinStrings(string[] data) => string.Join<string>(',', data);
    public static string ConcatStrings(string[] data) => string.Concat<string>(data);
    public static string ConcatIntegers(int[] data) => string.Concat<int>(data);
    public static Span<char> Characters(char[] data) => data.AsSpan();
    public static Span<char> CharacterRange(char[] data) => data.AsSpan(0, 1);
    public static Span<short> CastBytes(Span<byte> data) => MemoryMarshal.Cast<byte, short>(data);
    public static Span<int> CastInts(Span<byte> data) => MemoryMarshal.Cast<byte, int>(data);
    public static Span<int> CastShorts(Span<short> data) => MemoryMarshal.Cast<short, int>(data);
    public static void FormatChar(ref DefaultInterpolatedStringHandler output, char value) =>
        output.AppendFormatted<char>(value);
    public static void FormatUnsigned(ref DefaultInterpolatedStringHandler output, uint value) =>
        output.AppendFormatted<uint>(value);
    public static void FormatString(ref DefaultInterpolatedStringHandler output, string value) =>
        output.AppendFormatted<string>(value);
    public static void FormatDecimal(ref DefaultInterpolatedStringHandler output, decimal value) =>
        output.AppendFormatted<decimal>(value);
}
